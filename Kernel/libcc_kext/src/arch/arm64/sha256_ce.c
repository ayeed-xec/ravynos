/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The ravynOS Authors */

/*
 * SHA-256's compression function on the ARMv8 SHA2 extensions: four rounds per
 * pair of `sha256h`/`sha256h2`, with the state in the register layout those
 * instructions expect ({A,B,C,D} and {E,F,G,H}).
 *
 * The message schedule is the scalar one from sha2.c, on purpose: it is the
 * definition of the algorithm, it is what the suite compares against, and the
 * schedule instructions (`sha256su0/sha256su1`) can be added later without
 * changing the round structure or the test.
 *
 * Compiles to nothing where the target has no SHA2 extensions; the seam decides
 * when `ccsha256_compress_ce()` may be selected.
 */

#include <corecrypto/ccdigest.h>

#if defined(__aarch64__)

#include <arm_neon.h>
#include <stdint.h>

#define SHA256_CE_TARGET __attribute__((target("+crypto")))

static const uint32_t k256[64] = {
    0x428a2f98u, 0x71374491u, 0xb5c0fbcfu, 0xe9b5dba5u, 0x3956c25bu, 0x59f111f1u, 0x923f82a4u,
    0xab1c5ed5u, 0xd807aa98u, 0x12835b01u, 0x243185beu, 0x550c7dc3u, 0x72be5d74u, 0x80deb1feu,
    0x9bdc06a7u, 0xc19bf174u, 0xe49b69c1u, 0xefbe4786u, 0x0fc19dc6u, 0x240ca1ccu, 0x2de92c6fu,
    0x4a7484aau, 0x5cb0a9dcu, 0x76f988dau, 0x983e5152u, 0xa831c66du, 0xb00327c8u, 0xbf597fc7u,
    0xc6e00bf3u, 0xd5a79147u, 0x06ca6351u, 0x14292967u, 0x27b70a85u, 0x2e1b2138u, 0x4d2c6dfcu,
    0x53380d13u, 0x650a7354u, 0x766a0abbu, 0x81c2c92eu, 0x92722c85u, 0xa2bfe8a1u, 0xa81a664bu,
    0xc24b8b70u, 0xc76c51a3u, 0xd192e819u, 0xd6990624u, 0xf40e3585u, 0x106aa070u, 0x19a4c116u,
    0x1e376c08u, 0x2748774cu, 0x34b0bcb5u, 0x391c0cb3u, 0x4ed8aa4au, 0x5b9cca4fu, 0x682e6ff3u,
    0x748f82eeu, 0x78a5636fu, 0x84c87814u, 0x8cc70208u, 0x90befffau, 0xa4506cebu, 0xbef9a3f7u,
    0xc67178f2u,
};

static uint32_t ror32(uint32_t x, unsigned n)
{
    return (x >> n) | (x << (32 - n));
}

SHA256_CE_TARGET void ccsha256_compress_ce(ccdigest_state_t vstate, size_t nblocks,
                                           const void *vdata)
{
    uint32_t *state = (uint32_t *)vstate;
    const unsigned char *data = (const unsigned char *)vdata;
    uint32x4_t abcd = vld1q_u32(&state[0]);
    uint32x4_t efgh = vld1q_u32(&state[4]);

    while (nblocks-- != 0) {
        const uint32x4_t abcd0 = abcd;
        const uint32x4_t efgh0 = efgh;
        uint32_t w[64];

        for (int i = 0; i < 16; i++) {
            w[i] = (uint32_t)data[4 * i] << 24 | (uint32_t)data[4 * i + 1] << 16 |
                   (uint32_t)data[4 * i + 2] << 8 | (uint32_t)data[4 * i + 3];
        }
        for (int i = 16; i < 64; i++) {
            uint32_t s0 = ror32(w[i - 15], 7) ^ ror32(w[i - 15], 18) ^ (w[i - 15] >> 3);
            uint32_t s1 = ror32(w[i - 2], 17) ^ ror32(w[i - 2], 19) ^ (w[i - 2] >> 10);

            w[i] = w[i - 16] + s0 + w[i - 7] + s1;
        }

        for (int i = 0; i < 16; i++) {
            const uint32x4_t wk = vaddq_u32(vld1q_u32(&w[4 * i]), vld1q_u32(&k256[4 * i]));
            const uint32x4_t next = vsha256hq_u32(abcd, efgh, wk);

            efgh = vsha256h2q_u32(efgh, abcd, wk);
            abcd = next;
        }

        abcd = vaddq_u32(abcd, abcd0);
        efgh = vaddq_u32(efgh, efgh0);
        data += 64;
    }

    vst1q_u32(&state[0], abcd);
    vst1q_u32(&state[4], efgh);
}

#else /* !__aarch64__ */

typedef int cc_sha2_ce_unused;

#endif /* __aarch64__ */
