/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The ravynOS Authors */

/*
 * The wide AES backend: VAES on the 512-bit registers keeps sixteen blocks in
 * flight, four blocks per instruction, and VPCLMULQDQ folds four GHASH blocks
 * per instruction in the fused GCM kernel. It is selected when the CPU has
 * AVX-512 with VAES and VPCLMULQDQ; `ccaes_ni_impl` and the portable backend
 * stay the answers on every other x86, and the arithmetic here is the same as
 * theirs block for block, which is what the differential suites pin.
 *
 * The fused GCM kernel is worth the extra code because GCM's two halves do not
 * share a dependency chain: the CTR keystream of one group of four blocks is
 * computed while the GHASH fold of the group before it is still reducing, so a
 * batch never leaves the registers as three separate passes over the buffer.
 */

#include <corecrypto/ccaes.h>

#if defined(__x86_64__) || defined(__i386__)

#include <corecrypto/ccmem.h>
#include <immintrin.h>

#include "../../modes/aes_priv.h"

#define CC_WIDE __attribute__((target("avx2,aes,pclmul,avx512f,avx512bw,avx512vl,vaes,vpclmulqdq")))

/* Blocks in a 512-bit register, each in its own 128-bit lane. */
#define CC_WIDE_LANES 4

#define CC_WIDE_ROUND_KEYS 15

/* The byte-reversal GHASH works in, as in `ghash.c`. */
CC_WIDE static __m512i rev512(__m512i v)
{
    const __m512i tbl = _mm512_broadcast_i32x4(_mm_setr_epi8(
        0x0, 0x8, 0x4, 0xc, 0x2, 0xa, 0x6, 0xe, 0x1, 0x9, 0x5, 0xd, 0x3, 0xb, 0x7, 0xf));
    const __m512i low = _mm512_set1_epi8(0x0f);
    const __m512i high = _mm512_set1_epi8((char)0xf0);
    __m512i lo = _mm512_shuffle_epi8(tbl, _mm512_and_si512(v, low));
    __m512i hi = _mm512_shuffle_epi8(tbl, _mm512_and_si512(_mm512_srli_epi16(v, 4), low));

    return _mm512_or_si512(_mm512_and_si512(_mm512_slli_epi16(lo, 4), high), hi);
}

CC_WIDE static __m128i rev128(__m128i v)
{
    const __m128i tbl = _mm_setr_epi8(0x0, 0x8, 0x4, 0xc, 0x2, 0xa, 0x6, 0xe, 0x1, 0x9, 0x5, 0xd,
                                      0x3, 0xb, 0x7, 0xf);
    const __m128i low = _mm_set1_epi8(0x0f);
    const __m128i high = _mm_set1_epi8((char)0xf0);
    __m128i lo = _mm_shuffle_epi8(tbl, _mm_and_si128(v, low));
    __m128i hi = _mm_shuffle_epi8(tbl, _mm_and_si128(_mm_srli_epi16(v, 4), low));

    return _mm_or_si128(_mm_and_si128(_mm_slli_epi16(lo, 4), high), hi);
}

/* The mode keeps H and the accumulator as two big-endian 64-bit words; the
 * poly domain is those sixteen bytes with each byte's bits reversed, exactly
 * as `to_poly`/`from_poly` in `ghash.c` build it. */
CC_WIDE static __m128i words_to_poly(const uint64_t w[2])
{
    unsigned char be[16];

    for (unsigned i = 0; i < 8; i++) {
        be[i] = (unsigned char)(w[0] >> (56 - 8 * i));
        be[8 + i] = (unsigned char)(w[1] >> (56 - 8 * i));
    }
    return rev128(_mm_loadu_si128((const __m128i *)(const void *)be));
}

CC_WIDE static void poly_to_words(__m128i v, uint64_t w[2])
{
    unsigned char be[16];

    _mm_storeu_si128((__m128i *)(void *)be, rev128(v));
    w[0] = 0;
    w[1] = 0;
    for (unsigned i = 0; i < 8; i++) {
        w[0] = (w[0] << 8) | be[i];
        w[1] = (w[1] << 8) | be[8 + i];
    }
}

/* GF(2^128) multiplication, lane-wise, in the reflected domain: the vector
 * image of `gfmul_pclmul` in `ghash.c`, reduction constant included. */
CC_WIDE static __m512i mul512(__m512i a, __m512i b)
{
    const __m512i r = _mm512_set1_epi64(0x87);
    __m512i t0 = _mm512_clmulepi64_epi128(a, b, 0x00);
    __m512i t1 = _mm512_clmulepi64_epi128(a, b, 0x11);
    __m512i ax = _mm512_xor_si512(a, _mm512_bsrli_epi128(a, 8));
    __m512i bx = _mm512_xor_si512(b, _mm512_bsrli_epi128(b, 8));
    __m512i t2 = _mm512_clmulepi64_epi128(ax, bx, 0x00);
    __m512i mid = _mm512_xor_si512(_mm512_xor_si512(t2, t0), t1);
    __m512i lo = _mm512_xor_si512(t0, _mm512_bslli_epi128(mid, 8));
    __m512i hi = _mm512_xor_si512(t1, _mm512_bsrli_epi128(mid, 8));
    __m512i u0 = _mm512_clmulepi64_epi128(hi, r, 0x00);
    __m512i u1 = _mm512_clmulepi64_epi128(_mm512_bsrli_epi128(hi, 8), r, 0x00);
    __m512i c = _mm512_xor_si512(u0, _mm512_bslli_epi128(u1, 8));
    __m512i red = _mm512_clmulepi64_epi128(_mm512_bsrli_epi128(u1, 8), r, 0x00);

    return _mm512_xor_si512(_mm512_xor_si512(lo, c), red);
}

CC_WIDE static __m128i mul128(__m128i a, __m128i b)
{
    const __m128i r = _mm_set1_epi64x(0x87);
    __m128i t0 = _mm_clmulepi64_si128(a, b, 0x00);
    __m128i t1 = _mm_clmulepi64_si128(a, b, 0x11);
    __m128i ax = _mm_xor_si128(a, _mm_srli_si128(a, 8));
    __m128i bx = _mm_xor_si128(b, _mm_srli_si128(b, 8));
    __m128i t2 = _mm_clmulepi64_si128(ax, bx, 0x00);
    __m128i mid = _mm_xor_si128(_mm_xor_si128(t2, t0), t1);
    __m128i lo = _mm_xor_si128(t0, _mm_slli_si128(mid, 8));
    __m128i hi = _mm_xor_si128(t1, _mm_srli_si128(mid, 8));
    __m128i u0 = _mm_clmulepi64_si128(hi, r, 0x00);
    __m128i u1 = _mm_clmulepi64_si128(_mm_srli_si128(hi, 8), r, 0x00);
    __m128i c = _mm_xor_si128(u0, _mm_slli_si128(u1, 8));
    __m128i red = _mm_clmulepi64_si128(_mm_srli_si128(u1, 8), r, 0x00);

    return _mm_xor_si128(_mm_xor_si128(lo, c), red);
}

/* The four lanes of `v` xor-ed together: a sum of unreduced lane products
 * reduces once, because the reduction is linear over GF(2). */
CC_WIDE static __m128i fold512(__m512i v)
{
    __m256i t = _mm256_xor_si256(_mm512_castsi512_si256(v), _mm512_extracti64x4_epi64(v, 1));

    return _mm_xor_si128(_mm256_castsi256_si128(t), _mm256_extracti128_si256(t, 1));
}

CC_WIDE static __m128i reduce128(__m128i lo, __m128i hi)
{
    const __m128i r = _mm_set1_epi64x(0x87);
    __m128i u0 = _mm_clmulepi64_si128(hi, r, 0x00);
    __m128i u1 = _mm_clmulepi64_si128(_mm_srli_si128(hi, 8), r, 0x00);
    __m128i c = _mm_xor_si128(u0, _mm_slli_si128(u1, 8));
    __m128i red = _mm_clmulepi64_si128(_mm_srli_si128(u1, 8), r, 0x00);

    return _mm_xor_si128(_mm_xor_si128(lo, c), red);
}

CC_WIDE static __m512i pack_powers(__m128i a, __m128i b, __m128i c, __m128i d)
{
    __m512i v = _mm512_zextsi128_si512(a);

    v = _mm512_inserti32x4(v, b, 1);
    v = _mm512_inserti32x4(v, c, 2);
    return _mm512_inserti32x4(v, d, 3);
}

/* The portable schedule keeps each round-key word big-endian (b0 in the top
 * byte); the instructions want the sixteen bytes in place order, so each word
 * is swapped on the way in, exactly as `aes_ni.c` does it. */
CC_WIDE static __m128i load_key(const struct ccaes_key *key, unsigned round)
{
    const __m128i flip = _mm_set_epi8(12, 13, 14, 15, 8, 9, 10, 11, 4, 5, 6, 7, 0, 1, 2, 3);

    return _mm_shuffle_epi8(_mm_loadu_si128((const __m128i *)(const void *)(key->rk + 4 * round)),
                            flip);
}

CC_WIDE static void load_keys128(const struct ccaes_key *key, __m128i rk[CC_WIDE_ROUND_KEYS])
{
    for (unsigned r = 0; r <= key->rounds; r++) {
        rk[r] = load_key(key, r);
    }
}

/* The same order as the schedule, with the InvMixColumns the decrypt round
 * expects folded into the middle rounds. */
CC_WIDE static void load_decrypt_keys128(const struct ccaes_key *key,
                                         __m128i dk[CC_WIDE_ROUND_KEYS])
{
    load_keys128(key, dk);
    for (unsigned r = 1; r < key->rounds; r++) {
        dk[r] = _mm_aesimc_si128(dk[r]);
    }
}

CC_WIDE static void load_keys(const struct ccaes_key *key, __m512i rk[CC_WIDE_ROUND_KEYS])
{
    for (unsigned r = 0; r <= key->rounds; r++) {
        rk[r] = _mm512_broadcast_i32x4(load_key(key, r));
    }
}

CC_WIDE static void load_decrypt_keys(const struct ccaes_key *key, __m512i dk[CC_WIDE_ROUND_KEYS])
{
    __m128i k[CC_WIDE_ROUND_KEYS];

    load_decrypt_keys128(key, k);
    for (unsigned r = 0; r <= key->rounds; r++) {
        dk[r] = _mm512_broadcast_i32x4(k[r]);
    }
}

CC_WIDE static __m512i encrypt_vec(__m512i x, const __m512i *rk, unsigned rounds)
{
    x = _mm512_xor_si512(x, rk[0]);
    for (unsigned r = 1; r < rounds; r++) {
        x = _mm512_aesenc_epi128(x, rk[r]);
    }
    return _mm512_aesenclast_epi128(x, rk[rounds]);
}

CC_WIDE static __m512i decrypt_vec(__m512i x, const __m512i *dk, unsigned rounds)
{
    x = _mm512_xor_si512(x, dk[rounds]);
    for (unsigned r = rounds; r-- > 1;) {
        x = _mm512_aesdec_epi128(x, dk[r]);
    }
    return _mm512_aesdeclast_epi128(x, dk[0]);
}

CC_WIDE static __m128i encrypt_one(__m128i x, const __m128i *rk, unsigned rounds)
{
    x = _mm_xor_si128(x, rk[0]);
    for (unsigned r = 1; r < rounds; r++) {
        x = _mm_aesenc_si128(x, rk[r]);
    }
    return _mm_aesenclast_si128(x, rk[rounds]);
}

CC_WIDE static __m128i decrypt_one(__m128i x, const __m128i *dk, unsigned rounds)
{
    x = _mm_xor_si128(x, dk[rounds]);
    for (unsigned r = rounds; r-- > 1;) {
        x = _mm_aesdec_si128(x, dk[r]);
    }
    return _mm_aesdeclast_si128(x, dk[0]);
}

CC_WIDE static void wide_encrypt_blocks(const struct ccaes_key *key, size_t nblocks, const void *in,
                                        void *out)
{
    const unsigned char *src = in;
    unsigned char *dst = out;
    const unsigned rounds = key->rounds;
    __m512i rk[CC_WIDE_ROUND_KEYS];
    __m128i s[CC_WIDE_ROUND_KEYS];
    size_t i = 0;

    if (nblocks == 1) {
        __m128i x = _mm_xor_si128(_mm_loadu_si128((const void *)src), load_key(key, 0));

        for (unsigned round = 1; round < rounds; round++) {
            x = _mm_aesenc_si128(x, load_key(key, round));
        }
        _mm_storeu_si128((void *)dst, _mm_aesenclast_si128(x, load_key(key, rounds)));
        return;
    }
    load_keys(key, rk);
    for (; i + 4 * CC_WIDE_LANES <= nblocks; i += 4 * CC_WIDE_LANES) {
        __m512i x0 = encrypt_vec(_mm512_loadu_si512((const void *)(src + 16 * i)), rk, rounds);
        __m512i x1 = encrypt_vec(_mm512_loadu_si512((const void *)(src + 16 * i + 64)), rk, rounds);
        __m512i x2 =
            encrypt_vec(_mm512_loadu_si512((const void *)(src + 16 * i + 128)), rk, rounds);
        __m512i x3 =
            encrypt_vec(_mm512_loadu_si512((const void *)(src + 16 * i + 192)), rk, rounds);

        _mm512_storeu_si512((void *)(dst + 16 * i), x0);
        _mm512_storeu_si512((void *)(dst + 16 * i + 64), x1);
        _mm512_storeu_si512((void *)(dst + 16 * i + 128), x2);
        _mm512_storeu_si512((void *)(dst + 16 * i + 192), x3);
    }
    for (; i + CC_WIDE_LANES <= nblocks; i += CC_WIDE_LANES) {
        __m512i x = encrypt_vec(_mm512_loadu_si512((const void *)(src + 16 * i)), rk, rounds);

        _mm512_storeu_si512((void *)(dst + 16 * i), x);
    }
    if (i < nblocks) {
        load_keys128(key, s);
        for (; i < nblocks; i++) {
            __m128i x;

            memcpy(&x, src + 16 * i, sizeof x);
            x = encrypt_one(x, s, rounds);
            memcpy(dst + 16 * i, &x, sizeof x);
        }
    }
}

CC_WIDE static void wide_decrypt_blocks(const struct ccaes_key *key, size_t nblocks, const void *in,
                                        void *out)
{
    const unsigned char *src = in;
    unsigned char *dst = out;
    const unsigned rounds = key->rounds;
    __m512i dk[CC_WIDE_ROUND_KEYS];
    __m128i s[CC_WIDE_ROUND_KEYS];
    size_t i = 0;

    if (nblocks == 1) {
        __m128i x = _mm_xor_si128(_mm_loadu_si128((const void *)src), load_key(key, rounds));

        for (unsigned round = rounds; round-- > 1;) {
            x = _mm_aesdec_si128(x, _mm_aesimc_si128(load_key(key, round)));
        }
        _mm_storeu_si128((void *)dst, _mm_aesdeclast_si128(x, load_key(key, 0)));
        return;
    }
    load_decrypt_keys(key, dk);
    for (; i + 4 * CC_WIDE_LANES <= nblocks; i += 4 * CC_WIDE_LANES) {
        __m512i x0 = decrypt_vec(_mm512_loadu_si512((const void *)(src + 16 * i)), dk, rounds);
        __m512i x1 = decrypt_vec(_mm512_loadu_si512((const void *)(src + 16 * i + 64)), dk, rounds);
        __m512i x2 =
            decrypt_vec(_mm512_loadu_si512((const void *)(src + 16 * i + 128)), dk, rounds);
        __m512i x3 =
            decrypt_vec(_mm512_loadu_si512((const void *)(src + 16 * i + 192)), dk, rounds);

        _mm512_storeu_si512((void *)(dst + 16 * i), x0);
        _mm512_storeu_si512((void *)(dst + 16 * i + 64), x1);
        _mm512_storeu_si512((void *)(dst + 16 * i + 128), x2);
        _mm512_storeu_si512((void *)(dst + 16 * i + 192), x3);
    }
    if (i < nblocks) {
        load_decrypt_keys128(key, s);
        for (; i < nblocks; i++) {
            __m128i x;

            memcpy(&x, src + 16 * i, sizeof x);
            x = decrypt_one(x, s, rounds);
            memcpy(dst + 16 * i, &x, sizeof x);
        }
    }
}

/* Words 0..2 of a counter carry the upper 96 bits and must not move; only the
 * low 32-bit field (word 3 of each lane) is incremented. */
CC_WIDE static __m512i counters(__m512i base, uint32_t k)
{
    const __m512i step = _mm512_setr_epi32(0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 2, 0, 0, 0, 3);
    const __m512i upper =
        _mm512_setr_epi32(-1, -1, -1, 0, -1, -1, -1, 0, -1, -1, -1, 0, -1, -1, -1, 0);
    const __m512i low = _mm512_setr_epi32(0, 0, 0, -1, 0, 0, 0, -1, 0, 0, 0, -1, 0, 0, 0, -1);
    const __m512i swap =
        _mm512_broadcast_i32x4(_mm_setr_epi8(3, 2, 1, 0, 7, 6, 5, 4, 11, 10, 9, 8, 15, 14, 13, 12));
    __m512i add = _mm512_add_epi32(step, _mm512_maskz_set1_epi32((__mmask16)0x8888u, (int)k));

    return _mm512_shuffle_epi8(_mm512_or_si512(_mm512_and_si512(base, upper),
                                               _mm512_add_epi32(_mm512_and_si512(base, low), add)),
                               swap);
}

/* The counter in the numeric domain, broadcast: word 3 holds the low 32-bit
 * field as an integer, the other three words carry their bytes as they are. */
CC_WIDE static __m512i counter_base(const unsigned char *counter)
{
    const __m128i swap = _mm_setr_epi8(3, 2, 1, 0, 7, 6, 5, 4, 11, 10, 9, 8, 15, 14, 13, 12);
    __m128i v;

    memcpy(&v, counter, sizeof v);

    return _mm512_broadcast_i32x4(_mm_shuffle_epi8(v, swap));
}

static uint32_t counter_low(const unsigned char *counter)
{
    return ((uint32_t)counter[12] << 24) | ((uint32_t)counter[13] << 16) |
           ((uint32_t)counter[14] << 8) | (uint32_t)counter[15];
}

static void set_counter(unsigned char *counter, uint32_t c)
{
    counter[12] = (unsigned char)(c >> 24);
    counter[13] = (unsigned char)(c >> 16);
    counter[14] = (unsigned char)(c >> 8);
    counter[15] = (unsigned char)c;
}

CC_WIDE static void wide_ctr_blocks(const struct ccaes_key *key, unsigned char *counter,
                                    size_t nblocks, const void *in, void *out)
{
    const unsigned char *src = in;
    unsigned char *dst = out;
    const unsigned rounds = key->rounds;
    const uint32_t c = counter_low(counter);
    __m512i rk[CC_WIDE_ROUND_KEYS];
    __m512i base = counter_base(counter);
    size_t i = 0;

    load_keys(key, rk);
    for (; i + 4 * CC_WIDE_LANES <= nblocks; i += 4 * CC_WIDE_LANES) {
        __m512i ks0 = encrypt_vec(counters(base, (uint32_t)i), rk, rounds);
        __m512i ks1 = encrypt_vec(counters(base, (uint32_t)i + CC_WIDE_LANES), rk, rounds);
        __m512i ks2 = encrypt_vec(counters(base, (uint32_t)i + 2 * CC_WIDE_LANES), rk, rounds);
        __m512i ks3 = encrypt_vec(counters(base, (uint32_t)i + 3 * CC_WIDE_LANES), rk, rounds);

        _mm512_storeu_si512(
            (void *)(dst + 16 * i),
            _mm512_xor_si512(_mm512_loadu_si512((const void *)(src + 16 * i)), ks0));
        _mm512_storeu_si512(
            (void *)(dst + 16 * i + 64),
            _mm512_xor_si512(_mm512_loadu_si512((const void *)(src + 16 * i + 64)), ks1));
        _mm512_storeu_si512(
            (void *)(dst + 16 * i + 128),
            _mm512_xor_si512(_mm512_loadu_si512((const void *)(src + 16 * i + 128)), ks2));
        _mm512_storeu_si512(
            (void *)(dst + 16 * i + 192),
            _mm512_xor_si512(_mm512_loadu_si512((const void *)(src + 16 * i + 192)), ks3));
    }
    for (; i + CC_WIDE_LANES <= nblocks; i += CC_WIDE_LANES) {
        __m512i ks = encrypt_vec(counters(base, (uint32_t)i), rk, rounds);

        _mm512_storeu_si512((void *)(dst + 16 * i),
                            _mm512_xor_si512(_mm512_loadu_si512((const void *)(src + 16 * i)), ks));
    }
    if (i < nblocks) {
        __m128i s[CC_WIDE_ROUND_KEYS];

        load_keys128(key, s);
        for (; i < nblocks; i++) {
            unsigned char block[16];
            __m128i ks;

            memcpy(block, counter, sizeof block);
            set_counter(block, c + (uint32_t)i);
            memcpy(&ks, block, sizeof ks);
            ks = encrypt_one(ks, s, rounds);
            _mm_storeu_si128(
                (__m128i *)(void *)(dst + 16 * i),
                _mm_xor_si128(_mm_loadu_si128((const __m128i *)(const void *)(src + 16 * i)), ks));
        }
    }
    set_counter(counter, c + (uint32_t)nblocks);
}

/* The fused GCM batch. `h` and `y` are the big-endian GHASH values the mode
 * keeps; the fold runs in the reflected domain, four blocks at a time, with
 * H^4, H^3, H^2 and H in the four lanes. The accumulator is added into the
 * first lane, where H^4 belongs to it. */
CC_WIDE static int wide_gcm_blocks(const struct ccaes_key *key, const uint64_t h[2], uint64_t y[2],
                                   unsigned char *counter, size_t nblocks, const void *in,
                                   void *out, int decrypt, unsigned char *keystream)
{
    const unsigned char *src = in;
    unsigned char *dst = out;
    const unsigned rounds = key->rounds;
    const uint32_t c = counter_low(counter);
    __m512i rk[CC_WIDE_ROUND_KEYS];
    __m512i base = counter_base(counter);
    __m512i hp_lo, hp_hi;
    __m128i hx, yv, h2, h3, h4, h5, h6, h7, h8;
    __m128i last = _mm_setzero_si128();
    size_t i = 0;

    if (nblocks == 0 || (uint64_t)c + (uint64_t)nblocks > 0xffffffffULL) {
        return -1;
    }
    hx = words_to_poly(h);
    yv = words_to_poly(y);
    h2 = mul128(hx, hx);
    h3 = mul128(h2, hx);
    h4 = mul128(h3, hx);
    h5 = mul128(h4, hx);
    h6 = mul128(h5, hx);
    h7 = mul128(h6, hx);
    h8 = mul128(h7, hx);
    hp_lo = _mm512_zextsi128_si512(h4);
    hp_lo = _mm512_inserti32x4(hp_lo, h3, 1);
    hp_lo = _mm512_inserti32x4(hp_lo, h2, 2);
    hp_lo = _mm512_inserti32x4(hp_lo, hx, 3);
    hp_hi = _mm512_zextsi128_si512(h8);
    hp_hi = _mm512_inserti32x4(hp_hi, h7, 1);
    hp_hi = _mm512_inserti32x4(hp_hi, h6, 2);
    hp_hi = _mm512_inserti32x4(hp_hi, h5, 3);
    load_keys(key, rk);

    if (nblocks >= 8 * CC_WIDE_LANES) {
        const __m512i swap = _mm512_broadcast_i32x4(
            _mm_setr_epi8(3, 2, 1, 0, 7, 6, 5, 4, 11, 10, 9, 8, 15, 14, 13, 12));
        const __m512i four = _mm512_setr_epi32(0, 0, 0, 4, 0, 0, 0, 4, 0, 0, 0, 4, 0, 0, 0, 4);
        __m512i next = _mm512_add_epi32(
            base, _mm512_setr_epi32(0, 0, 0, 1, 0, 0, 0, 2, 0, 0, 0, 3, 0, 0, 0, 4));
        __m512i tail = _mm512_setzero_si512();
        __m128i hn[16];
        __m512i hp[4], hk[4];

        hn[0] = hx;
        hn[1] = h2;
        hn[2] = h3;
        hn[3] = h4;
        hn[4] = h5;
        hn[5] = h6;
        hn[6] = h7;
        hn[7] = h8;
        for (unsigned k = 8; k < 16; k++) {
            hn[k] = mul128(hn[k - 1], hx);
        }
        for (unsigned k = 0; k < 4; k++) {
            hp[k] = pack_powers(hn[15 - 4 * k], hn[14 - 4 * k], hn[13 - 4 * k], hn[12 - 4 * k]);
            hk[k] = _mm512_xor_si512(hp[k], _mm512_bsrli_epi128(hp[k], 8));
        }
        for (; i + 4 * CC_WIDE_LANES <= nblocks; i += 4 * CC_WIDE_LANES) {
            __m512i ks[4], b[4];
            __m512i lo, mid, hi;

            for (unsigned k = 0; k < 4; k++) {
                ks[k] = _mm512_xor_si512(_mm512_shuffle_epi8(next, swap), rk[0]);
                next = _mm512_add_epi32(next, four);
            }
            for (unsigned r = 1; r < rounds; r++) {
                for (unsigned k = 0; k < 4; k++) {
                    ks[k] = _mm512_aesenc_epi128(ks[k], rk[r]);
                }
            }
            for (unsigned k = 0; k < 4; k++) {
                const __m512i data = _mm512_loadu_si512((const void *)(src + 16 * i + 64 * k));
                __m512i ct;

                ks[k] = _mm512_aesenclast_epi128(ks[k], rk[rounds]);
                ct = _mm512_xor_si512(data, ks[k]);
                _mm512_storeu_si512((void *)(dst + 16 * i + 64 * k), ct);
                b[k] = rev512(decrypt ? data : ct);
            }
            b[0] = _mm512_xor_si512(b[0], _mm512_zextsi128_si512(yv));
            lo = _mm512_clmulepi64_epi128(b[0], hp[0], 0x00);
            hi = _mm512_clmulepi64_epi128(b[0], hp[0], 0x11);
            mid = _mm512_clmulepi64_epi128(_mm512_xor_si512(b[0], _mm512_bsrli_epi128(b[0], 8)),
                                           hk[0], 0x00);
            for (unsigned k = 1; k < 4; k++) {
                lo = _mm512_xor_si512(lo, _mm512_clmulepi64_epi128(b[k], hp[k], 0x00));
                hi = _mm512_xor_si512(hi, _mm512_clmulepi64_epi128(b[k], hp[k], 0x11));
                mid = _mm512_xor_si512(
                    mid, _mm512_clmulepi64_epi128(
                             _mm512_xor_si512(b[k], _mm512_bsrli_epi128(b[k], 8)), hk[k], 0x00));
            }
            mid = _mm512_xor_si512(mid, _mm512_xor_si512(lo, hi));
            lo = _mm512_xor_si512(lo, _mm512_bslli_epi128(mid, 8));
            hi = _mm512_xor_si512(hi, _mm512_bsrli_epi128(mid, 8));
            yv = reduce128(fold512(lo), fold512(hi));
            tail = ks[3];
        }
        last = _mm512_extracti32x4_epi32(tail, 3);
        cc_clear(sizeof(hn), hn);
        cc_clear(sizeof(hp), hp);
        cc_clear(sizeof(hk), hk);
    }

    /* Eight blocks per turn: two four-block groups whose lane products are
     * independent, so the only thing on the dependency chain is one reduction
     * of the two folded groups together. The accumulator rides in the first
     * lane of the earlier group, where H^8 belongs to it. */
    for (; i + 2 * CC_WIDE_LANES <= nblocks; i += 2 * CC_WIDE_LANES) {
        __m512i ks0 = encrypt_vec(counters(base, (uint32_t)(i + 1)), rk, rounds);
        __m512i ks1 = encrypt_vec(counters(base, (uint32_t)(i + 5)), rk, rounds);
        __m512i data0 = _mm512_loadu_si512((const void *)(src + 16 * i));
        __m512i data1 = _mm512_loadu_si512((const void *)(src + 16 * i + 64));
        __m512i ct0 = _mm512_xor_si512(data0, ks0);
        __m512i ct1 = _mm512_xor_si512(data1, ks1);
        __m512i b0 = rev512(decrypt ? data0 : ct0);
        __m512i b1 = rev512(decrypt ? data1 : ct1);
        __m512i prod;

        last = _mm512_extracti32x4_epi32(ks1, 3);
        _mm512_storeu_si512((void *)(dst + 16 * i), ct0);
        _mm512_storeu_si512((void *)(dst + 16 * i + 64), ct1);
        b0 = _mm512_inserti32x4(b0, _mm_xor_si128(_mm512_extracti32x4_epi32(b0, 0), yv), 0);
        prod = _mm512_xor_si512(mul512(b0, hp_hi), mul512(b1, hp_lo));
        yv = fold512(prod);
    }
    for (; i + CC_WIDE_LANES <= nblocks; i += CC_WIDE_LANES) {
        __m512i ks = encrypt_vec(counters(base, (uint32_t)(i + 1)), rk, rounds);
        __m512i data = _mm512_loadu_si512((const void *)(src + 16 * i));
        __m512i ct = _mm512_xor_si512(data, ks);
        __m512i blocks = decrypt ? data : ct;
        __m512i b0;

        last = _mm512_extracti32x4_epi32(ks, 3);
        _mm512_storeu_si512((void *)(dst + 16 * i), ct);
        b0 = rev512(blocks);
        b0 = _mm512_inserti32x4(b0, _mm_xor_si128(_mm512_extracti32x4_epi32(b0, 0), yv), 0);
        yv = fold512(mul512(b0, hp_lo));
    }
    if (i < nblocks) {
        __m128i s[CC_WIDE_ROUND_KEYS];

        load_keys128(key, s);
        for (; i < nblocks; i++) {
            unsigned char block[16];
            __m128i ks, data, ct;

            memcpy(block, counter, sizeof block);
            set_counter(block, c + 1 + (uint32_t)i);
            memcpy(&ks, block, sizeof ks);
            ks = encrypt_one(ks, s, rounds);
            data = _mm_loadu_si128((const __m128i *)(const void *)(src + 16 * i));
            ct = _mm_xor_si128(data, ks);
            last = ks;
            _mm_storeu_si128((__m128i *)(void *)(dst + 16 * i), ct);
            yv = mul128(_mm_xor_si128(yv, rev128(decrypt ? data : ct)), hx);
        }
    }
    memcpy(keystream, &last, sizeof last);
    poly_to_words(yv, y);
    set_counter(counter, c + (uint32_t)nblocks);
    cc_clear(sizeof(rk), rk);
    return 0;
}

CC_WIDE static void wide_cbc_encrypt(const struct ccaes_key *key, unsigned char *iv, size_t nblocks,
                                     const void *in, void *out)
{
    const unsigned char *src = in;
    unsigned char *dst = out;
    __m128i s[CC_WIDE_ROUND_KEYS];
    __m128i chain;

    load_keys128(key, s);
    memcpy(&chain, iv, sizeof chain);
    for (size_t i = 0; i < nblocks; i++) {
        __m128i x =
            _mm_xor_si128(_mm_loadu_si128((const __m128i *)(const void *)(src + 16 * i)), chain);

        chain = encrypt_one(x, s, key->rounds);
        _mm_storeu_si128((__m128i *)(void *)(dst + 16 * i), chain);
    }
    memcpy(iv, &chain, sizeof chain);
}

static const struct ccaes_impl wide = {
    .name = "aes-vaes",
    .encrypt_blocks = wide_encrypt_blocks,
    .decrypt_blocks = wide_decrypt_blocks,
    .cbc_encrypt = wide_cbc_encrypt,
    .ctr_blocks = wide_ctr_blocks,
    .gcm_blocks = wide_gcm_blocks,
};

const struct ccaes_impl *ccaes_vaes_impl(void)
{
    return &wide;
}

#endif
