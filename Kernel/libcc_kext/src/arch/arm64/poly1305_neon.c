/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The ravynOS Authors */

/*
 * Poly1305 on the baseline ARMv8 Advanced SIMD unit, in the 5x26-bit limb form
 * of RFC 8439 section 2.5. The multiplication h * r is the same sum of five
 * terms per output limb as poly1305.c; here each term is a 32x32-to-64-bit
 * widening multiply (`vmlal_u32`) over a pair of limbs, with the r limbs
 * cyclically rotated in pairs so the two lanes of one multiply feed two
 * adjacent output limbs. The carry chain and the final serialisation stay
 * scalar: they are five fixed steps, not worth a vector, and keeping them the
 * same shape makes the limb values bit-for-bit those of the portable code.
 *
 * `ccpoly1305_update_neon` buffers and flushes blocks exactly as
 * `ccpoly1305_update` does, so a context fed through it can be finished by the
 * portable `ccpoly1305_finalize` and the caller cannot tell the paths apart
 * except in speed.
 *
 * Nothing here branches on or indexes memory by message or key data: the loop
 * bounds are lengths and the rotations are fixed constants, so the timing does
 * not depend on secrets.
 *
 * Compiles to nothing where the target has no Advanced SIMD; the seam decides
 * when the NEON update may replace the portable one.
 */

#include <corecrypto/ccmem.h>
#include <corecrypto/ccpoly1305.h>

#if defined(__aarch64__)

#include <arm_neon.h>

static uint32_t load32(const unsigned char *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

/* h = (h + block) * r mod 2^130-5, with the block's 0x01 bit set. */
static void block_neon(struct ccpoly1305_ctx *ctx, const unsigned char *m, uint32_t hibit)
{
    uint32_t s[5];
    uint32_t f[6];
    uint32_t t0, t1, t2, t3;
    uint64x2_t d01 = vdupq_n_u64(0);
    uint64x2_t d23 = vdupq_n_u64(0);
    uint64_t d4 = 0;
    uint64_t d0, d1, d2, d3;
    uint64_t c;

    /* The wrapped product terms carry the times-five reduction. */
    s[0] = ctx->r[0];
    s[1] = ctx->r[1] * 5u;
    s[2] = ctx->r[2] * 5u;
    s[3] = ctx->r[3] * 5u;
    s[4] = ctx->r[4] * 5u;

    t0 = load32(m);
    t1 = load32(m + 4);
    t2 = load32(m + 8);
    t3 = load32(m + 12);

    ctx->h[0] += t0 & 0x3ffffffu;
    ctx->h[1] += ((t0 >> 26) | (t1 << 6)) & 0x3ffffffu;
    ctx->h[2] += ((t1 >> 20) | (t2 << 12)) & 0x3ffffffu;
    ctx->h[3] += ((t2 >> 14) | (t3 << 18)) & 0x3ffffffu;
    ctx->h[4] += (t3 >> 8) | hibit;

    /*
     * d_j = sum over i of h[i] * f_i[j], where f_i[j] is r[j - i] for j >= i
     * and the times-five s[5 + j - i] for j < i. For one i those five factors
     * are contiguous: the wrapped ones first, then the direct ones. Lanes (0,1)
     * and (2,3) feed d01 and d23, lane 4 is one scalar term.
     */
    for (unsigned i = 0; i < 5; i++) {
        uint32x2_t hv = vdup_n_u32(ctx->h[i]);
        unsigned k = 0;

        for (unsigned j = 0; j < i; j++) {
            f[k++] = s[5 - i + j];
        }
        for (unsigned j = i; j < 5; j++) {
            f[k++] = ctx->r[j - i];
        }
        d01 = vmlal_u32(d01, hv, vld1_u32(&f[0]));
        d23 = vmlal_u32(d23, hv, vld1_u32(&f[2]));
        d4 += (uint64_t)ctx->h[i] * f[4];
    }

    d0 = vgetq_lane_u64(d01, 0);
    d1 = vgetq_lane_u64(d01, 1);
    d2 = vgetq_lane_u64(d23, 0);
    d3 = vgetq_lane_u64(d23, 1);

    c = d0 >> 26;
    ctx->h[0] = (uint32_t)d0 & 0x3ffffffu;
    d1 += c;
    c = d1 >> 26;
    ctx->h[1] = (uint32_t)d1 & 0x3ffffffu;
    d2 += c;
    c = d2 >> 26;
    ctx->h[2] = (uint32_t)d2 & 0x3ffffffu;
    d3 += c;
    c = d3 >> 26;
    ctx->h[3] = (uint32_t)d3 & 0x3ffffffu;
    d4 += c;
    c = d4 >> 26;
    ctx->h[4] = (uint32_t)d4 & 0x3ffffffu;
    /* The carry out of d4 can reach 2^30, so `c * 5` must not be done in 32
     * bits: on a long message that truncation is a silent wrong tag. */
    {
        const uint64_t t = (uint64_t)ctx->h[0] + (uint64_t)c * 5u;

        ctx->h[0] = (uint32_t)t & 0x3ffffffu;
        ctx->h[1] += (uint32_t)(t >> 26);
    }

    cc_clear(sizeof(s), s);
    cc_clear(sizeof(f), f);
}

void ccpoly1305_update_neon(struct ccpoly1305_ctx *ctx, size_t nbytes, const void *data)
{
    const unsigned char *p = (const unsigned char *)data;

    while (nbytes > 0) {
        size_t take = CCPOLY1305_BLOCK_SIZE - ctx->used;

        if (take > nbytes) {
            take = nbytes;
        }
        memcpy(ctx->buf + ctx->used, p, take);
        ctx->used += take;
        p += take;
        nbytes -= take;
        if (ctx->used == CCPOLY1305_BLOCK_SIZE) {
            block_neon(ctx, ctx->buf, 1u << 24);
            ctx->used = 0;
        }
    }
}

#else /* !__aarch64__ */

typedef int cc_poly1305_neon_unused;

#endif /* __aarch64__ */
