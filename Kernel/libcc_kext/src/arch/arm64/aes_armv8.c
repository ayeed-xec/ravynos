/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The ravynOS Authors */

/*
 * The ARMv8 Crypto Extensions AES backend: one `aese`/`aesd` per round on the
 * round keys the portable schedule already produced, so both backends share a
 * key schedule and a caller cannot tell them apart except in speed. Eight
 * blocks are kept in flight where the mode allows it (ECB, CBC decryption is
 * not offered here); CBC encryption is serial by definition and runs one block
 * at a time.
 *
 * The instructions are constant-time in the data and the key, as the bitsliced
 * path is, so selecting this backend cannot weaken a caller's timing
 * properties.
 *
 * Compiles to nothing where the target has no AES; the seam owner decides when
 * `ccaes_armv8_impl()` may be selected.
 */

#include <corecrypto/ccaes.h>

#if defined(__aarch64__)

#include <arm_neon.h>
#include <corecrypto/ccmem.h>

#include "../../modes/aes_priv.h"

#define CC_AES_ARMV8_TARGET __attribute__((target("+crypto")))

/* The portable schedule keeps each round-key word big-endian (b0 in the top
 * byte, as `add_round_key` reads it); the instruction wants the sixteen bytes
 * in place order, so each word is swapped on the way in. */
CC_AES_ARMV8_TARGET static uint8x16_t load_key(const struct ccaes_key *key, unsigned round)
{
    const uint32_t *w = key->rk + 4 * round;

    return vrev32q_u8(vld1q_u8((const uint8_t *)w));
}

/* `aese` is AddRoundKey, SubBytes, ShiftRows in one instruction, so the chain
 * is AESE(key r) then AESMC for rounds 1..Nr-1, and the final round ends with
 * the plain AddRoundKey of round-key Nr ahead of the store. `aesd` is the
 * mirror (its AddRoundKey is folded in as well), so the key is XORed out here
 * and the instruction is used unkeyed. */
CC_AES_ARMV8_TARGET static uint8x16_t encrypt_one(const struct ccaes_key *key, uint8x16_t block)
{
    uint8x16_t x = vaesmcq_u8(vaeseq_u8(block, load_key(key, 0)));

    for (unsigned round = 1; round < key->rounds - 1; round++) {
        x = vaesmcq_u8(vaeseq_u8(x, load_key(key, round)));
    }
    return veorq_u8(vaeseq_u8(x, load_key(key, key->rounds - 1)), load_key(key, key->rounds));
}

CC_AES_ARMV8_TARGET static uint8x16_t inv_round(uint8x16_t x)
{
    return vaesdq_u8(x, vdupq_n_u8(0));
}

CC_AES_ARMV8_TARGET static uint8x16_t decrypt_one(const struct ccaes_key *key, uint8x16_t block)
{
    uint8x16_t x = veorq_u8(inv_round(veorq_u8(block, load_key(key, key->rounds))),
                            load_key(key, key->rounds - 1));

    for (unsigned round = key->rounds - 1; round >= 1; round--) {
        x = veorq_u8(inv_round(vaesimcq_u8(x)), load_key(key, round - 1));
    }
    return x;
}

CC_AES_ARMV8_TARGET static void aes_encrypt_blocks(const struct ccaes_key *key, size_t nblocks,
                                                   const void *in, void *out)
{
    const unsigned char *src = (const unsigned char *)in;
    unsigned char *dst = (unsigned char *)out;
    size_t i = 0;

    for (; i + 8 <= nblocks; i += 8) {
        uint8x16_t b0 = vld1q_u8(src + 16 * (i + 0));
        uint8x16_t b1 = vld1q_u8(src + 16 * (i + 1));
        uint8x16_t b2 = vld1q_u8(src + 16 * (i + 2));
        uint8x16_t b3 = vld1q_u8(src + 16 * (i + 3));
        uint8x16_t b4 = vld1q_u8(src + 16 * (i + 4));
        uint8x16_t b5 = vld1q_u8(src + 16 * (i + 5));
        uint8x16_t b6 = vld1q_u8(src + 16 * (i + 6));
        uint8x16_t b7 = vld1q_u8(src + 16 * (i + 7));
        uint8x16_t k = load_key(key, 0);

        b0 = vaesmcq_u8(vaeseq_u8(b0, k));
        b1 = vaesmcq_u8(vaeseq_u8(b1, k));
        b2 = vaesmcq_u8(vaeseq_u8(b2, k));
        b3 = vaesmcq_u8(vaeseq_u8(b3, k));
        b4 = vaesmcq_u8(vaeseq_u8(b4, k));
        b5 = vaesmcq_u8(vaeseq_u8(b5, k));
        b6 = vaesmcq_u8(vaeseq_u8(b6, k));
        b7 = vaesmcq_u8(vaeseq_u8(b7, k));
        for (unsigned round = 1; round < key->rounds - 1; round++) {
            k = load_key(key, round);
            b0 = vaesmcq_u8(vaeseq_u8(b0, k));
            b1 = vaesmcq_u8(vaeseq_u8(b1, k));
            b2 = vaesmcq_u8(vaeseq_u8(b2, k));
            b3 = vaesmcq_u8(vaeseq_u8(b3, k));
            b4 = vaesmcq_u8(vaeseq_u8(b4, k));
            b5 = vaesmcq_u8(vaeseq_u8(b5, k));
            b6 = vaesmcq_u8(vaeseq_u8(b6, k));
            b7 = vaesmcq_u8(vaeseq_u8(b7, k));
        }
        k = load_key(key, key->rounds - 1);
        uint8x16_t last = load_key(key, key->rounds);
        vst1q_u8(dst + 16 * (i + 0), veorq_u8(vaeseq_u8(b0, k), last));
        vst1q_u8(dst + 16 * (i + 1), veorq_u8(vaeseq_u8(b1, k), last));
        vst1q_u8(dst + 16 * (i + 2), veorq_u8(vaeseq_u8(b2, k), last));
        vst1q_u8(dst + 16 * (i + 3), veorq_u8(vaeseq_u8(b3, k), last));
        vst1q_u8(dst + 16 * (i + 4), veorq_u8(vaeseq_u8(b4, k), last));
        vst1q_u8(dst + 16 * (i + 5), veorq_u8(vaeseq_u8(b5, k), last));
        vst1q_u8(dst + 16 * (i + 6), veorq_u8(vaeseq_u8(b6, k), last));
        vst1q_u8(dst + 16 * (i + 7), veorq_u8(vaeseq_u8(b7, k), last));
    }
    for (; i < nblocks; i++) {
        vst1q_u8(dst + 16 * i, encrypt_one(key, vld1q_u8(src + 16 * i)));
    }
}

CC_AES_ARMV8_TARGET static void aes_decrypt_blocks(const struct ccaes_key *key, size_t nblocks,
                                                   const void *in, void *out)
{
    const unsigned char *src = (const unsigned char *)in;
    unsigned char *dst = (unsigned char *)out;

    for (size_t i = 0; i < nblocks; i++) {
        vst1q_u8(dst + 16 * i, decrypt_one(key, vld1q_u8(src + 16 * i)));
    }
}

CC_AES_ARMV8_TARGET static void aes_cbc_encrypt(const struct ccaes_key *key, unsigned char *iv,
                                                size_t nblocks, const void *in, void *out)
{
    const unsigned char *src = (const unsigned char *)in;
    unsigned char *dst = (unsigned char *)out;
    uint8x16_t chain = vld1q_u8(iv);

    for (size_t i = 0; i < nblocks; i++) {
        chain = encrypt_one(key, veorq_u8(vld1q_u8(src + 16 * i), chain));
        vst1q_u8(dst + 16 * i, chain);
    }
    vst1q_u8(iv, chain);
}

static const struct ccaes_impl armv8 = {
    .name = "armv8-aes",
    .encrypt_blocks = aes_encrypt_blocks,
    .decrypt_blocks = aes_decrypt_blocks,
    .cbc_encrypt = aes_cbc_encrypt,
};

const struct ccaes_impl *ccaes_armv8_impl(void)
{
    return &armv8;
}

#endif /* __aarch64__ */
