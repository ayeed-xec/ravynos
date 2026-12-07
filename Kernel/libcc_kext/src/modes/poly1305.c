/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The ravynOS Authors */

/*
 * Poly1305, written from RFC 8439 section 2.5 with the 5x26-bit limb form the
 * reference description uses: r is clamped to 2^124-8, h accumulates
 * (h + block + 2^128) * r mod 2^130-5 per 16-byte block and is fully reduced
 * before the final pad is added.
 *
 * A partial last block is zero-filled after the 0x01 byte, which is the same
 * statement as "append a 1 bit and pad with zeros". `ccpoly1305_finalize`
 * leaves the context usable for nothing else, but it does not zero it: the
 * caller owns the key material.
 */

#include <corecrypto/ccmem.h>
#include <corecrypto/ccpoly1305.h>

static uint32_t load32(const unsigned char *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

void ccpoly1305_init(struct ccpoly1305_ctx *ctx, const void *key)
{
    const unsigned char *k = (const unsigned char *)key;
    uint32_t t0 = load32(k);
    uint32_t t1 = load32(k + 4);
    uint32_t t2 = load32(k + 8);
    uint32_t t3 = load32(k + 12);

    ctx->r[0] = t0 & 0x3ffffffu;
    ctx->r[1] = ((t0 >> 26) | (t1 << 6)) & 0x3ffff03u;
    ctx->r[2] = ((t1 >> 20) | (t2 << 12)) & 0x3ffc0ffu;
    ctx->r[3] = ((t2 >> 14) | (t3 << 18)) & 0x3f03fffu;
    ctx->r[4] = (t3 >> 8) & 0x00fffffu;

    memset(ctx->h, 0, sizeof(ctx->h));
    ctx->pad[0] = load32(k + 16);
    ctx->pad[1] = load32(k + 20);
    ctx->pad[2] = load32(k + 24);
    ctx->pad[3] = load32(k + 28);
    ctx->used = 0;
}

/* h = (h + block) * r mod 2^130-5, with the block's 0x01 bit set. */
static void block(struct ccpoly1305_ctx *ctx, const unsigned char *m, uint32_t hibit)
{
    uint64_t d0, d1, d2, d3, d4;
    uint64_t c;
    uint32_t t0, t1, t2, t3;
    uint64_t s1 = (uint64_t)ctx->r[1] * 5;
    uint64_t s2 = (uint64_t)ctx->r[2] * 5;
    uint64_t s3 = (uint64_t)ctx->r[3] * 5;
    uint64_t s4 = (uint64_t)ctx->r[4] * 5;

    t0 = load32(m);
    t1 = load32(m + 4);
    t2 = load32(m + 8);
    t3 = load32(m + 12);

    ctx->h[0] += t0 & 0x3ffffffu;
    ctx->h[1] += ((t0 >> 26) | (t1 << 6)) & 0x3ffffffu;
    ctx->h[2] += ((t1 >> 20) | (t2 << 12)) & 0x3ffffffu;
    ctx->h[3] += ((t2 >> 14) | (t3 << 18)) & 0x3ffffffu;
    ctx->h[4] += (t3 >> 8) | hibit;

    d0 = (uint64_t)ctx->h[0] * ctx->r[0] + (uint64_t)ctx->h[1] * s4 + (uint64_t)ctx->h[2] * s3 +
         (uint64_t)ctx->h[3] * s2 + (uint64_t)ctx->h[4] * s1;
    d1 = (uint64_t)ctx->h[0] * ctx->r[1] + (uint64_t)ctx->h[1] * ctx->r[0] +
         (uint64_t)ctx->h[2] * s4 + (uint64_t)ctx->h[3] * s3 + (uint64_t)ctx->h[4] * s2;
    d2 = (uint64_t)ctx->h[0] * ctx->r[2] + (uint64_t)ctx->h[1] * ctx->r[1] +
         (uint64_t)ctx->h[2] * ctx->r[0] + (uint64_t)ctx->h[3] * s4 + (uint64_t)ctx->h[4] * s3;
    d3 = (uint64_t)ctx->h[0] * ctx->r[3] + (uint64_t)ctx->h[1] * ctx->r[2] +
         (uint64_t)ctx->h[2] * ctx->r[1] + (uint64_t)ctx->h[3] * ctx->r[0] +
         (uint64_t)ctx->h[4] * s4;
    d4 = (uint64_t)ctx->h[0] * ctx->r[4] + (uint64_t)ctx->h[1] * ctx->r[3] +
         (uint64_t)ctx->h[2] * ctx->r[2] + (uint64_t)ctx->h[3] * ctx->r[1] +
         (uint64_t)ctx->h[4] * ctx->r[0];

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
    ctx->h[0] += (uint32_t)c * 5;
    c = ctx->h[0] >> 26;
    ctx->h[0] &= 0x3ffffffu;
    ctx->h[1] += (uint32_t)c;
}

void ccpoly1305_update(struct ccpoly1305_ctx *ctx, size_t nbytes, const void *data)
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
            block(ctx, ctx->buf, 1u << 24);
            ctx->used = 0;
        }
    }
}

void ccpoly1305_finalize(struct ccpoly1305_ctx *ctx, void *tag)
{
    unsigned char *out = (unsigned char *)tag;
    uint32_t h0, h1, h2, h3, h4;
    uint32_t c;
    uint64_t f0, f1, f2, f3;

    if (ctx->used != 0) {
        ctx->buf[ctx->used] = 0x01;
        memset(ctx->buf + ctx->used + 1, 0, CCPOLY1305_BLOCK_SIZE - ctx->used - 1);
        block(ctx, ctx->buf, 0);
        ctx->used = 0;
    }

    /* Full carry. */
    h0 = ctx->h[0];
    h1 = ctx->h[1];
    h2 = ctx->h[2];
    h3 = ctx->h[3];
    h4 = ctx->h[4];
    c = h1 >> 26;
    h1 &= 0x3ffffffu;
    h2 += c;
    c = h2 >> 26;
    h2 &= 0x3ffffffu;
    h3 += c;
    c = h3 >> 26;
    h3 &= 0x3ffffffu;
    h4 += c;
    c = h4 >> 26;
    h4 &= 0x3ffffffu;
    h0 += c * 5;
    c = h0 >> 26;
    h0 &= 0x3ffffffu;
    h1 += c;

    /* Compute h + -p and keep it if it did not borrow (h >= 2^130-5). */
    {
        uint32_t g0 = h0 + 5;
        uint32_t g4;
        uint32_t mask;

        c = g0 >> 26;
        g0 &= 0x3ffffffu;
        {
            uint32_t g1 = h1 + c;
            uint32_t g2;
            uint32_t g3;

            c = g1 >> 26;
            g1 &= 0x3ffffffu;
            g2 = h2 + c;
            c = g2 >> 26;
            g2 &= 0x3ffffffu;
            g3 = h3 + c;
            c = g3 >> 26;
            g3 &= 0x3ffffffu;
            g4 = h4 + c - (1u << 26);

            mask = (g4 >> 31) - 1; /* all ones when g4 did not go negative */
            h0 = (h0 & ~mask) | (g0 & mask);
            h1 = (h1 & ~mask) | (g1 & mask);
            h2 = (h2 & ~mask) | (g2 & mask);
            h3 = (h3 & ~mask) | (g3 & mask);
            h4 = (h4 & ~mask) | (g4 & mask);
        }
    }

    /* Mask each 32-bit word before the carry: the bits above 32 belong to the
     * next word already through the shift, and counting them twice is what a
     * first version of this did. */
    f0 = (((uint64_t)h0 | ((uint64_t)h1 << 26)) & 0xffffffffULL) + ctx->pad[0];
    f1 = (((uint64_t)(h1 >> 6) | ((uint64_t)h2 << 20)) & 0xffffffffULL) + ctx->pad[1] + (f0 >> 32);
    f2 = (((uint64_t)(h2 >> 12) | ((uint64_t)h3 << 14)) & 0xffffffffULL) + ctx->pad[2] + (f1 >> 32);
    f3 = (((uint64_t)(h3 >> 18) | ((uint64_t)h4 << 8)) & 0xffffffffULL) + ctx->pad[3] + (f2 >> 32);

    {
        uint32_t w0 = (uint32_t)f0;
        uint32_t w1 = (uint32_t)f1;
        uint32_t w2 = (uint32_t)f2;
        uint32_t w3 = (uint32_t)f3;

        out[0] = (unsigned char)w0;
        out[1] = (unsigned char)(w0 >> 8);
        out[2] = (unsigned char)(w0 >> 16);
        out[3] = (unsigned char)(w0 >> 24);
        out[4] = (unsigned char)w1;
        out[5] = (unsigned char)(w1 >> 8);
        out[6] = (unsigned char)(w1 >> 16);
        out[7] = (unsigned char)(w1 >> 24);
        out[8] = (unsigned char)w2;
        out[9] = (unsigned char)(w2 >> 8);
        out[10] = (unsigned char)(w2 >> 16);
        out[11] = (unsigned char)(w2 >> 24);
        out[12] = (unsigned char)w3;
        out[13] = (unsigned char)(w3 >> 8);
        out[14] = (unsigned char)(w3 >> 16);
        out[15] = (unsigned char)(w3 >> 24);
    }

    /* The one-time key and the accumulator are key material. */
    cc_clear(sizeof(*ctx), ctx);
}
