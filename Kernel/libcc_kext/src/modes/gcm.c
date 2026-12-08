/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The ravynOS Authors */

/*
 * AES-GCM (NIST SP 800-38D).
 *
 * setkey expands the AES key and precomputes H = E(K, 0^128). set_iv derives
 * the pre-counter J0: for a 96-bit IV it is IV || 0^31 || 1, otherwise
 * J0 = GHASH(IV || 0^s || 0^64 || [len(IV)]_64). crypt runs GCTR from
 * inc32(J0) while GHASH absorbs the ciphertext (the output on encryption, the
 * input on decryption); aad absorbs AAD into the same GHASH state before any
 * ciphertext. finalize pads the last AAD and ciphertext blocks, hashes the
 * two bit lengths, and XORs E(K, J0) to produce the tag.
 *
 * The context is caller-owned and fixed size, so no allocation and no VLA.
 */

#include <corecrypto/ccgcm.h>
#include <corecrypto/ccmem.h>

#include "ghash.h"

static void store_be64(unsigned char p[8], uint64_t v)
{
    p[0] = (unsigned char)(v >> 56);
    p[1] = (unsigned char)(v >> 48);
    p[2] = (unsigned char)(v >> 40);
    p[3] = (unsigned char)(v >> 32);
    p[4] = (unsigned char)(v >> 24);
    p[5] = (unsigned char)(v >> 16);
    p[6] = (unsigned char)(v >> 8);
    p[7] = (unsigned char)v;
}

/* inc32: the 32-bit rightmost field of a block, modulo 2^32. */
static void inc32(unsigned char block[CCAES_BLOCK_SIZE])
{
    uint32_t v = (uint32_t)block[12] << 24 | (uint32_t)block[13] << 16 | (uint32_t)block[14] << 8 |
                 (uint32_t)block[15];

    v++;
    block[12] = (unsigned char)(v >> 24);
    block[13] = (unsigned char)(v >> 16);
    block[14] = (unsigned char)(v >> 8);
    block[15] = (unsigned char)v;
}

static int gcm_setkey(const struct ccmode_gcm *mode, void *vctx, size_t key_len, const void *key)
{
    struct ccgcm_ctx *ctx = (struct ccgcm_ctx *)vctx;
    unsigned char zero[CCAES_BLOCK_SIZE] = {0};
    unsigned char hbytes[CCAES_BLOCK_SIZE];

    (void)mode;
    /* Clear before validating: a rejected key must leave a defined context
     * ("no key"), not the caller's uninitialised storage. gcm_set_iv reads
     * ctx->flags, so the error path has to write it. */
    memset(ctx, 0, sizeof(*ctx));
    if (key_len != 16 && key_len != 24 && key_len != 32) {
        return -1;
    }

    ccaes_expand_key(&ctx->key, key_len, key);
    ccaes_encrypt_block(&ctx->key, zero, hbytes);
    ccghash_init(ctx->h, ctx->y, hbytes);
    ctx->flags = CCGCM_KEY_SET;

    cc_clear(sizeof(hbytes), hbytes);
    return 0;
}

static int gcm_set_iv(const struct ccmode_gcm *mode, void *vctx, const void *iv, size_t iv_len)
{
    struct ccgcm_ctx *ctx = (struct ccgcm_ctx *)vctx;

    (void)mode;
    if (!(ctx->flags & CCGCM_KEY_SET)) {
        return -1;
    }
    /* SP 800-38D 5.2.1.1: the IV is required and has at least one bit. */
    if (iv == NULL || iv_len == 0) {
        return -1;
    }

    if (iv_len == CCGCM_IV_SIZE) {
        memcpy(ctx->j0, iv, CCGCM_IV_SIZE);
        ctx->j0[12] = 0;
        ctx->j0[13] = 0;
        ctx->j0[14] = 0;
        ctx->j0[15] = 1;
    }
    else {
        const unsigned char *p = (const unsigned char *)iv;
        unsigned char lenblock[CCGHASH_BLOCK_SIZE] = {0};
        uint64_t y[2];
        size_t full = iv_len / CCGHASH_BLOCK_SIZE;
        size_t rem = iv_len % CCGHASH_BLOCK_SIZE;

        ccghash_reset(y);
        ccghash_blocks(ctx->h, y, full, p);
        if (rem != 0) {
            ccghash_pad_block(ctx->h, y, rem, p + full * CCGHASH_BLOCK_SIZE);
        }
        store_be64(lenblock + 8, (uint64_t)iv_len << 3);
        ccghash_block(ctx->h, y, lenblock);
        ccghash_output(y, ctx->j0);
        cc_clear(sizeof(y), y);
        cc_clear(sizeof(lenblock), lenblock);
    }

    memcpy(ctx->counter, ctx->j0, CCAES_BLOCK_SIZE);
    ctx->counter_used = CCAES_BLOCK_SIZE; /* generate inc32(J0) first */
    ccghash_reset(ctx->y);
    ctx->aad_used = 0;
    ctx->text_used = 0;
    ctx->aad_bits = 0;
    ctx->text_bits = 0;
    ctx->flags |= CCGCM_IV_SET;
    ctx->flags &= ~CCGCM_AAD_DONE;
    return 0;
}

static int gcm_aad(const struct ccmode_gcm *mode, void *vctx, size_t aad_len, const void *aad)
{
    struct ccgcm_ctx *ctx = (struct ccgcm_ctx *)vctx;
    const unsigned char *p = (const unsigned char *)aad;

    (void)mode;
    if (!(ctx->flags & CCGCM_IV_SET) || (ctx->flags & CCGCM_AAD_DONE)) {
        return -1;
    }

    while (aad_len != 0) {
        size_t space = CCGHASH_BLOCK_SIZE - ctx->aad_used;
        size_t take = (aad_len < space) ? aad_len : space;

        memcpy(ctx->aad_buf + ctx->aad_used, p, take);
        ctx->aad_used += take;
        p += take;
        aad_len -= take;
        ctx->aad_bits += (uint64_t)take << 3;

        if (ctx->aad_used == CCGHASH_BLOCK_SIZE) {
            ccghash_block(ctx->h, ctx->y, ctx->aad_buf);
            ctx->aad_used = 0;
        }
    }
    return 0;
}

/* Zero-pad the last AAD block exactly once, before the first ciphertext byte. */
static void gcm_flush_aad(struct ccgcm_ctx *ctx)
{
    if (ctx->flags & CCGCM_AAD_DONE) {
        return;
    }
    if (ctx->aad_used != 0) {
        ccghash_pad_block(ctx->h, ctx->y, ctx->aad_used, ctx->aad_buf);
        ctx->aad_used = 0;
    }
    ctx->flags |= CCGCM_AAD_DONE;
}

static int gcm_crypt(const struct ccmode_gcm *mode, void *vctx, size_t nbytes, const void *in,
                     void *out, int decrypt)
{
    struct ccgcm_ctx *ctx = (struct ccgcm_ctx *)vctx;
    const unsigned char *src = (const unsigned char *)in;
    unsigned char *dst = (unsigned char *)out;

    (void)mode;
    if (!(ctx->flags & CCGCM_IV_SET)) {
        return -1;
    }
    gcm_flush_aad(ctx);

    for (size_t i = 0; i < nbytes; i++) {
        unsigned char c;

        if (ctx->counter_used == CCAES_BLOCK_SIZE) {
            inc32(ctx->counter);
            ccaes_encrypt_block(&ctx->key, ctx->counter, ctx->keystream);
            ctx->counter_used = 0;
        }

        if (decrypt) {
            c = src[i];
            dst[i] = (unsigned char)(c ^ ctx->keystream[ctx->counter_used]);
        }
        else {
            c = (unsigned char)(src[i] ^ ctx->keystream[ctx->counter_used]);
            dst[i] = c;
        }

        ctx->text_buf[ctx->text_used++] = c;
        ctx->counter_used++;
        ctx->text_bits += 8;
        if (ctx->text_used == CCGHASH_BLOCK_SIZE) {
            ccghash_block(ctx->h, ctx->y, ctx->text_buf);
            ctx->text_used = 0;
        }
    }
    return 0;
}

static int gcm_crypt_encrypt(const struct ccmode_gcm *mode, void *ctx, size_t nbytes,
                             const void *in, void *out)
{
    return gcm_crypt(mode, ctx, nbytes, in, out, 0);
}

static int gcm_crypt_decrypt(const struct ccmode_gcm *mode, void *ctx, size_t nbytes,
                             const void *in, void *out)
{
    return gcm_crypt(mode, ctx, nbytes, in, out, 1);
}

static int gcm_finalize(const struct ccmode_gcm *mode, void *vctx, size_t tag_size, void *tag)
{
    struct ccgcm_ctx *ctx = (struct ccgcm_ctx *)vctx;
    unsigned char lenblock[CCGHASH_BLOCK_SIZE] = {0};
    unsigned char full[CCGHASH_BLOCK_SIZE];
    unsigned char mask[CCGHASH_BLOCK_SIZE];

    (void)mode;
    if (!(ctx->flags & CCGCM_IV_SET)) {
        return -1;
    }
    if (tag_size > CCGCM_TAG_SIZE || (tag_size != 0 && tag == NULL)) {
        return -1;
    }

    gcm_flush_aad(ctx);
    if (ctx->text_used != 0) {
        ccghash_pad_block(ctx->h, ctx->y, ctx->text_used, ctx->text_buf);
        ctx->text_used = 0;
    }

    store_be64(lenblock, ctx->aad_bits);
    store_be64(lenblock + 8, ctx->text_bits);
    ccghash_block(ctx->h, ctx->y, lenblock);
    ccghash_output(ctx->y, full);
    ccaes_encrypt_block(&ctx->key, ctx->j0, mask);
    for (size_t i = 0; i < CCGHASH_BLOCK_SIZE; i++) {
        full[i] ^= mask[i];
    }

    if (tag_size != 0) {
        memcpy(tag, full, tag_size);
    }

    cc_clear(sizeof(full), full);
    cc_clear(sizeof(mask), mask);
    cc_clear(sizeof(lenblock), lenblock);
    /* The key schedule, GHASH key and counter are key material; a second
       finalize finds no IV and returns -1 instead of producing a wrong tag. */
    cc_clear(sizeof(*ctx), ctx);
    return 0;
}

static const struct ccmode_gcm gcm_encrypt_mode = {
    sizeof(struct ccgcm_ctx), CCAES_BLOCK_SIZE, 32, 0, gcm_setkey, gcm_set_iv, gcm_aad,
    gcm_crypt_encrypt,        gcm_finalize,
};

static const struct ccmode_gcm gcm_decrypt_mode = {
    sizeof(struct ccgcm_ctx), CCAES_BLOCK_SIZE, 32, 0, gcm_setkey, gcm_set_iv, gcm_aad,
    gcm_crypt_decrypt,        gcm_finalize,
};

const struct ccmode_gcm *ccaes_gcm_encrypt_mode(void)
{
    return &gcm_encrypt_mode;
}

const struct ccmode_gcm *ccaes_gcm_decrypt_mode(void)
{
    return &gcm_decrypt_mode;
}

int ccgcm_one_shot_impl(const struct ccmode_gcm *mode, const void *key, size_t key_len,
                        const void *iv, size_t iv_len, const void *aad, size_t aad_len,
                        const void *in, size_t nbytes, void *out, void *tag, size_t tag_len)
{
    struct ccgcm_ctx ctx;
    int rc = -1;

    memset(&ctx, 0, sizeof(ctx));
    if (mode->setkey(mode, &ctx, key_len, key) != 0) {
        goto out;
    }
    if (mode->set_iv(mode, &ctx, iv, iv_len) != 0) {
        goto out;
    }
    if (aad_len != 0 && mode->aad(mode, &ctx, aad_len, aad) != 0) {
        goto out;
    }
    if (nbytes != 0 && mode->crypt(mode, &ctx, nbytes, in, out) != 0) {
        goto out;
    }
    rc = mode->finalize(mode, &ctx, tag_len, tag);

out:
    cc_clear(sizeof(ctx), &ctx);
    return rc;
}
