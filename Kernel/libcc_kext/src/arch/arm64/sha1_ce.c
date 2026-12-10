/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The ravynOS Authors */

/*
 * SHA-1's compression function on the ARMv8 SHA1 extensions: four rounds per
 * `sha1c`/`sha1p`/`sha1m` instruction (rounds 0-19 use C, 20-39 P, 40-59 M,
 * 60-79 P again), with E carried from one group to the next by `sha1h`, which
 * rotates the entering A left by thirty — exactly the E that group leaves.
 *
 * The message schedule is the scalar one from sha1.c, on purpose: it is the
 * definition of the algorithm and the thing the suite compares against, and
 * `sha1su0`/`sha1su1` can be added later without touching the round structure.
 *
 * Compiles to nothing where the target has no SHA1 extensions; the seam decides
 * when `ccsha1_compress_ce()` may be selected.
 */

#include <corecrypto/ccdigest.h>

#if defined(__aarch64__)

#include <arm_neon.h>
#include <stdint.h>

#define SHA1_CE_TARGET __attribute__((target("+crypto")))

/* FIPS 180-4 §4.2.1: one constant per twenty rounds. */
static const uint32_t sha1_k[4] = {0x5a827999u, 0x6ed9eba1u, 0x8f1bbcdcu, 0xca62c1d6u};

static uint32_t rol32(uint32_t x, unsigned n)
{
    return (x << n) | (x >> (32 - n));
}

SHA1_CE_TARGET void ccsha1_compress_ce(ccdigest_state_t vstate, size_t nblocks,
                                       const void *vdata)
{
    uint32_t *state = (uint32_t *)vstate;
    const unsigned char *data = (const unsigned char *)vdata;
    uint32x4_t abcd = vld1q_u32(&state[0]);
    uint32_t e = state[4];

    while (nblocks-- != 0) {
        const uint32x4_t abcd0 = abcd;
        const uint32_t e0 = e;
        uint32_t w[80];

        for (int i = 0; i < 16; i++) {
            w[i] = (uint32_t)data[4 * i] << 24 | (uint32_t)data[4 * i + 1] << 16 |
                   (uint32_t)data[4 * i + 2] << 8 | (uint32_t)data[4 * i + 3];
        }
        for (int i = 16; i < 80; i++) {
            w[i] = rol32(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
        }

        for (int g = 0; g < 20; g++) {
            const uint32x4_t wk = vaddq_u32(vdupq_n_u32(sha1_k[g / 5]), vld1q_u32(&w[4 * g]));
            const uint32_t enext = vsha1h_u32(vgetq_lane_u32(abcd, 0));

            if (g < 5) {
                abcd = vsha1cq_u32(abcd, e, wk);
            } else if (g < 10) {
                abcd = vsha1pq_u32(abcd, e, wk);
            } else if (g < 15) {
                abcd = vsha1mq_u32(abcd, e, wk);
            } else {
                abcd = vsha1pq_u32(abcd, e, wk);
            }
            e = enext;
        }

        abcd = vaddq_u32(abcd, abcd0);
        e += e0;
        data += 64;
    }

    vst1q_u32(&state[0], abcd);
    state[4] = e;
}

#else /* !__aarch64__ */

typedef int cc_sha1_ce_unused;

#endif /* __aarch64__ */
