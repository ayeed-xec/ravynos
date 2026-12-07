/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The ravynOS Authors */

/*
 * AES in ECB, CBC and CTR (SP 800-38A). Each mode is a `struct ccmode_*`
 * filled once and returned by its accessor, the way `ccaes_cbc_encrypt_mode()`
 * is called at `bsd/...`. CBC keeps its IV in the caller's buffer and writes
 * the last ciphertext block back into it, as the kernel expects across
 * `cccbc_update` calls; CTR keeps the counter block the same way and carries
 * a partial block's position in the bytes it has not consumed.
 */

#include <corecrypto/ccaes.h>
#include <corecrypto/ccmem.h>

static int ecb_init(const struct ccmode_ecb *mode, void *ctx, size_t key_len, const void *key)
{
    (void)mode;
    ccaes_expand_key((struct ccaes_key *)ctx, key_len, key);
    return 0;
}

static void ecb_encrypt(const struct ccmode_ecb *mode, const void *ctx, size_t nblocks,
                        const void *in, void *out)
{
    const struct ccaes_key *key = (const struct ccaes_key *)ctx;
    const unsigned char *src = (const unsigned char *)in;
    unsigned char *dst = (unsigned char *)out;

    (void)mode;
    for (size_t i = 0; i < nblocks; i++) {
        ccaes_encrypt_block(key, src + 16 * i, dst + 16 * i);
    }
}

static void ecb_decrypt(const struct ccmode_ecb *mode, const void *ctx, size_t nblocks,
                        const void *in, void *out)
{
    const struct ccaes_key *key = (const struct ccaes_key *)ctx;
    const unsigned char *src = (const unsigned char *)in;
    unsigned char *dst = (unsigned char *)out;

    (void)mode;
    for (size_t i = 0; i < nblocks; i++) {
        ccaes_decrypt_block(key, src + 16 * i, dst + 16 * i);
    }
}

static int cbc_init(const struct ccmode_cbc *mode, void *ctx, size_t key_len, const void *key)
{
    (void)mode;
    ccaes_expand_key((struct ccaes_key *)ctx, key_len, key);
    return 0;
}

static void cbc_set_iv(const struct ccmode_cbc *mode, void *iv, const void *raw_iv)
{
    (void)mode;
    memcpy(iv, raw_iv, 16);
}

static void cbc_encrypt(const struct ccmode_cbc *mode, const void *ctx, const void *iv,
                        size_t nblocks, const void *in, void *out)
{
    const struct ccaes_key *key = (const struct ccaes_key *)ctx;
    const unsigned char *src = (const unsigned char *)in;
    unsigned char *dst = (unsigned char *)out;
    unsigned char chain[16];

    (void)mode;
    memcpy(chain, iv, sizeof(chain));
    for (size_t i = 0; i < nblocks; i++) {
        unsigned char block[16];

        for (size_t b = 0; b < 16; b++) {
            block[b] = (unsigned char)(src[16 * i + b] ^ chain[b]);
        }
        ccaes_encrypt_block(key, block, chain);
        memcpy(dst + 16 * i, chain, sizeof(chain));
        cc_clear(sizeof(block), block);
    }
    /* The IV the caller keeps becomes the last ciphertext block. */
    memcpy((unsigned char *)iv, chain, sizeof(chain));
}

static void cbc_decrypt(const struct ccmode_cbc *mode, const void *ctx, const void *iv,
                        size_t nblocks, const void *in, void *out)
{
    const struct ccaes_key *key = (const struct ccaes_key *)ctx;
    const unsigned char *src = (const unsigned char *)in;
    unsigned char *dst = (unsigned char *)out;
    unsigned char chain[16];

    (void)mode;
    memcpy(chain, iv, sizeof(chain));
    for (size_t i = 0; i < nblocks; i++) {
        unsigned char block[16];
        unsigned char next[16];

        /* Read the ciphertext block before writing into `out`: the kernel
         * decrypts in place, and `src` and `dst` may be the same buffer. */
        memcpy(next, src + 16 * i, sizeof(next));
        ccaes_decrypt_block(key, next, block);
        for (size_t b = 0; b < 16; b++) {
            dst[16 * i + b] = (unsigned char)(block[b] ^ chain[b]);
        }
        memcpy(chain, next, sizeof(chain));
        cc_clear(sizeof(block), block);
    }
    memcpy((unsigned char *)iv, chain, sizeof(chain));
}

static int ctr_init(const struct ccmode_ctr *mode, void *ctx, size_t key_len, const void *key)
{
    struct ccaes_ctr_ctx *state = (struct ccaes_ctr_ctx *)ctx;

    (void)mode;
    ccaes_expand_key(&state->key, key_len, key);
    state->used = CCAES_BLOCK_SIZE;
    return 0;
}

static void ctr_set_ctr(const struct ccmode_ctr *mode, void *ctr, const void *raw)
{
    (void)mode;
    memcpy(ctr, raw, 16);
}

/*
 * CTR is a stream: a call may end mid-block, and the next one continues from
 * the keystream left over rather than restarting the block. The counter block
 * itself is the caller's; only the position inside a block is ours.
 */
static void ctr_advance(unsigned char ctr[16])
{
    for (int i = 15; i >= 0; i--) {
        if (++ctr[i] != 0) {
            return;
        }
    }
}

static int ctr_crypt(const struct ccmode_ctr *mode, void *ctx, void *ctr, size_t nbytes,
                     const void *in, void *out)
{
    struct ccaes_ctr_ctx *state = (struct ccaes_ctr_ctx *)ctx;
    const unsigned char *src = (const unsigned char *)in;
    unsigned char *dst = (unsigned char *)out;
    unsigned char *counter = (unsigned char *)ctr;

    (void)mode;
    for (size_t i = 0; i < nbytes; i++) {
        if (state->used == CCAES_BLOCK_SIZE) {
            ccaes_encrypt_block(&state->key, counter, state->keystream);
            ctr_advance(counter);
            state->used = 0;
        }
        dst[i] = (unsigned char)(src[i] ^ state->keystream[state->used]);
        state->used++;
    }
    return 0;
}

static const struct ccmode_ecb ecb_encrypt_mode = {
    .size = sizeof(struct ccmode_ecb),
    .block_size = CCAES_BLOCK_SIZE,
    .key_size = 32,
    .custom = 0,
    .init = ecb_init,
    .crypt = ecb_encrypt,
};

static const struct ccmode_ecb ecb_decrypt_mode = {
    .size = sizeof(struct ccmode_ecb),
    .block_size = CCAES_BLOCK_SIZE,
    .key_size = 32,
    .custom = 0,
    .init = ecb_init,
    .crypt = ecb_decrypt,
};

static const struct ccmode_cbc cbc_encrypt_mode = {
    .size = sizeof(struct ccmode_cbc),
    .block_size = CCAES_BLOCK_SIZE,
    .key_size = 32,
    .custom = 0,
    .init = cbc_init,
    .set_iv = cbc_set_iv,
    .crypt = cbc_encrypt,
};

static const struct ccmode_cbc cbc_decrypt_mode = {
    .size = sizeof(struct ccmode_cbc),
    .block_size = CCAES_BLOCK_SIZE,
    .key_size = 32,
    .custom = 0,
    .init = cbc_init,
    .set_iv = cbc_set_iv,
    .crypt = cbc_decrypt,
};

static const struct ccmode_ctr ctr_mode = {
    .size = sizeof(struct ccmode_ctr),
    .block_size = CCAES_BLOCK_SIZE,
    .key_size = 32,
    .custom = 0,
    .init = ctr_init,
    .set_ctr = ctr_set_ctr,
    .crypt = ctr_crypt,
};

const struct ccmode_ecb *ccaes_ecb_encrypt_mode(void)
{
    return &ecb_encrypt_mode;
}

const struct ccmode_ecb *ccaes_ecb_decrypt_mode(void)
{
    return &ecb_decrypt_mode;
}

const struct ccmode_cbc *ccaes_cbc_encrypt_mode(void)
{
    return &cbc_encrypt_mode;
}

const struct ccmode_cbc *ccaes_cbc_decrypt_mode(void)
{
    return &cbc_decrypt_mode;
}

const struct ccmode_ctr *ccaes_ctr_crypt_mode(void)
{
    return &ctr_mode;
}
