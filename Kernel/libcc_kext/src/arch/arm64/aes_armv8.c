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

#include "ghash_pmull_priv.h"

#include "../../cpu/cc_cpu.h"

#include "aes_gcm8_armv8_priv.h"

#define CC_AES_ARMV8_TARGET __attribute__((target("+crypto")))

/*
 * Why: the fused eight-block kernel pays two GHASH power steps before it
 * encrypts anything, so below a few blocks of buffer the four-block chain is
 * faster; the crossover is measured per length, not guessed.
 */
#ifndef CC_AES_GCM8_MIN_BYTES
#define CC_AES_GCM8_MIN_BYTES 512
#endif

/* The portable schedule keeps each round-key word big-endian (b0 in the top
 * byte, as `add_round_key` reads it); the instruction wants the sixteen bytes
 * in place order, so each word is swapped on the way in. */
CC_AES_ARMV8_TARGET static inline __attribute__((always_inline)) uint8x16_t
load_key(const struct ccaes_key *key, unsigned round)
{
    const uint32_t *w = key->rk + 4 * round;

    return vrev32q_u8(vld1q_u8((const uint8_t *)w));
}

/* `aese` is AddRoundKey, SubBytes, ShiftRows in one instruction, so the chain
 * is AESE(key r) then AESMC for rounds 1..Nr-1, and the final round ends with
 * the plain AddRoundKey of round-key Nr ahead of the store. `aesd` is the
 * mirror (its AddRoundKey is folded in as well), so the key is XORed out here
 * and the instruction is used unkeyed. */
CC_AES_ARMV8_TARGET static inline __attribute__((always_inline)) uint8x16_t
encrypt_one(const struct ccaes_key *key, uint8x16_t block)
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
    size_t i = 0;

    for (; i + 8 <= nblocks; i += 8) {
        uint8x16_t k = load_key(key, key->rounds);
        uint8x16_t b0 = veorq_u8(vld1q_u8(src + 16 * (i + 0)), k);
        uint8x16_t b1 = veorq_u8(vld1q_u8(src + 16 * (i + 1)), k);
        uint8x16_t b2 = veorq_u8(vld1q_u8(src + 16 * (i + 2)), k);
        uint8x16_t b3 = veorq_u8(vld1q_u8(src + 16 * (i + 3)), k);
        uint8x16_t b4 = veorq_u8(vld1q_u8(src + 16 * (i + 4)), k);
        uint8x16_t b5 = veorq_u8(vld1q_u8(src + 16 * (i + 5)), k);
        uint8x16_t b6 = veorq_u8(vld1q_u8(src + 16 * (i + 6)), k);
        uint8x16_t b7 = veorq_u8(vld1q_u8(src + 16 * (i + 7)), k);

        k = load_key(key, key->rounds - 1);
        b0 = veorq_u8(inv_round(b0), k);
        b1 = veorq_u8(inv_round(b1), k);
        b2 = veorq_u8(inv_round(b2), k);
        b3 = veorq_u8(inv_round(b3), k);
        b4 = veorq_u8(inv_round(b4), k);
        b5 = veorq_u8(inv_round(b5), k);
        b6 = veorq_u8(inv_round(b6), k);
        b7 = veorq_u8(inv_round(b7), k);
        for (unsigned round = key->rounds - 1; round >= 1; round--) {
            k = load_key(key, round - 1);
            b0 = veorq_u8(inv_round(vaesimcq_u8(b0)), k);
            b1 = veorq_u8(inv_round(vaesimcq_u8(b1)), k);
            b2 = veorq_u8(inv_round(vaesimcq_u8(b2)), k);
            b3 = veorq_u8(inv_round(vaesimcq_u8(b3)), k);
            b4 = veorq_u8(inv_round(vaesimcq_u8(b4)), k);
            b5 = veorq_u8(inv_round(vaesimcq_u8(b5)), k);
            b6 = veorq_u8(inv_round(vaesimcq_u8(b6)), k);
            b7 = veorq_u8(inv_round(vaesimcq_u8(b7)), k);
        }
        vst1q_u8(dst + 16 * (i + 0), b0);
        vst1q_u8(dst + 16 * (i + 1), b1);
        vst1q_u8(dst + 16 * (i + 2), b2);
        vst1q_u8(dst + 16 * (i + 3), b3);
        vst1q_u8(dst + 16 * (i + 4), b4);
        vst1q_u8(dst + 16 * (i + 5), b5);
        vst1q_u8(dst + 16 * (i + 6), b6);
        vst1q_u8(dst + 16 * (i + 7), b7);
    }
    for (; i < nblocks; i++) {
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

/* Eight blocks, one round key loaded at a time: the fused kernel below keeps
 * eight ciphertext copies live, so the keys cannot all sit in registers. */
CC_AES_ARMV8_TARGET static inline __attribute__((always_inline)) void
decrypt_8(const struct ccaes_key *key, uint8x16_t b[8])
{
    uint8x16_t k = load_key(key, key->rounds);

    for (int j = 0; j < 8; j++) {
        b[j] = veorq_u8(b[j], k);
    }
    k = load_key(key, key->rounds - 1);
    for (int j = 0; j < 8; j++) {
        b[j] = veorq_u8(inv_round(b[j]), k);
    }
    for (unsigned round = key->rounds - 1; round >= 1; round--) {
        k = load_key(key, round - 1);
        for (int j = 0; j < 8; j++) {
            b[j] = veorq_u8(inv_round(vaesimcq_u8(b[j])), k);
        }
    }
}

/* One pass: the chaining XOR runs in registers before each store, and every
 * ciphertext block is loaded first, so `out` may alias `in`. */
CC_AES_ARMV8_TARGET static void aes_cbc_decrypt(const struct ccaes_key *key, unsigned char *iv,
                                                size_t nblocks, const void *in, void *out)
{
    const unsigned char *src = (const unsigned char *)in;
    unsigned char *dst = (unsigned char *)out;
    uint8x16_t chain = vld1q_u8(iv);
    size_t i = 0;

    for (; i + 8 <= nblocks; i += 8) {
        uint8x16_t ct[8];
        uint8x16_t b[8];

        for (int j = 0; j < 8; j++) {
            ct[j] = vld1q_u8(src + 16 * (i + (size_t)j));
            b[j] = ct[j];
        }
        decrypt_8(key, b);
        vst1q_u8(dst + 16 * (i + 0), veorq_u8(b[0], chain));
        for (int j = 1; j < 8; j++) {
            vst1q_u8(dst + 16 * (i + (size_t)j), veorq_u8(b[j], ct[j - 1]));
        }
        chain = ct[7];
    }
    for (; i < nblocks; i++) {
        uint8x16_t ct = vld1q_u8(src + 16 * i);

        vst1q_u8(dst + 16 * i, veorq_u8(decrypt_one(key, ct), chain));
        chain = ct;
    }
    vst1q_u8(iv, chain);
}

/* Eight blocks through all rounds with the round keys loaded once: the fused
 * CTR kernel below feeds it eight independent counters. */
CC_AES_ARMV8_TARGET static inline __attribute__((always_inline)) void
encrypt_8(const struct ccaes_key *key, uint8x16_t b[8])
{
    uint8x16_t rk[15];
    unsigned r;

    for (r = 0; r <= key->rounds; r++) {
        rk[r] = load_key(key, r);
    }
    for (int j = 0; j < 8; j++) {
        b[j] = vaesmcq_u8(vaeseq_u8(b[j], rk[0]));
    }
    for (r = 1; r + 1 < key->rounds; r++) {
        for (int j = 0; j < 8; j++) {
            b[j] = vaesmcq_u8(vaeseq_u8(b[j], rk[r]));
        }
    }
    for (int j = 0; j < 8; j++) {
        b[j] = veorq_u8(vaeseq_u8(b[j], rk[key->rounds - 1]), rk[key->rounds]);
    }
}

/* Four blocks through all rounds, the shape the fused GCM kernel runs: it
 * keeps its live set (four counters, four H powers) inside the vector
 * registers instead of spilling. */
CC_AES_ARMV8_TARGET static inline __attribute__((always_inline)) void
encrypt_4(const struct ccaes_key *key, uint8x16_t b[4])
{
    uint8x16_t rk[15];
    unsigned r;

    for (r = 0; r <= key->rounds; r++) {
        rk[r] = load_key(key, r);
    }
    for (int j = 0; j < 4; j++) {
        b[j] = vaesmcq_u8(vaeseq_u8(b[j], rk[0]));
    }
    for (r = 1; r + 1 < key->rounds; r++) {
        for (int j = 0; j < 4; j++) {
            b[j] = vaesmcq_u8(vaeseq_u8(b[j], rk[r]));
        }
    }
    for (int j = 0; j < 4; j++) {
        b[j] = veorq_u8(vaeseq_u8(b[j], rk[key->rounds - 1]), rk[key->rounds]);
    }
}

/* The counter is big-endian, so the low 32-bit field is the last four bytes:
 * byte-swapping the words, adding, and swapping back moves that field and
 * nothing else. `ctr_fits` has already established that the field cannot carry
 * out inside the run, which is what makes the 32-bit add the whole advance. */
CC_AES_ARMV8_TARGET static inline __attribute__((always_inline)) uint32x4_t ctr_add(uint32x4_t ctr,
                                                                                    uint32_t add)
{
    const uint32_t inc[4] = {0, 0, 0, add};

    return vaddq_u32(ctr, vld1q_u32(inc));
}

CC_AES_ARMV8_TARGET static inline __attribute__((always_inline)) uint8x16_t
ctr_block(uint32x4_t ctr, uint32_t add)
{
    return vrev32q_u8(vreinterpretq_u8_u32(ctr_add(ctr, add)));
}

/* Why: a literal round count is what lets rk[] live in registers, not the frame. */
#define CTR_STREAM(NR, W)                                                                          \
    do {                                                                                           \
        uint8x16_t rk[(NR) + 1];                                                                   \
        const uint32x4_t one =                                                                     \
            vreinterpretq_u32_u64(vcombine_u64(vdup_n_u64(0), vdup_n_u64((uint64_t)1 << 32)));     \
        for (int r = 0; r <= (NR); r++) {                                                          \
            rk[r] = load_key(key, (unsigned)r);                                                    \
        }                                                                                          \
        while (i + (W) <= nblocks) {                                                               \
            uint8x16_t b[(W)];                                                                     \
            uint32x4_t c = ctr;                                                                    \
            for (int j = 0; j < (W); j++) {                                                        \
                b[j] = vrev32q_u8(vreinterpretq_u8_u32(c));                                        \
                c = vaddq_u32(c, one);                                                             \
            }                                                                                      \
            ctr = c;                                                                               \
            for (int r = 0; r + 1 < (NR); r++) {                                                   \
                for (int j = 0; j < (W); j++) {                                                    \
                    b[j] = vaesmcq_u8(vaeseq_u8(b[j], rk[r]));                                     \
                }                                                                                  \
            }                                                                                      \
            for (int j = 0; j < (W); j++) {                                                        \
                b[j] = veorq_u8(veorq_u8(vaeseq_u8(b[j], rk[(NR) - 1]), rk[NR]),                   \
                                vld1q_u8(src + 16 * (i + (size_t)j)));                             \
                vst1q_u8(dst + 16 * (i + (size_t)j), b[j]);                                        \
            }                                                                                      \
            i += (W);                                                                              \
        }                                                                                          \
    } while (0)

CC_AES_ARMV8_TARGET static size_t aes_ctr_stream(const struct ccaes_key *key, uint32x4_t *ctrp,
                                                 size_t nblocks, const unsigned char *src,
                                                 unsigned char *dst)
{
    uint32x4_t ctr = *ctrp;
    size_t i = 0;

    /* Why: 64-block batches divide by 16 and 8, so only short buffers reach the 4. */
    if (key->rounds == 10) {
        CTR_STREAM(10, 16);
        CTR_STREAM(10, 4);
    }
    else if (key->rounds == 12) {
        CTR_STREAM(12, 16);
        CTR_STREAM(12, 4);
    }
    else {
        CTR_STREAM(14, 8);
        CTR_STREAM(14, 4);
    }
    *ctrp = ctr;
    return i;
}

CC_AES_ARMV8_TARGET static void aes_ctr_blocks(const struct ccaes_key *key, unsigned char *counter,
                                               size_t nblocks, const void *in, void *out)
{
    const unsigned char *src = (const unsigned char *)in;
    unsigned char *dst = (unsigned char *)out;
    uint32x4_t ctr = vreinterpretq_u32_u8(vrev32q_u8(vld1q_u8(counter)));
    size_t i = aes_ctr_stream(key, &ctr, nblocks, src, dst);

    for (; i < nblocks; i++) {
        uint8x16_t b = encrypt_one(key, ctr_block(ctr, 0));

        vst1q_u8(dst + 16 * i, veorq_u8(b, vld1q_u8(src + 16 * i)));
        ctr = ctr_add(ctr, 1);
    }
    vst1q_u8(counter, vrev32q_u8(vreinterpretq_u8_u32(ctr)));
}

/* The GCM batch: eight counters through all rounds, XORed with the data and
 * folded into GHASH in the same pass, so the AES pipes and the polynomial
 * multiply pipes run together instead of in two passes over the buffer. The
 * fused kernel covers the groups of eight; the C path keeps H^1..H^8 and
 * finishes a four-block group and a one-to-three block tail. */
CC_AES_ARMV8_TARGET static int aes_gcm_blocks(const struct ccaes_key *key, const uint64_t h[2],
                                              uint64_t y[2], unsigned char *counter, size_t nblocks,
                                              const void *in, void *out, int decrypt,
                                              unsigned char *keystream)
{
    const unsigned char *src = (const unsigned char *)in;
    unsigned char *dst = (unsigned char *)out;
    uint32x4_t ctr = vreinterpretq_u32_u8(vrev32q_u8(vld1q_u8(counter)));
    uint64x2_t hv = gh_load(h);
    uint64x2_t yv = gh_load(y);
    uint64x2_t hp[8];
    uint8x16_t last;
    uint32_t c = ((uint32_t)counter[12] << 24) | ((uint32_t)counter[13] << 16) |
                 ((uint32_t)counter[14] << 8) | (uint32_t)counter[15];
    size_t i = 0;

    if (nblocks == 0 || (uint64_t)c + nblocks > 0xffffffffULL) {
        return -1;
    }

    if (nblocks >= 8 && nblocks * 16u >= (size_t)CC_AES_GCM8_MIN_BYTES) {
        struct ccaes_gcm8_args args = {
            .key = key,
            .hp = hp,
            .y = &yv,
            .ctr = &ctr,
            .src = src,
            .dst = dst,
            .groups = nblocks / 8,
            .last = (unsigned char *)&last,
            .decrypt = (uint64_t)decrypt,
        };

        gh_powers(hp, 8, hv);
        /* Why: the fused kernel is aese+pmull with eor3, so it needs both. */
        if (cc_cpu_has(CC_CPU_ARM_PMULL | CC_CPU_ARM_SHA3)) {
            ccaes_armv8_gcm8(&args);
            i = (nblocks / 8) * 8;
        }
        else {
            uint8x16_t ks[8];

            for (int j = 0; j < 8; j++) {
                ks[j] = ctr_block(ctr, (uint32_t)j + 1);
            }
            encrypt_8(key, ks);
            ctr = ctr_add(ctr, 8);
            for (; i + 8 <= nblocks; i += 8) {
                uint64x2_t x[8];

                for (int j = 0; j < 8; j++) {
                    uint8x16_t m = vld1q_u8(src + 16 * (i + (size_t)j));
                    uint8x16_t ct = veorq_u8(m, ks[j]);

                    vst1q_u8(dst + 16 * (i + (size_t)j), ct);
                    x[j] = rev_block(decrypt ? m : ct);
                }
                last = ks[7];
                if (i + 16 <= nblocks) {
                    uint8x16_t nx[8];

                    for (int j = 0; j < 8; j++) {
                        nx[j] = ctr_block(ctr, (uint32_t)j + 1);
                    }
                    encrypt_8(key, nx);
                    ctr = ctr_add(ctr, 8);
                    for (int j = 0; j < 8; j++) {
                        ks[j] = nx[j];
                    }
                }
                yv = gh_fold8(hp, yv, x);
            }
        }
    }
    else if (nblocks >= 4) {
        gh_powers(hp, 4, hv);
    }
    for (; i + 4 <= nblocks; i += 4) {
        uint8x16_t b[4];
        uint64x2_t x[4];

        for (int j = 0; j < 4; j++) {
            b[j] = ctr_block(ctr, (uint32_t)j + 1);
        }
        encrypt_4(key, b);
        for (int j = 0; j < 4; j++) {
            uint8x16_t m = vld1q_u8(src + 16 * (i + (size_t)j));
            uint8x16_t ct = veorq_u8(m, b[j]);

            vst1q_u8(dst + 16 * (i + (size_t)j), ct);
            x[j] = rev_block(decrypt ? m : ct);
        }
        yv = gh_fold4(hp, yv, x);
        ctr = ctr_add(ctr, 4);
        last = b[3];
    }
    for (; i < nblocks; i++) {
        uint8x16_t b = encrypt_one(key, ctr_block(ctr, 1));
        uint8x16_t m = vld1q_u8(src + 16 * i);
        uint8x16_t ct = veorq_u8(m, b);

        vst1q_u8(dst + 16 * i, ct);
        yv = gfmul(veorq_u64(yv, rev_block(decrypt ? m : ct)), hv);
        ctr = ctr_add(ctr, 1);
        last = b;
    }

    vst1q_u8(keystream, last);
    vst1q_u8(counter, vrev32q_u8(vreinterpretq_u8_u32(ctr)));
    gh_store(y, yv);

    return 0;
}

/* One step of the XTS tweak: a little-endian 128-bit shift with 0x87 folded in
 * for the bit that leaves the top. */
CC_AES_ARMV8_TARGET static inline __attribute__((always_inline)) uint8x16_t xts_alpha1(uint8x16_t t)
{
    static const uint8_t red[16] = {0x87, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
    uint8x16_t carry = vshrq_n_u8(t, 7);
    uint8x16_t up = vextq_u8(vdupq_n_u8(0), carry, 15);
    uint8x16_t hi = vceqq_u8(vandq_u8(vdupq_laneq_u8(t, 15), vdupq_n_u8(0x80)), vdupq_n_u8(0x80));

    return veorq_u8(vorrq_u8(vshlq_n_u8(t, 1), up), vandq_u8(hi, vld1q_u8(red)));
}

/* Eight of those steps at once: a byte shift plus one carryless multiply of the
 * byte that leaves the top, so the chain of eight tweaks stays in registers. */
CC_AES_ARMV8_TARGET static inline __attribute__((always_inline)) uint8x16_t xts_alpha8(uint8x16_t t)
{
    poly8x8_t top = vreinterpret_p8_u64(vget_low_u64(vreinterpretq_u64_u8(vextq_u8(t, t, 15))));
    poly16x8_t red = vmull_p8(top, vreinterpret_p8_u64(vdup_n_u64(0x87)));

    return veorq_u8(vextq_u8(vdupq_n_u8(0), t, 15), vreinterpretq_u8_p16(red));
}

/* The whole data unit in one pass: mask, cipher and unmask each block without a
 * buffer, and leave `t` at the next unit's start. */
CC_AES_ARMV8_TARGET static int aes_xts_blocks(const struct ccaes_key *key, unsigned char *t,
                                              int decrypt, size_t nblocks, const void *in,
                                              void *out)
{
    const unsigned char *src = (const unsigned char *)in;
    unsigned char *dst = (unsigned char *)out;
    uint8x16_t tw[8];
    size_t i = 0;

    tw[0] = vld1q_u8(t);
    for (int j = 1; j < 8; j++) {
        tw[j] = xts_alpha1(tw[j - 1]);
    }
    for (; i + 8 <= nblocks; i += 8) {
        uint8x16_t b[8];

        for (int j = 0; j < 8; j++) {
            b[j] = veorq_u8(vld1q_u8(src + 16 * (i + (size_t)j)), tw[j]);
        }
        if (decrypt != 0) {
            decrypt_8(key, b);
        }
        else {
            encrypt_8(key, b);
        }
        for (int j = 0; j < 8; j++) {
            vst1q_u8(dst + 16 * (i + (size_t)j), veorq_u8(b[j], tw[j]));
            tw[j] = xts_alpha8(tw[j]);
        }
    }
    for (; i < nblocks; i++) {
        uint8x16_t b = veorq_u8(vld1q_u8(src + 16 * i), tw[0]);

        b = decrypt != 0 ? decrypt_one(key, b) : encrypt_one(key, b);
        vst1q_u8(dst + 16 * i, veorq_u8(b, tw[0]));
        tw[0] = xts_alpha1(tw[0]);
    }
    vst1q_u8(t, tw[0]);

    return 0;
}

static const struct ccaes_impl armv8 = {
    .name = "armv8-aes",
    .encrypt_blocks = aes_encrypt_blocks,
    .decrypt_blocks = aes_decrypt_blocks,
    .cbc_encrypt = aes_cbc_encrypt,
    .cbc_decrypt = aes_cbc_decrypt,
    .ctr_blocks = aes_ctr_blocks,
    .gcm_blocks = aes_gcm_blocks,
    .xts_blocks = aes_xts_blocks,
};

/*
 * SubWord of the key schedule on the AES instructions. `aese` with a zero
 * round key is AddRoundKey(0), SubBytes, ShiftRows, so its ShiftRows is undone
 * by reading the four S-box bytes out of the columns they land in: the word's
 * bytes enter column 0 and leave the instruction at byte offsets 0, 13, 10 and
 * 7, which `vqtbl1q_u8` gathers back into order. One instruction pair per
 * four S-box lookups, and no data-dependent address anywhere.
 */
CC_AES_ARMV8_TARGET uint32_t ccaes_armv8_sub_word(uint32_t w)
{
    static const uint8_t gather[16] = {0,  13, 10, 7,  16, 16, 16, 16,
                                       16, 16, 16, 16, 16, 16, 16, 16};
    uint8x16_t v = vdupq_n_u8(0);
    uint64_t lane;

    v = vsetq_lane_u8((uint8_t)(w >> 24), v, 0);
    v = vsetq_lane_u8((uint8_t)(w >> 16), v, 1);
    v = vsetq_lane_u8((uint8_t)(w >> 8), v, 2);
    v = vsetq_lane_u8((uint8_t)w, v, 3);
    v = vaeseq_u8(v, vdupq_n_u8(0));
    v = vqtbl1q_u8(v, vld1q_u8(gather));
    lane = vgetq_lane_u64(vreinterpretq_u64_u8(v), 0);
    return (uint32_t)(lane & 0xffu) << 24 | (uint32_t)((lane >> 8) & 0xffu) << 16 |
           (uint32_t)((lane >> 16) & 0xffu) << 8 | (uint32_t)((lane >> 24) & 0xffu);
}

const struct ccaes_impl *ccaes_armv8_impl(void)
{
    return &armv8;
}

#endif /* __aarch64__ */
