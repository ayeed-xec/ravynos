/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The ravynOS Authors */

/*
 * ChaCha20 on the baseline ARMv8 Advanced SIMD unit: four blocks in lockstep,
 * one 128-bit register per state word, the counter word the only lane that
 * differs between the four. After twenty rounds the serialised blocks are the
 * transpose of those sixteen vectors, which is 64 word stores, noise next to
 * the 80 quarter-rounds.
 *
 * `ccchacha20_crypt_neon` mirrors `ccchacha20_crypt` in chacha20.c: the same
 * keystream tail carried in the context, the same return codes, and the same
 * refusal to move past block 2^32. The four-block path is entered only while
 * four counters starting at the context's next block all fit in 32 bits, so a
 * counter can never wrap inside a group; the scalar block function handles the
 * remainder exactly as the portable loop does.
 *
 * Compiles to nothing where the target has no Advanced SIMD; the seam decides
 * when the NEON stream may replace the portable one.
 */

#include <corecrypto/cchacha.h>
#include <corecrypto/ccmem.h>

#if defined(__aarch64__)

#include <arm_neon.h>

/* Shift counts must be literals for the narrow-shift intrinsics. */
#define VROTL(v, n) vorrq_u32(vshlq_n_u32((v), (n)), vshrq_n_u32((v), 32 - (n)))

#define VQR(a, b, c, d)                                                                            \
    do {                                                                                           \
        (a) = vaddq_u32((a), (b));                                                                 \
        (d) = VROTL(veorq_u32((d), (a)), 16);                                                      \
        (c) = vaddq_u32((c), (d));                                                                 \
        (b) = VROTL(veorq_u32((b), (c)), 12);                                                      \
        (a) = vaddq_u32((a), (b));                                                                 \
        (d) = VROTL(veorq_u32((d), (a)), 8);                                                       \
        (c) = vaddq_u32((c), (d));                                                                 \
        (b) = VROTL(veorq_u32((b), (c)), 7);                                                       \
    } while (0)

static void store32(unsigned char *p, uint32_t v)
{
    p[0] = (unsigned char)v;
    p[1] = (unsigned char)(v >> 8);
    p[2] = (unsigned char)(v >> 16);
    p[3] = (unsigned char)(v >> 24);
}

/*
 * Four keystream blocks from one state, counters state[12]..state[12]+3. The
 * caller must keep state[12] + 3 within 32 bits; `ccchacha20_crypt_neon` does.
 */
void ccchacha20_blocks4_neon(const uint32_t state[CCCHACHA20_STATE_WORDS], void *out)
{
    uint32x4_t x[CCCHACHA20_STATE_WORDS];
    uint32_t t[CCCHACHA20_STATE_WORDS][4];
    unsigned char *dst = (unsigned char *)out;

    for (unsigned i = 0; i < CCCHACHA20_STATE_WORDS; i++) {
        x[i] = vdupq_n_u32(state[i]);
    }
    x[12] = vsetq_lane_u32(state[12] + 3,
                           vsetq_lane_u32(state[12] + 2, vsetq_lane_u32(state[12] + 1, x[12], 1), 2),
                           3);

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
        x[i] = vaddq_u32(x[i], vdupq_n_u32(state[i]));
    }
    /* The counter lanes were seeded with state[12] + {0,1,2,3}, and the generic
     * add above already put state[12] back on every lane, so only the small
     * per-lane offsets are still owed here. */
    x[12] = vaddq_u32(x[12], vsetq_lane_u32(3,
                                             vsetq_lane_u32(2,
                                                            vsetq_lane_u32(1, vdupq_n_u32(0), 1), 2),
                                             3));
    for (unsigned i = 0; i < CCCHACHA20_STATE_WORDS; i++) {
        vst1q_u32(t[i], x[i]);
    }
    for (unsigned b = 0; b < 4; b++) {
        for (unsigned i = 0; i < CCCHACHA20_STATE_WORDS; i++) {
            store32(dst + b * CCCHACHA20_BLOCK_SIZE + 4 * i, t[i][b]);
        }
    }
    cc_clear(sizeof(t), t);
}

int ccchacha20_crypt_neon(struct ccchacha20_ctx *ctx, size_t nbytes, const void *in, void *out)
{
    const unsigned char *src = (const unsigned char *)in;
    unsigned char *dst = (unsigned char *)out;
    size_t left = nbytes;

    if (ctx == NULL || (ctx->flags & CCCHACHA20_KEY_SET) == 0) {
        return -1;
    }
    if (nbytes != 0 && (in == NULL || out == NULL)) {
        return -1;
    }

    /* Four blocks while the stream is block-aligned and all four counters fit;
     * a group that would cross 2^32 is left to the scalar loop, which refuses
     * the exact block that wraps. */
    while (left >= 4 * CCCHACHA20_BLOCK_SIZE && ctx->used == CCCHACHA20_BLOCK_SIZE) {
        uint32_t start = ctx->state[12] - ctx->blocks;
        unsigned char stream[4 * CCCHACHA20_BLOCK_SIZE];

        if ((uint64_t)start + (uint64_t)ctx->blocks + 4 > 0x100000000ULL) {
            break;
        }
        /* The keystream goes to its own buffer: callers use this in place, and
         * reading src after writing dst would XOR the keystream with itself. */
        ccchacha20_blocks4_neon(ctx->state, stream);
        for (size_t i = 0; i < 4 * CCCHACHA20_BLOCK_SIZE; i++) {
            dst[i] = (unsigned char)(src[i] ^ stream[i]);
        }
        /* The scalar path leaves the last block's keystream in the cache with
         * used == 64; keep that invariant so the two paths leave the context in
         * the same state, not merely the same bytes. */
        memcpy(ctx->keystream, stream + 3 * CCCHACHA20_BLOCK_SIZE, CCCHACHA20_BLOCK_SIZE);
        cc_clear(sizeof(stream), stream);
        ctx->state[12] = ctx->state[12] + 4;
        ctx->blocks += 4;
        src += 4 * CCCHACHA20_BLOCK_SIZE;
        dst += 4 * CCCHACHA20_BLOCK_SIZE;
        left -= 4 * CCCHACHA20_BLOCK_SIZE;
    }

    while (left > 0) {
        size_t take;

        if (ctx->used == CCCHACHA20_BLOCK_SIZE) {
            uint32_t start = ctx->state[12] - ctx->blocks;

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

#else /* !__aarch64__ */

typedef int cc_chacha20_neon_unused;

#endif /* __aarch64__ */
