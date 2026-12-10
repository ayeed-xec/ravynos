/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The ravynOS Authors */

/*
 * GHASH on the ARMv8 Crypto Extensions' 64-bit polynomial multiply (`pmull`).
 *
 * The specification's bit order is MSB-first within each byte; the polynomial
 * multiply works on the integer bit order, so every 128-bit block is reversed
 * bit for bit on the way in and on the way out, exactly as the x86 path in
 * ghash.c does. The reduction polynomial is x^128 + x^7 + x^2 + x + 1, whose
 * low half is 0x87, folded twice because the product is 256 bits wide.
 *
 * The multiply is a register operation with no data-dependent branch or table
 * index; `ccghash_blocks_spec` in ghash.c stays the definition of the
 * algorithm and this function is checked against it by the arm64 suite.
 */

#include <stddef.h>
#include <stdint.h>

#if defined(__aarch64__)

#include <arm_neon.h>

#include "../../modes/ghash.h"

#define CC_GHASH_PMULL_TARGET __attribute__((target("+crypto")))

CC_GHASH_PMULL_TARGET static uint64_t load_be64(const unsigned char *p)
{
    return (uint64_t)p[0] << 56 | (uint64_t)p[1] << 48 | (uint64_t)p[2] << 40 |
           (uint64_t)p[3] << 32 | (uint64_t)p[4] << 24 | (uint64_t)p[5] << 16 |
           (uint64_t)p[6] << 8 | (uint64_t)p[7];
}

CC_GHASH_PMULL_TARGET static void store_be64(unsigned char *p, uint64_t v)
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

/* Reverse the bits in every byte: the register counterpart of the x86
 * path's `bitrev_bytes`, and the map between the spec's MSB-first bit order
 * and the integer order `pmull` reduces in. It is a `tbl` in a register, so
 * the reversal is constant-time. */
CC_GHASH_PMULL_TARGET static uint8x16_t bitrev_bytes(uint8x16_t v)
{
    const uint8x16_t nibble = {0, 8, 4, 12, 2, 10, 6, 14, 1, 9, 5, 13, 3, 11, 7, 15};
    uint8x16_t lo = vqtbl1q_u8(nibble, vandq_u8(v, vdupq_n_u8(0x0f)));
    uint8x16_t hi = vqtbl1q_u8(nibble, vshrq_n_u8(v, 4));

    return vorrq_u8(vshlq_n_u8(lo, 4), hi);
}

CC_GHASH_PMULL_TARGET static uint64x2_t load_rev(const unsigned char *p)
{
    return vreinterpretq_u64_u8(bitrev_bytes(vld1q_u8(p)));
}

/* Carry-less 64 x 64 -> 128; the low lane is the low half of the product. */
CC_GHASH_PMULL_TARGET static uint64x2_t clmul_u64(uint64_t a, uint64_t b)
{
    return vreinterpretq_u64_p128(vmull_p64((poly64_t)a, (poly64_t)b));
}

CC_GHASH_PMULL_TARGET static uint64x2_t shift_left_8(uint64x2_t v)
{
    return vextq_u64(vdupq_n_u64(0), v, 1);
}

CC_GHASH_PMULL_TARGET static uint64x2_t shift_right_8(uint64x2_t v)
{
    return vextq_u64(v, vdupq_n_u64(0), 1);
}

CC_GHASH_PMULL_TARGET static uint64x2_t gfmul(uint64x2_t a, uint64x2_t b)
{
    uint64_t a0 = vgetq_lane_u64(a, 0);
    uint64_t a1 = vgetq_lane_u64(a, 1);
    uint64_t b0 = vgetq_lane_u64(b, 0);
    uint64_t b1 = vgetq_lane_u64(b, 1);
    uint64x2_t t0 = clmul_u64(a0, b0);
    uint64x2_t t1 = clmul_u64(a1, b1);
    uint64x2_t t2 = clmul_u64(a0 ^ a1, b0 ^ b1);
    uint64x2_t mid = veorq_u64(t2, veorq_u64(t0, t1));
    uint64x2_t lo = veorq_u64(t0, shift_left_8(mid));
    uint64x2_t hi = veorq_u64(t1, shift_right_8(mid));
    uint64x2_t u0 = clmul_u64(vgetq_lane_u64(hi, 0), 0x87);
    uint64x2_t u1 = clmul_u64(vgetq_lane_u64(hi, 1), 0x87);
    uint64x2_t c = veorq_u64(u0, shift_left_8(u1));
    uint64x2_t red = clmul_u64(vgetq_lane_u64(u1, 1), 0x87);

    return veorq_u64(lo, veorq_u64(c, red));
}

CC_GHASH_PMULL_TARGET void ccghash_pmull_blocks(const uint64_t h[2], uint64_t y[2], size_t nblocks,
                                                const unsigned char *data)
{
    unsigned char be[CCGHASH_BLOCK_SIZE];

    store_be64(be, h[0]);
    store_be64(be + 8, h[1]);
    uint64x2_t hv = load_rev(be);
    store_be64(be, y[0]);
    store_be64(be + 8, y[1]);
    uint64x2_t yv = load_rev(be);

    for (size_t i = 0; i < nblocks; i++) {
        yv = gfmul(veorq_u64(yv, load_rev(data + 16 * i)), hv);
    }

    vst1q_u8(be, bitrev_bytes(vreinterpretq_u8_u64(yv)));
    y[0] = load_be64(be);
    y[1] = load_be64(be + 8);
}

#endif /* __aarch64__ */
