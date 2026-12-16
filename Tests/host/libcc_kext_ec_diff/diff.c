/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The ravynOS Authors */

#include <corecrypto/ccec.h>

#include <stdint.h>
#include <stdio.h>
#include <string.h>

int ccp256_field_matches(const uint64_t a[4], const uint64_t b[4]);

#define POINT CCEC_P256_POINT_NBYTES

static uint64_t rng = 0x9e3779b97f4a7c15ULL;
static unsigned long compared;

static uint64_t rnd64(void)
{
    rng ^= rng << 13;
    rng ^= rng >> 7;
    rng ^= rng << 17;
    return rng;
}

static const uint64_t edge_limbs[] = {
    0x0ULL,
    0x1ULL,
    0xffffffffULL,
    0x100000000ULL,
    0xffffffff00000000ULL,
    0xffffffff00000001ULL,
    0x8000000000000000ULL,
    0xfffffffffffffffeULL,
    0xffffffffffffffffULL,
};

#define EDGES (sizeof(edge_limbs) / sizeof(edge_limbs[0]))

static void field_operand(uint64_t v[4], unsigned long round)
{
    for (int i = 0; i < 4; i++) {
        const uint64_t r = rnd64();

        v[i] = (round & 1u) != 0 && (r & 3u) != 0 ? edge_limbs[(r >> 8) % EDGES] : rnd64();
    }
}

static int field_cases(void)
{
    static const uint64_t prime[4] = {0xffffffffffffffffULL, 0x00000000ffffffffULL, 0x0ULL,
                                      0xffffffff00000001ULL};
    uint64_t a[4], b[4];
    int bad = 0;

    for (unsigned long round = 0; round < 200000; round++) {
        field_operand(a, round);
        field_operand(b, round >> 1);
        if (round % 97 == 0) {
            memcpy(a, prime, sizeof(a));
            a[0] -= round % 5;
        }
        if (round % 89 == 0) {
            memcpy(b, prime, sizeof(b));
            b[0] -= round % 3;
        }
        if (ccp256_field_matches(a, b) != 1) {
            fprintf(stderr, "p256 field: round %lu differs\n", round);
            bad = 1;
        }
        compared++;
    }
    return bad;
}

static void scalar(unsigned char k[32], unsigned shape)
{
    unsigned char raw[32];

    for (int i = 0; i < 32; i++) {
        raw[i] = (unsigned char)rnd64();
    }
    switch (shape) {
    case 1:
        memset(raw, 0, 32);
        raw[31] = (unsigned char)(1 + rnd64() % 40);
        break;
    case 2:
        memset(raw, 0xff, 32);
        raw[31] = (unsigned char)rnd64();
        break;
    case 3:
        memset(raw, 0x0f, 32);
        break;
    case 4:
        memset(raw, 0xf0, 32);
        break;
    case 5:
        memset(raw, 0, 32);
        raw[rnd64() % 32] = (unsigned char)(1u << (rnd64() % 8));
        break;
    case 6:
        memset(raw + 16, 0, 16);
        break;
    default:
        break;
    }
    ccp256_scalar_reduce(k, raw);
    if (memcmp(k, (unsigned char[32]){0}, 32) == 0) {
        k[31] = 1;
    }
}

static int same(const char *what, unsigned round, const unsigned char *x, const unsigned char *y)
{
    compared++;
    if (memcmp(x, y, POINT) != 0) {
        fprintf(stderr, "p256 %s: round %u differs\n", what, round);
        return 1;
    }
    return 0;
}

static int point_cases(void)
{
    static const unsigned char one[32] = {[31] = 1};
    static const unsigned char two[32] = {[31] = 2};
    unsigned char g[POINT], g2[POINT], a[32], b[32], c[32];
    unsigned char pa[POINT], pb[POINT], left[POINT], right[POINT];
    int bad = 0;

    if (ccp256_point_mul_base(g, one) != 0 || ccp256_point_mul_base(g2, two) != 0 ||
        ccp256_point_add(left, g, g) != 0) {
        return 1;
    }
    bad |= same("doubling", 0, left, g2);

    for (unsigned window = 0; window < 64; window++) {
        for (unsigned digit = 1; digit < 16; digit++) {
            memset(a, 0, sizeof(a));
            a[31 - window / 2] = (unsigned char)(digit << (4 * (window % 2)));
            if (ccp256_point_mul_base(left, a) != 0 || ccp256_point_mul(right, a, g) != 0) {
                fprintf(stderr, "p256: table entry %u of window %u refused\n", digit, window);
                return 1;
            }
            bad |= same("table entry", window * 16 + digit, left, right);
        }
    }

    for (unsigned round = 0; round < 280; round++) {
        scalar(a, round % 7);
        scalar(b, (round / 7) % 7);
        if (ccp256_point_mul_base(pa, a) != 0 || ccp256_point_mul_base(pb, b) != 0 ||
            ccp256_point_mul(left, a, g) != 0) {
            fprintf(stderr, "p256: round %u refused a valid scalar\n", round);
            return 1;
        }
        bad |= same("base against general", round, left, pa);

        if (ccp256_scalar_mul(c, a, b) != 0 || ccp256_point_mul(left, a, pb) != 0 ||
            ccp256_point_mul_base(right, c) != 0) {
            fprintf(stderr, "p256: round %u refused a product\n", round);
            return 1;
        }
        bad |= same("product", round, left, right);

        if (ccp256_scalar_add(c, a, b) == 0 && ccp256_point_mul_base(right, c) == 0 &&
            ccp256_point_add(left, pa, pb) == 0) {
            bad |= same("sum", round, left, right);
        }
        fwrite(pa, 1, POINT, stdout);
        fwrite(left, 1, POINT, stdout);
    }
    return bad;
}

int main(void)
{
    int bad = field_cases();

    bad |= point_cases();
    if (bad != 0) {
        return 1;
    }
    fprintf(stderr, "libcc_kext_ec_diff: %lu comparisons equal\n", compared);
    return 0;
}
