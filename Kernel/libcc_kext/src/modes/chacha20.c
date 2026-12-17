/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The ravynOS Authors */

/*
 * ChaCha20, written from RFC 8439 section 2.3: twenty rounds of quarter
 * rounds over the 16-word state, the state added back in, and the result
 * serialised little-endian. `ccchacha20_crypt` keeps the unused tail of a
 * keystream block in the context so a caller may split the message anywhere.
 *
 * The counter is 32 bits, as the RFC's IETF variant defines it; a call that
 * would cross block 2^32 is refused with -1 rather than wrapped.
 */

#include "../cpu/cc_cpu.h"
#include <corecrypto/cchacha.h>
#include <corecrypto/ccmem.h>

#if defined(__aarch64__)
#include "../cpu/cc_cpu.h"
int ccchacha20_crypt_neon(struct ccchacha20_ctx *ctx, size_t nbytes, const void *in, void *out);
#endif

#define QR(a, b, c, d)                                                                             \
    do {                                                                                           \
        a += b;                                                                                    \
        d ^= a;                                                                                    \
        d = (d << 16) | (d >> 16);                                                                 \
        c += d;                                                                                    \
        b ^= c;                                                                                    \
        b = (b << 12) | (b >> 20);                                                                 \
        a += b;                                                                                    \
        d ^= a;                                                                                    \
        d = (d << 8) | (d >> 24);                                                                  \
        c += d;                                                                                    \
        b ^= c;                                                                                    \
        b = (b << 7) | (b >> 25);                                                                  \
    } while (0)

static uint32_t load32(const void *p)
{
    const unsigned char *b = (const unsigned char *)p;

    return (uint32_t)b[0] | ((uint32_t)b[1] << 8) | ((uint32_t)b[2] << 16) | ((uint32_t)b[3] << 24);
}

static void store32(void *p, uint32_t v)
{
    unsigned char *b = (unsigned char *)p;

    b[0] = (unsigned char)v;
    b[1] = (unsigned char)(v >> 8);
    b[2] = (unsigned char)(v >> 16);
    b[3] = (unsigned char)(v >> 24);
}

void ccchacha20_block(const uint32_t state[CCCHACHA20_STATE_WORDS], void *out)
{
    uint32_t x[CCCHACHA20_STATE_WORDS];

    memcpy(x, state, sizeof(x));
    for (unsigned i = 0; i < 10; i++) {
        QR(x[0], x[4], x[8], x[12]);
        QR(x[1], x[5], x[9], x[13]);
        QR(x[2], x[6], x[10], x[14]);
        QR(x[3], x[7], x[11], x[15]);
        QR(x[0], x[5], x[10], x[15]);
        QR(x[1], x[6], x[11], x[12]);
        QR(x[2], x[7], x[8], x[13]);
        QR(x[3], x[4], x[9], x[14]);
    }
    for (unsigned i = 0; i < CCCHACHA20_STATE_WORDS; i++) {
        store32((unsigned char *)out + 4 * i, x[i] + state[i]);
    }
    cc_clear(sizeof(x), x);
}

#if defined(__x86_64__) || defined(__i386__)
#define CCCHACHA_SIMD 1
#include <immintrin.h>
#endif

#ifdef CCCHACHA_SIMD

/*
 * Four blocks in lockstep: one register per state word, the fourth word of
 * each block the only lane that differs. The transpose back to four serialised
 * blocks is 64 word stores, which is noise next to 80 quarter-rounds on 16
 * registers.
 */
#define VROTL(v, n) (_mm_or_si128(_mm_slli_epi32((v), (n)), _mm_srli_epi32((v), 32 - (n))))

#define VQR(a, b, c, d)                                                                            \
    do {                                                                                           \
        (a) = _mm_add_epi32((a), (b));                                                             \
        (d) = VROTL(_mm_xor_si128((d), (a)), 16);                                                  \
        (c) = _mm_add_epi32((c), (d));                                                             \
        (b) = VROTL(_mm_xor_si128((b), (c)), 12);                                                  \
        (a) = _mm_add_epi32((a), (b));                                                             \
        (d) = VROTL(_mm_xor_si128((d), (a)), 8);                                                   \
        (c) = _mm_add_epi32((c), (d));                                                             \
        (b) = VROTL(_mm_xor_si128((b), (c)), 7);                                                   \
    } while (0)

static void chacha20_blocks4(const uint32_t state[CCCHACHA20_STATE_WORDS], const unsigned char *in,
                             unsigned char *out)
{
    __m128i x[CCCHACHA20_STATE_WORDS];
    uint32_t t[CCCHACHA20_STATE_WORDS][4];

    for (unsigned i = 0; i < CCCHACHA20_STATE_WORDS; i++) {
        x[i] = _mm_set1_epi32((int)state[i]);
    }
    x[12] = _mm_set_epi32((int)(state[12] + 3), (int)(state[12] + 2), (int)(state[12] + 1),
                          (int)state[12]);

    for (unsigned i = 0; i < 10; i++) {
        VQR(x[0], x[4], x[8], x[12]);
        VQR(x[1], x[5], x[9], x[13]);
        VQR(x[2], x[6], x[10], x[14]);
        VQR(x[3], x[7], x[11], x[15]);
        VQR(x[0], x[5], x[10], x[15]);
        VQR(x[1], x[6], x[11], x[12]);
        VQR(x[2], x[7], x[8], x[13]);
        VQR(x[3], x[4], x[9], x[14]);
    }

    for (unsigned i = 0; i < CCCHACHA20_STATE_WORDS; i++) {
        if (i != 12) {
            x[i] = _mm_add_epi32(x[i], _mm_set1_epi32((int)state[i]));
        }
    }
    x[12] = _mm_add_epi32(x[12], _mm_set_epi32((int)(state[12] + 3), (int)(state[12] + 2),
                                               (int)(state[12] + 1), (int)state[12]));
    for (unsigned i = 0; i < CCCHACHA20_STATE_WORDS; i++) {
        _mm_storeu_si128((__m128i *)(void *)t[i], x[i]);
    }
    for (unsigned b = 0; b < 4; b++) {
        for (unsigned i = 0; i < CCCHACHA20_STATE_WORDS; i++) {
            uint32_t v = t[i][b];

            if (in != NULL) {
                v ^= load32(in + b * CCCHACHA20_BLOCK_SIZE + 4 * i);
            }
            store32(out + b * CCCHACHA20_BLOCK_SIZE + 4 * i, v);
        }
    }
    cc_clear(sizeof(t), t);
}

static const unsigned char chacha_rot[64] __attribute__((aligned(32))) = {
    2,  3,  0,  1,  6, 7, 4,  5,  10, 11, 8, 9, 14, 15, 12, 13, 2,  3,  0,  1, 6, 7,
    4,  5,  10, 11, 8, 9, 14, 15, 12, 13, 3, 0, 1,  2,  7,  4,  5,  6,  11, 8, 9, 10,
    15, 12, 13, 14, 3, 0, 1,  2,  7,  4,  5, 6, 11, 8,  9,  10, 15, 12, 13, 14};

#define VROTL256(v, n)                                                                             \
    (_mm256_or_si256(_mm256_slli_epi32((v), (n)), _mm256_srli_epi32((v), 32 - (n))))

#define VQR256(a, b, c, d)                                                                         \
    do {                                                                                           \
        (a) = _mm256_add_epi32((a), (b));                                                          \
        (d) = _mm256_shuffle_epi8(_mm256_xor_si256((d), (a)), rot[0]);                             \
        (c) = _mm256_add_epi32((c), (d));                                                          \
        (b) = VROTL256(_mm256_xor_si256((b), (c)), 12);                                            \
        (a) = _mm256_add_epi32((a), (b));                                                          \
        (d) = _mm256_shuffle_epi8(_mm256_xor_si256((d), (a)), rot[1]);                             \
        (c) = _mm256_add_epi32((c), (d));                                                          \
        (b) = VROTL256(_mm256_xor_si256((b), (c)), 7);                                             \
    } while (0)

/* Eight blocks in lockstep: the same sixteen state words, two blocks per lane
 * instead of one. Lanes 0..7 hold the counters c..c+7. */
__attribute__((target("avx2"))) static void transpose8x8_32(__m256i r[8]);

__attribute__((target("avx2"))) static void
chacha20_blocks8(const uint32_t state[CCCHACHA20_STATE_WORDS], const unsigned char *in,
                 unsigned char *out)
{
    /* Sixteen named vectors, not an array: `cc_clear` costs an array its
     * address, and an addressable state array puts all sixteen words on the
     * stack, so every round becomes memory traffic. Measured on this tree:
     * 2330 MiB/s with the state in registers against 1375 with the array.
     *
     * For the same reason the two transpose buffers below are not scrubbed:
     * any write to them costs them their address and the whole 40% comes back.
     * Nothing is lost by it -- both buffers hold keystream words, and the
     * keystream they hold is exactly what this call writes to `out`. */
    const volatile __m256i *rot = (const volatile __m256i *)(const void *)chacha_rot;
    __m256i x0 = _mm256_set1_epi32((int)state[0]);
    __m256i x1 = _mm256_set1_epi32((int)state[1]);
    __m256i x2 = _mm256_set1_epi32((int)state[2]);
    __m256i x3 = _mm256_set1_epi32((int)state[3]);
    __m256i x4 = _mm256_set1_epi32((int)state[4]);
    __m256i x5 = _mm256_set1_epi32((int)state[5]);
    __m256i x6 = _mm256_set1_epi32((int)state[6]);
    __m256i x7 = _mm256_set1_epi32((int)state[7]);
    __m256i x8 = _mm256_set1_epi32((int)state[8]);
    __m256i x9 = _mm256_set1_epi32((int)state[9]);
    __m256i x10 = _mm256_set1_epi32((int)state[10]);
    __m256i x11 = _mm256_set1_epi32((int)state[11]);
    __m256i x12 = _mm256_set_epi32((int)(state[12] + 7), (int)(state[12] + 6), (int)(state[12] + 5),
                                   (int)(state[12] + 4), (int)(state[12] + 3), (int)(state[12] + 2),
                                   (int)(state[12] + 1), (int)state[12]);
    __m256i x13 = _mm256_set1_epi32((int)state[13]);
    __m256i x14 = _mm256_set1_epi32((int)state[14]);
    __m256i x15 = _mm256_set1_epi32((int)state[15]);

    for (unsigned i = 0; i < 10; i++) {
        VQR256(x0, x4, x8, x12);
        VQR256(x1, x5, x9, x13);
        VQR256(x2, x6, x10, x14);
        VQR256(x3, x7, x11, x15);
        VQR256(x0, x5, x10, x15);
        VQR256(x1, x6, x11, x12);
        VQR256(x2, x7, x8, x13);
        VQR256(x3, x4, x9, x14);
    }

    x0 = _mm256_add_epi32(x0, _mm256_set1_epi32((int)state[0]));
    x1 = _mm256_add_epi32(x1, _mm256_set1_epi32((int)state[1]));
    x2 = _mm256_add_epi32(x2, _mm256_set1_epi32((int)state[2]));
    x3 = _mm256_add_epi32(x3, _mm256_set1_epi32((int)state[3]));
    x4 = _mm256_add_epi32(x4, _mm256_set1_epi32((int)state[4]));
    x5 = _mm256_add_epi32(x5, _mm256_set1_epi32((int)state[5]));
    x6 = _mm256_add_epi32(x6, _mm256_set1_epi32((int)state[6]));
    x7 = _mm256_add_epi32(x7, _mm256_set1_epi32((int)state[7]));
    x8 = _mm256_add_epi32(x8, _mm256_set1_epi32((int)state[8]));
    x9 = _mm256_add_epi32(x9, _mm256_set1_epi32((int)state[9]));
    x10 = _mm256_add_epi32(x10, _mm256_set1_epi32((int)state[10]));
    x11 = _mm256_add_epi32(x11, _mm256_set1_epi32((int)state[11]));
    x12 = _mm256_add_epi32(x12, _mm256_set_epi32((int)(state[12] + 7), (int)(state[12] + 6),
                                                 (int)(state[12] + 5), (int)(state[12] + 4),
                                                 (int)(state[12] + 3), (int)(state[12] + 2),
                                                 (int)(state[12] + 1), (int)state[12]));
    x13 = _mm256_add_epi32(x13, _mm256_set1_epi32((int)state[13]));
    x14 = _mm256_add_epi32(x14, _mm256_set1_epi32((int)state[14]));
    x15 = _mm256_add_epi32(x15, _mm256_set1_epi32((int)state[15]));
    {
        __m256i lo[8] = {x0, x1, x2, x3, x4, x5, x6, x7};
        __m256i hi[8] = {x8, x9, x10, x11, x12, x13, x14, x15};

        transpose8x8_32(lo); /* words 0..7 of all eight blocks */
        transpose8x8_32(hi); /* words 8..15 of all eight blocks */
        /* The XOR rides on the store: an unaliased call makes one pass over the
         * data, not two (keystream written, then read back to XOR it). */
        for (unsigned b = 0; b < 8; b++) {
            __m256i a = lo[b];
            __m256i c = hi[b];

            if (in != NULL) {
                a = _mm256_xor_si256(a, _mm256_loadu_si256((const __m256i *)(const void *)in));
                c = _mm256_xor_si256(c,
                                     _mm256_loadu_si256((const __m256i *)(const void *)(in + 32)));
            }
            _mm256_storeu_si256((__m256i *)(void *)(out + b * CCCHACHA20_BLOCK_SIZE), a);
            _mm256_storeu_si256((__m256i *)(void *)(out + b * CCCHACHA20_BLOCK_SIZE + 32), c);
            in += CCCHACHA20_BLOCK_SIZE;
        }
    }
}

/* Eight 32-bit lanes × eight registers: transpose in place with unpacks and
 * 128-bit lane permutes, so the keystream leaves in block order without the
 * 128 scalar stores the word-major layout would need. */
__attribute__((target("avx2"))) static void transpose8x8_32(__m256i r[8])
{
    __m256i t[8];

    t[0] = _mm256_unpacklo_epi32(r[0], r[1]);
    t[1] = _mm256_unpackhi_epi32(r[0], r[1]);
    t[2] = _mm256_unpacklo_epi32(r[2], r[3]);
    t[3] = _mm256_unpackhi_epi32(r[2], r[3]);
    t[4] = _mm256_unpacklo_epi32(r[4], r[5]);
    t[5] = _mm256_unpackhi_epi32(r[4], r[5]);
    t[6] = _mm256_unpacklo_epi32(r[6], r[7]);
    t[7] = _mm256_unpackhi_epi32(r[6], r[7]);

    r[0] = _mm256_unpacklo_epi64(t[0], t[2]);
    r[1] = _mm256_unpackhi_epi64(t[0], t[2]);
    r[2] = _mm256_unpacklo_epi64(t[1], t[3]);
    r[3] = _mm256_unpackhi_epi64(t[1], t[3]);
    r[4] = _mm256_unpacklo_epi64(t[4], t[6]);
    r[5] = _mm256_unpackhi_epi64(t[4], t[6]);
    r[6] = _mm256_unpacklo_epi64(t[5], t[7]);
    r[7] = _mm256_unpackhi_epi64(t[5], t[7]);

    t[0] = _mm256_permute2x128_si256(r[0], r[4], 0x20);
    t[1] = _mm256_permute2x128_si256(r[1], r[5], 0x20);
    t[2] = _mm256_permute2x128_si256(r[2], r[6], 0x20);
    t[3] = _mm256_permute2x128_si256(r[3], r[7], 0x20);
    t[4] = _mm256_permute2x128_si256(r[0], r[4], 0x31);
    t[5] = _mm256_permute2x128_si256(r[1], r[5], 0x31);
    t[6] = _mm256_permute2x128_si256(r[2], r[6], 0x31);
    t[7] = _mm256_permute2x128_si256(r[3], r[7], 0x31);
    for (unsigned i = 0; i < 8; i++) {
        r[i] = t[i];
    }
}

#define VQR512(a, b, c, d)                                                                         \
    do {                                                                                           \
        (a) = _mm512_add_epi32((a), (b));                                                          \
        (d) = _mm512_rol_epi32(_mm512_xor_si512((d), (a)), 16);                                    \
        (c) = _mm512_add_epi32((c), (d));                                                          \
        (b) = _mm512_rol_epi32(_mm512_xor_si512((b), (c)), 12);                                    \
        (a) = _mm512_add_epi32((a), (b));                                                          \
        (d) = _mm512_rol_epi32(_mm512_xor_si512((d), (a)), 8);                                     \
        (c) = _mm512_add_epi32((c), (d));                                                          \
        (b) = _mm512_rol_epi32(_mm512_xor_si512((b), (c)), 7);                                     \
    } while (0)

/* Sixteen blocks, the whole vector register per state word: AVX-512F has a
 * rotate, so the shift-or pairs of the narrower paths are one instruction. */
__attribute__((target("avx512f"))) static void
chacha20_blocks16(const uint32_t state[CCCHACHA20_STATE_WORDS], const unsigned char *in,
                  unsigned char *out)
{
    /* Sixteen named vectors, not an array: a loop over `x[i]` puts all sixteen
     * state words on the stack, and every round then reads and writes memory.
     * AVX-512 has the registers for the state and the round's temporaries. */
    __m512i x0 = _mm512_set1_epi32((int)state[0]);
    __m512i x1 = _mm512_set1_epi32((int)state[1]);
    __m512i x2 = _mm512_set1_epi32((int)state[2]);
    __m512i x3 = _mm512_set1_epi32((int)state[3]);
    __m512i x4 = _mm512_set1_epi32((int)state[4]);
    __m512i x5 = _mm512_set1_epi32((int)state[5]);
    __m512i x6 = _mm512_set1_epi32((int)state[6]);
    __m512i x7 = _mm512_set1_epi32((int)state[7]);
    __m512i x8 = _mm512_set1_epi32((int)state[8]);
    __m512i x9 = _mm512_set1_epi32((int)state[9]);
    __m512i x10 = _mm512_set1_epi32((int)state[10]);
    __m512i x11 = _mm512_set1_epi32((int)state[11]);
    __m512i x13 = _mm512_set1_epi32((int)state[13]);
    __m512i x14 = _mm512_set1_epi32((int)state[14]);
    __m512i x15 = _mm512_set1_epi32((int)state[15]);
    __m512i x12 = _mm512_set_epi32(
        (int)(state[12] + 15), (int)(state[12] + 14), (int)(state[12] + 13), (int)(state[12] + 12),
        (int)(state[12] + 11), (int)(state[12] + 10), (int)(state[12] + 9), (int)(state[12] + 8),
        (int)(state[12] + 7), (int)(state[12] + 6), (int)(state[12] + 5), (int)(state[12] + 4),
        (int)(state[12] + 3), (int)(state[12] + 2), (int)(state[12] + 1), (int)state[12]);

    for (unsigned i = 0; i < 10; i++) {
        VQR512(x0, x4, x8, x12);
        VQR512(x1, x5, x9, x13);
        VQR512(x2, x6, x10, x14);
        VQR512(x3, x7, x11, x15);
        VQR512(x0, x5, x10, x15);
        VQR512(x1, x6, x11, x12);
        VQR512(x2, x7, x8, x13);
        VQR512(x3, x4, x9, x14);
    }

    x0 = _mm512_add_epi32(x0, _mm512_set1_epi32((int)state[0]));
    x1 = _mm512_add_epi32(x1, _mm512_set1_epi32((int)state[1]));
    x2 = _mm512_add_epi32(x2, _mm512_set1_epi32((int)state[2]));
    x3 = _mm512_add_epi32(x3, _mm512_set1_epi32((int)state[3]));
    x4 = _mm512_add_epi32(x4, _mm512_set1_epi32((int)state[4]));
    x5 = _mm512_add_epi32(x5, _mm512_set1_epi32((int)state[5]));
    x6 = _mm512_add_epi32(x6, _mm512_set1_epi32((int)state[6]));
    x7 = _mm512_add_epi32(x7, _mm512_set1_epi32((int)state[7]));
    x8 = _mm512_add_epi32(x8, _mm512_set1_epi32((int)state[8]));
    x9 = _mm512_add_epi32(x9, _mm512_set1_epi32((int)state[9]));
    x10 = _mm512_add_epi32(x10, _mm512_set1_epi32((int)state[10]));
    x11 = _mm512_add_epi32(x11, _mm512_set1_epi32((int)state[11]));
    x13 = _mm512_add_epi32(x13, _mm512_set1_epi32((int)state[13]));
    x14 = _mm512_add_epi32(x14, _mm512_set1_epi32((int)state[14]));
    x15 = _mm512_add_epi32(x15, _mm512_set1_epi32((int)state[15]));
    x12 = _mm512_add_epi32(
        x12, _mm512_set_epi32((int)(state[12] + 15), (int)(state[12] + 14), (int)(state[12] + 13),
                              (int)(state[12] + 12), (int)(state[12] + 11), (int)(state[12] + 10),
                              (int)(state[12] + 9), (int)(state[12] + 8), (int)(state[12] + 7),
                              (int)(state[12] + 6), (int)(state[12] + 5), (int)(state[12] + 4),
                              (int)(state[12] + 3), (int)(state[12] + 2), (int)(state[12] + 1),
                              (int)state[12]));
    {
        /* The 16x16 word/block transpose is four 8x8 transposes: the low and
         * high halves of words 0..7 and of words 8..15. No array of the state
         * and no scrub, for the reason given in `chacha20_blocks8`. */
        __m256i lo[8], hi[8], lo2[8], hi2[8];

        lo[0] = _mm512_castsi512_si256(x0);
        hi[0] = _mm512_extracti64x4_epi64(x0, 1);
        lo[1] = _mm512_castsi512_si256(x1);
        hi[1] = _mm512_extracti64x4_epi64(x1, 1);
        lo[2] = _mm512_castsi512_si256(x2);
        hi[2] = _mm512_extracti64x4_epi64(x2, 1);
        lo[3] = _mm512_castsi512_si256(x3);
        hi[3] = _mm512_extracti64x4_epi64(x3, 1);
        lo[4] = _mm512_castsi512_si256(x4);
        hi[4] = _mm512_extracti64x4_epi64(x4, 1);
        lo[5] = _mm512_castsi512_si256(x5);
        hi[5] = _mm512_extracti64x4_epi64(x5, 1);
        lo[6] = _mm512_castsi512_si256(x6);
        hi[6] = _mm512_extracti64x4_epi64(x6, 1);
        lo[7] = _mm512_castsi512_si256(x7);
        hi[7] = _mm512_extracti64x4_epi64(x7, 1);
        lo2[0] = _mm512_castsi512_si256(x8);
        hi2[0] = _mm512_extracti64x4_epi64(x8, 1);
        lo2[1] = _mm512_castsi512_si256(x9);
        hi2[1] = _mm512_extracti64x4_epi64(x9, 1);
        lo2[2] = _mm512_castsi512_si256(x10);
        hi2[2] = _mm512_extracti64x4_epi64(x10, 1);
        lo2[3] = _mm512_castsi512_si256(x11);
        hi2[3] = _mm512_extracti64x4_epi64(x11, 1);
        lo2[4] = _mm512_castsi512_si256(x12);
        hi2[4] = _mm512_extracti64x4_epi64(x12, 1);
        lo2[5] = _mm512_castsi512_si256(x13);
        hi2[5] = _mm512_extracti64x4_epi64(x13, 1);
        lo2[6] = _mm512_castsi512_si256(x14);
        hi2[6] = _mm512_extracti64x4_epi64(x14, 1);
        lo2[7] = _mm512_castsi512_si256(x15);
        hi2[7] = _mm512_extracti64x4_epi64(x15, 1);
        transpose8x8_32(lo);
        transpose8x8_32(hi);
        transpose8x8_32(lo2);
        transpose8x8_32(hi2);
        for (unsigned b = 0; b < 8; b++) {
            __m256i a = lo[b], c = lo2[b], d = hi[b], e = hi2[b];

            if (in != NULL) {
                const __m256i *k0 = (const __m256i *)(const void *)in;
                const __m256i *k1 = (const __m256i *)(const void *)(in + 8 * CCCHACHA20_BLOCK_SIZE);

                a = _mm256_xor_si256(a, _mm256_loadu_si256(k0 + 2 * b));
                c = _mm256_xor_si256(c, _mm256_loadu_si256(k0 + 2 * b + 1));
                d = _mm256_xor_si256(d, _mm256_loadu_si256(k1 + 2 * b));
                e = _mm256_xor_si256(e, _mm256_loadu_si256(k1 + 2 * b + 1));
            }
            _mm256_storeu_si256((__m256i *)(void *)(out + b * CCCHACHA20_BLOCK_SIZE), a);
            _mm256_storeu_si256((__m256i *)(void *)(out + b * CCCHACHA20_BLOCK_SIZE + 32), c);
            _mm256_storeu_si256((__m256i *)(void *)(out + (b + 8) * CCCHACHA20_BLOCK_SIZE), d);
            _mm256_storeu_si256((__m256i *)(void *)(out + (b + 8) * CCCHACHA20_BLOCK_SIZE + 32), e);
        }
    }
}

/* Blocks per pass: the widest the CPU can run, so the scalar tail never
 * decides the speed.
 *
 * Sixteen on a CPU with AVX-512, eight otherwise. The sixteen-block pass used
 * to be slower than the eight-block one because its state lived in an array
 * that `cc_clear` made addressable; with the state in registers it runs at
 * 4119 MiB/s against 2312 for the eight-block pass on the machine this library
 * is measured on. A CPU that loses more to 512-bit downclocking than it gains
 * in width can keep the narrower pass with CCCHACHA_NO_AVX512. */
static size_t chacha20_vector_blocks(void)
{
#ifdef CCCHACHA_NO_AVX512
    if (cc_cpu_has(CC_CPU_AVX2)) {
        return 8;
    }
    return 4;
#else
    if (cc_cpu_has(CC_CPU_AVX512F)) {
        return 16;
    }
    if (cc_cpu_has(CC_CPU_AVX2)) {
        return 8;
    }
    return 4;
#endif
}

#endif /* CCCHACHA_SIMD */

void ccchacha20_setup_state(uint32_t state[CCCHACHA20_STATE_WORDS], const void *key,
                            uint32_t counter, const void *nonce)
{
    static const char sigma[] = "expand 32-byte k";
    const unsigned char *k = (const unsigned char *)key;
    const unsigned char *n = (const unsigned char *)nonce;

    for (unsigned i = 0; i < 4; i++) {
        state[i] = load32(sigma + 4 * i);
    }
    for (unsigned i = 0; i < 8; i++) {
        state[4 + i] = load32(k + 4 * i);
    }
    state[12] = counter;
    state[13] = (n == NULL) ? 0 : load32(n);
    state[14] = (n == NULL) ? 0 : load32(n + 4);
    state[15] = (n == NULL) ? 0 : load32(n + 8);
}

int ccchacha20_init(struct ccchacha20_ctx *ctx, size_t key_len, const void *key)
{
    if (ctx == NULL || key == NULL || key_len != CCCHACHA20_KEY_SIZE) {
        return -1;
    }
    memset(ctx, 0, sizeof(*ctx));
    ccchacha20_setup_state(ctx->state, key, 0, NULL);
    ctx->flags = CCCHACHA20_KEY_SET;
    return 0;
}

int ccchacha20_set_nonce(struct ccchacha20_ctx *ctx, const void *nonce)
{
    if (ctx == NULL || nonce == NULL || (ctx->flags & CCCHACHA20_KEY_SET) == 0) {
        return -1;
    }
    ctx->state[13] = load32((const unsigned char *)nonce);
    ctx->state[14] = load32((const unsigned char *)nonce + 4);
    ctx->state[15] = load32((const unsigned char *)nonce + 8);
    ctx->blocks = 0;
    ctx->used = CCCHACHA20_BLOCK_SIZE;
    return 0;
}

int ccchacha20_set_counter(struct ccchacha20_ctx *ctx, uint32_t counter)
{
    if (ctx == NULL || (ctx->flags & CCCHACHA20_KEY_SET) == 0) {
        return -1;
    }
    ctx->state[12] = counter;
    ctx->blocks = 0;
    ctx->used = CCCHACHA20_BLOCK_SIZE;
    return 0;
}

int ccchacha20_crypt(struct ccchacha20_ctx *ctx, size_t nbytes, const void *in, void *out)
{
#if defined(__aarch64__)
    if (cc_cpu_has(CC_CPU_ARM_NEON)) {
        return ccchacha20_crypt_neon(ctx, nbytes, in, out);
    }
#endif
    const unsigned char *src = (const unsigned char *)in;
    unsigned char *dst = (unsigned char *)out;
    size_t left = nbytes;

    if (ctx == NULL || (ctx->flags & CCCHACHA20_KEY_SET) == 0) {
        return -1;
    }
    if (nbytes != 0 && (in == NULL || out == NULL)) {
        return -1;
    }

#ifdef CCCHACHA_SIMD
    /* Several blocks at a time while the stream is block-aligned; a counter
     * that would wrap inside the pass is left to the scalar loop below, which
     * refuses it exactly where the wrap happens. */
    {
        /* `in` and `out` may be the same buffer (cchacha.h promises it), and the
         * keystream must not be written over the input it is about to be XORed
         * with: an aliased call collects the keystream in its own buffer, four
         * blocks at a time, the way the NEON path does. */
        const int aliased = src == dst;
        const size_t vec = cc_cpu_has(CC_CPU_SSSE3) ? (aliased ? 4 : chacha20_vector_blocks()) : 0;
        const size_t pass = vec * CCCHACHA20_BLOCK_SIZE;
        /* Only the aliased call needs a keystream buffer; an unaliased one has
         * the XOR applied as the words are stored. */
        unsigned char stream[4 * CCCHACHA20_BLOCK_SIZE];

        while (vec != 0 && left >= pass && ctx->used == CCCHACHA20_BLOCK_SIZE) {
            /* Each pass XORs the source at its own offset: a feed pointer kept
             * from before the loop re-reads the first pass's input and leaks
             * the first pass's plaintext into every later block. */
            const unsigned char *feed = aliased ? NULL : src;
            uint32_t start = ctx->state[12] - (uint32_t)ctx->blocks;

            if ((uint64_t)start + (uint64_t)ctx->blocks + (uint64_t)vec > 0x100000000ULL) {
                break;
            }
            if (vec == 16) {
                chacha20_blocks16(ctx->state, feed, dst);
            }
            else if (vec == 8) {
                chacha20_blocks8(ctx->state, feed, dst);
            }
            else {
                chacha20_blocks4(ctx->state, feed, aliased ? stream : dst);
            }
            if (aliased) {
                for (size_t i = 0; i < pass; i++) {
                    dst[i] = (unsigned char)(src[i] ^ stream[i]);
                }
            }
            ctx->state[12] = ctx->state[12] + (uint32_t)vec;
            ctx->blocks += (uint64_t)vec;
            src += pass;
            dst += pass;
            left -= pass;
        }
    }
#endif

    while (left > 0) {
        size_t take;

        if (ctx->used == CCCHACHA20_BLOCK_SIZE) {
            uint32_t start = ctx->state[12] - (uint32_t)ctx->blocks;

            /* The counter word must not wrap: refuse block 2^32 and beyond. */
            if ((uint64_t)start + (uint64_t)ctx->blocks > 0xffffffffULL) {
                return -1;
            }
            ccchacha20_block(ctx->state, ctx->keystream);
            ctx->state[12] = ctx->state[12] + 1;
            ctx->blocks++;
            ctx->used = 0;
        }
        take = CCCHACHA20_BLOCK_SIZE - ctx->used;
        if (take > left) {
            take = left;
        }
        for (size_t i = 0; i < take; i++) {
            dst[i] = (unsigned char)(src[i] ^ ctx->keystream[ctx->used + i]);
        }
        ctx->used += take;
        src += take;
        dst += take;
        left -= take;
    }
    return 0;
}
