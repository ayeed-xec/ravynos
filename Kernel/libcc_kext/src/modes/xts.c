/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The ravynOS Authors */

/*
 * AES-XTS as specified by IEEE 1619-2007. The tweak is the AES encryption of
 * the data unit number under the second key; every block uses the next power
 * of x in GF(2^128), and the final short block steals ciphertext from the
 * block before it. Layout and names are our own.
 */

#include <corecrypto/ccxts.h>

#define XTS_BLOCK CCAES_BLOCK_SIZE

/* t = alpha * t, with t read as a little-endian 128-bit field element and
 * x^128 reduced by x^7 + x^2 + x + 1. */
static void xts_mul_alpha(uint8_t t[XTS_BLOCK])
{
    unsigned carry = (unsigned)(t[XTS_BLOCK - 1] >> 7);

    for (size_t i = XTS_BLOCK - 1; i > 0; i--) {
        t[i] = (uint8_t)((unsigned)(t[i] << 1) | (unsigned)(t[i - 1] >> 7));
    }
    t[0] = (uint8_t)((unsigned)t[0] << 1);
    if (carry != 0) {
        t[0] ^= 0x87;
    }
}

/* One XEX block: E(in ^ t) ^ t, or the decryption equivalent. */
static void xts_xex(const struct ccaes_key *key, const uint8_t t[XTS_BLOCK], int decrypt,
                    const uint8_t *in, uint8_t *out)
{
    uint8_t tmp[XTS_BLOCK];

    for (size_t i = 0; i < XTS_BLOCK; i++) {
        tmp[i] = (uint8_t)(in[i] ^ t[i]);
    }
    if (decrypt != 0) {
        ccaes_decrypt_block(key, tmp, tmp);
    }
    else {
        ccaes_encrypt_block(key, tmp, tmp);
    }
    for (size_t i = 0; i < XTS_BLOCK; i++) {
        out[i] = (uint8_t)(tmp[i] ^ t[i]);
    }
    cc_clear(sizeof(tmp), tmp);
}

static int xts_init(const struct ccmode_xts *mode, void *ctx, size_t key_len, const void *key)
{
    struct ccxts_ctx *state = ctx;
    const uint8_t *raw = key;

    (void)mode;
    if (key_len != 16 && key_len != 24 && key_len != 32) {
        return -1;
    }
    ccaes_expand_key(&state->data_key, key_len, raw);
    ccaes_expand_key(&state->tweak_key, key_len, raw + key_len);
    return 0;
}

static void xts_set_tweak(const struct ccmode_xts *mode, void *tweak, const void *raw)
{
    uint8_t *dst = tweak;
    const uint8_t *src = raw;

    (void)mode;
    for (size_t i = 0; i < XTS_BLOCK; i++) {
        dst[i] = src[i];
    }
}

static void xts_encrypt(const struct ccmode_xts *mode, const void *ctx, const void *tweak,
                        size_t nbytes, const void *in, void *out)
{
    const struct ccxts_ctx *state = ctx;
    const uint8_t *src = in;
    uint8_t *dst = out;
    uint8_t t[XTS_BLOCK];
    uint8_t pn[XTS_BLOCK];
    uint8_t tail[XTS_BLOCK];
    uint8_t pp[XTS_BLOCK];
    uint8_t keep[XTS_BLOCK];
    size_t full = nbytes / XTS_BLOCK;
    size_t rem = nbytes % XTS_BLOCK;

    (void)mode;
    if (nbytes < XTS_BLOCK) {
        return;
    }

    ccaes_encrypt_block(&state->tweak_key, tweak, t);

    /* Every block but the last one is a plain XEX block. */
    for (size_t i = 0; i + 1 < full; i++) {
        xts_xex(&state->data_key, t, 0, src + i * XTS_BLOCK, dst + i * XTS_BLOCK);
        xts_mul_alpha(t);
    }

    if (rem == 0) {
        xts_xex(&state->data_key, t, 0, src + (full - 1) * XTS_BLOCK, dst + (full - 1) * XTS_BLOCK);
        return;
    }

    /* Ciphertext stealing over the last full block P_n and the r-byte tail:
     * C = XEX(P_n), the tail emits C's first r bytes, and C_n encrypts
     * tail || C[r..15] under the next tweak. */
    for (size_t i = 0; i < XTS_BLOCK; i++) {
        pn[i] = src[(full - 1) * XTS_BLOCK + i];
    }
    for (size_t i = 0; i < rem; i++) {
        tail[i] = src[full * XTS_BLOCK + i];
    }
    xts_xex(&state->data_key, t, 0, pn, keep);
    for (size_t i = 0; i < rem; i++) {
        pp[i] = tail[i];
    }
    for (size_t i = rem; i < XTS_BLOCK; i++) {
        pp[i] = keep[i];
    }
    xts_mul_alpha(t);
    xts_xex(&state->data_key, t, 0, pp, pn);
    for (size_t i = 0; i < XTS_BLOCK; i++) {
        dst[(full - 1) * XTS_BLOCK + i] = pn[i];
    }
    for (size_t i = 0; i < rem; i++) {
        dst[full * XTS_BLOCK + i] = keep[i];
    }

    cc_clear(sizeof(pn), pn);
    cc_clear(sizeof(tail), tail);
    cc_clear(sizeof(pp), pp);
    cc_clear(sizeof(keep), keep);
    cc_clear(sizeof(t), t);
}

static void xts_decrypt(const struct ccmode_xts *mode, const void *ctx, const void *tweak,
                        size_t nbytes, const void *in, void *out)
{
    const struct ccxts_ctx *state = ctx;
    const uint8_t *src = in;
    uint8_t *dst = out;
    uint8_t t[XTS_BLOCK];
    uint8_t tn[XTS_BLOCK];
    uint8_t cn[XTS_BLOCK];
    uint8_t tail[XTS_BLOCK];
    uint8_t pp[XTS_BLOCK];
    uint8_t keep[XTS_BLOCK];
    size_t full = nbytes / XTS_BLOCK;
    size_t rem = nbytes % XTS_BLOCK;

    (void)mode;
    if (nbytes < XTS_BLOCK) {
        return;
    }

    ccaes_encrypt_block(&state->tweak_key, tweak, t);

    for (size_t i = 0; i + 1 < full; i++) {
        xts_xex(&state->data_key, t, 1, src + i * XTS_BLOCK, dst + i * XTS_BLOCK);
        xts_mul_alpha(t);
    }

    if (rem == 0) {
        xts_xex(&state->data_key, t, 1, src + (full - 1) * XTS_BLOCK, dst + (full - 1) * XTS_BLOCK);
        return;
    }

    /* Undo the stealing: decrypt the last full ciphertext block under the next
     * tweak to recover the tail and the stolen bytes, then rebuild the block
     * C = tail || stolen that the last plaintext block was encrypted into. */
    for (size_t i = 0; i < XTS_BLOCK; i++) {
        tn[i] = t[i];
        cn[i] = src[(full - 1) * XTS_BLOCK + i];
    }
    for (size_t i = 0; i < rem; i++) {
        tail[i] = src[full * XTS_BLOCK + i];
    }
    xts_mul_alpha(t);
    xts_xex(&state->data_key, t, 1, cn, pp);
    for (size_t i = 0; i < rem; i++) {
        keep[i] = pp[i];
    }
    for (size_t i = 0; i < rem; i++) {
        pp[i] = tail[i];
    }
    xts_xex(&state->data_key, tn, 1, pp, cn);
    for (size_t i = 0; i < XTS_BLOCK; i++) {
        dst[(full - 1) * XTS_BLOCK + i] = cn[i];
    }
    for (size_t i = 0; i < rem; i++) {
        dst[full * XTS_BLOCK + i] = keep[i];
    }

    cc_clear(sizeof(tn), tn);
    cc_clear(sizeof(cn), cn);
    cc_clear(sizeof(tail), tail);
    cc_clear(sizeof(pp), pp);
    cc_clear(sizeof(keep), keep);
    cc_clear(sizeof(t), t);
}

static const struct ccmode_xts ccaes_xts_encrypt = {
    .size = sizeof(struct ccxts_ctx),
    .block_size = CCAES_BLOCK_SIZE,
    .key_size = 32,
    .custom = 0,
    .init = xts_init,
    .set_tweak = xts_set_tweak,
    .crypt = xts_encrypt,
};

static const struct ccmode_xts ccaes_xts_decrypt = {
    .size = sizeof(struct ccxts_ctx),
    .block_size = CCAES_BLOCK_SIZE,
    .key_size = 32,
    .custom = 0,
    .init = xts_init,
    .set_tweak = xts_set_tweak,
    .crypt = xts_decrypt,
};

const struct ccmode_xts *ccaes_xts_encrypt_mode(void)
{
    return &ccaes_xts_encrypt;
}

const struct ccmode_xts *ccaes_xts_decrypt_mode(void)
{
    return &ccaes_xts_decrypt;
}
