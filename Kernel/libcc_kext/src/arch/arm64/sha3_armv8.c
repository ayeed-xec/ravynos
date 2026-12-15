/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The ravynOS Authors */

/*
 * Keccak-f[1600] on the ARMv8.2 SHA-3 extensions (FEAT_SHA3): EOR3 for the
 * theta parities, RAX1 for theta's mix (xor with a rotate by one), XAR for rho
 * and pi together, and BCAX for chi. Each lane sits in the low half of its own
 * vector register and the lane index is FIPS 202's x + 5y.
 *
 * pi sends lane (x, y) to (y, 2x + 3y), so destination (X, Y) takes its lane
 * from (X + 3Y, X) and its theta value from column X + 3Y. XAR applies that
 * column's d and the source lane's rho rotation in one instruction; the
 * table below was derived from FIPS 202 section 3.2.2/3.2.3 rather than typed
 * from memory: destination 0..24 in order, then the source lane, the column
 * of d, and 64 - rho (XAR rotates right).
 *
 * The guard is the architecture, not the compile-time feature, so the unit
 * is non-empty wherever it can assemble and the caller keeps using the
 * portable permutation in keccak.c whenever the CPU probe says no.
 */

#include <corecrypto/ccsha3.h>

#if defined(__aarch64__)

#include <arm_neon.h>

#define XAR_OP(dst, src, column, rotate) b[dst] = vxarq_u64(s[src], d[column], rotate)

/* Why: names FEAT_SHA3 here so the unit does not depend on the build's -march.
 * The arch= form, not "+sha3": gcc maps a bare "+sha3" onto the armv8-a
 * baseline, where its FEAT_SHA3 intrinsics are still not inlinable. */
__attribute__((target("arch=armv8.2-a+sha3"))) void cckeccak_f1600_armv82(uint64_t state[25])
{
    /* FIPS 202 section 3.2.5: iota's round constants, RC[0] for round 0. */
    static const uint64_t iota_rc[24] = {
        0x0000000000000001ull, 0x0000000000008082ull, 0x800000000000808aull, 0x8000000080008000ull,
        0x000000000000808bull, 0x0000000080000001ull, 0x8000000080008081ull, 0x8000000000008009ull,
        0x000000000000008aull, 0x0000000000000088ull, 0x0000000080008009ull, 0x000000008000000aull,
        0x000000008000808bull, 0x800000000000008bull, 0x8000000000008089ull, 0x8000000000008003ull,
        0x8000000000008002ull, 0x8000000000000080ull, 0x000000000000800aull, 0x800000008000000aull,
        0x8000000080008081ull, 0x8000000000008080ull, 0x0000000080000001ull, 0x8000000080008008ull,
    };
    uint64x2_t s[25];
    uint64x2_t c[5];
    uint64x2_t d[5];
    uint64x2_t b[25];

    for (unsigned i = 0; i < 25; i++) {
        s[i] = vld1q_dup_u64(&state[i]);
    }

    for (unsigned round = 0; round < 24; round++) {
        /* theta: column parities, then d[x] = c[x-1] ^ rol(c[x+1], 1). */
        for (unsigned x = 0; x < 5; x++) {
            c[x] = veor3q_u64(veor3q_u64(s[x], s[x + 5], s[x + 10]), s[x + 15], s[x + 20]);
        }
        for (unsigned x = 0; x < 5; x++) {
            d[x] = vrax1q_u64(c[(x + 4) % 5], c[(x + 1) % 5]);
        }

        /* theta, rho and pi in one pass: one XAR per destination lane. */
        XAR_OP(0, 0, 0, 0);
        XAR_OP(1, 6, 1, 20);
        XAR_OP(2, 12, 2, 21);
        XAR_OP(3, 18, 3, 43);
        XAR_OP(4, 24, 4, 50);
        XAR_OP(5, 3, 3, 36);
        XAR_OP(6, 9, 4, 44);
        XAR_OP(7, 10, 0, 61);
        XAR_OP(8, 16, 1, 19);
        XAR_OP(9, 22, 2, 3);
        XAR_OP(10, 1, 1, 63);
        XAR_OP(11, 7, 2, 58);
        XAR_OP(12, 13, 3, 39);
        XAR_OP(13, 19, 4, 56);
        XAR_OP(14, 20, 0, 46);
        XAR_OP(15, 4, 4, 37);
        XAR_OP(16, 5, 0, 28);
        XAR_OP(17, 11, 1, 54);
        XAR_OP(18, 17, 2, 49);
        XAR_OP(19, 23, 3, 8);
        XAR_OP(20, 2, 2, 2);
        XAR_OP(21, 8, 3, 9);
        XAR_OP(22, 14, 4, 25);
        XAR_OP(23, 15, 0, 23);
        XAR_OP(24, 21, 1, 62);

        /* chi: a[x] ^ (~a[x+1] & a[x+2]), BCAX with the complement rolled in. */
        for (unsigned y = 0; y < 5; y++) {
            const uint64x2_t *r = &b[5 * y];

            s[5 * y + 0] = vbcaxq_u64(r[0], r[2], r[1]);
            s[5 * y + 1] = vbcaxq_u64(r[1], r[3], r[2]);
            s[5 * y + 2] = vbcaxq_u64(r[2], r[4], r[3]);
            s[5 * y + 3] = vbcaxq_u64(r[3], r[0], r[4]);
            s[5 * y + 4] = vbcaxq_u64(r[4], r[1], r[0]);
        }

        /* iota. */
        s[0] = veorq_u64(s[0], vdupq_n_u64(iota_rc[round]));
    }

    for (unsigned i = 0; i < 25; i++) {
        state[i] = vgetq_lane_u64(s[i], 0);
    }
}

#undef XAR_OP

#endif /* __aarch64__ */
