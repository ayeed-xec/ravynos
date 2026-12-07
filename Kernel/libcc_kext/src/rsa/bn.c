/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The ravynOS Authors */

/*
 * Fixed-width modular arithmetic for ccrsa: Montgomery multiplication and
 * exponentiation over `uint32_t` limbs. Everything is a caller-provided or
 * stack array; there is no allocation and no I/O.
 */

#include <corecrypto/ccrsa.h>

/* Little-endian limbs internally (word 0 least significant). */

static int bn_cmp(const uint32_t *a, const uint32_t *b, size_t len)
{
    size_t i = len;

    while (i-- > 0) {
        if (a[i] != b[i]) {
            return a[i] > b[i] ? 1 : -1;
        }
    }
    return 0;
}

/* a -= b in place, both `len` words; the borrow is dropped. */
static void bn_sub(uint32_t *a, const uint32_t *b, size_t len)
{
    uint64_t borrow = 0;

    for (size_t i = 0; i < len; i++) {
        uint64_t d = (uint64_t)a[i] - (uint64_t)b[i] - borrow;
        a[i] = (uint32_t)d;
        borrow = (d >> 63) & 1u;
    }
}

/* a = 2*a mod n for a < n; n >= 1. */
static void bn_double_mod(uint32_t *a, const uint32_t *n, size_t len)
{
    uint32_t carry = 0;

    for (size_t i = 0; i < len; i++) {
        uint32_t hi = a[i] >> 31;
        a[i] = (uint32_t)(a[i] << 1) | carry;
        carry = hi;
    }
    if (carry != 0 || bn_cmp(a, n, len) >= 0) {
        bn_sub(a, n, len);
    }
}

/* -n0^-1 mod 2^32, by five Newton steps (each doubles the correct bits). */
static uint32_t bn_mont_inv(uint32_t n0)
{
    uint32_t inv = 1;

    for (unsigned i = 0; i < 5; i++) {
        inv *= 2u - n0 * inv;
    }
    return 0u - inv;
}

/*
 * z = a*b*R^-1 mod n (CIOS), R = 2^(32*len). Inputs are < n and n is odd.
 * `z` may alias `a` or `b`: the product is accumulated in `t` first.
 */
static void bn_mont_mul(uint32_t *z, const uint32_t *a, const uint32_t *b, const uint32_t *n,
                        size_t len, uint32_t n0inv)
{
    uint32_t t[CCRSA_MAX_MODULUS_WORDS + 2] = {0};

    for (size_t i = 0; i < len; i++) {
        uint64_t c = 0;
        uint64_t c2;
        uint32_t m;

        for (size_t j = 0; j < len; j++) {
            c += (uint64_t)t[j] + (uint64_t)a[j] * b[i];
            t[j] = (uint32_t)c;
            c >>= 32;
        }
        c += (uint64_t)t[len];
        t[len] = (uint32_t)c;
        t[len + 1] = (uint32_t)(c >> 32);

        m = t[0] * n0inv;
        c = (uint64_t)t[0] + (uint64_t)m * n[0];
        for (size_t j = 1; j < len; j++) {
            uint64_t s = (uint64_t)t[j] + (uint64_t)m * n[j] + (c >> 32);
            t[j - 1] = (uint32_t)s;
            c = s;
        }
        c2 = (uint64_t)t[len] + (c >> 32);
        t[len - 1] = (uint32_t)c2;
        t[len] = t[len + 1] + (uint32_t)(c2 >> 32);
        t[len + 1] = 0;
    }

    if (t[len] != 0 || bn_cmp(t, n, len) >= 0) {
        bn_sub(t, n, len);
    }
    for (size_t i = 0; i < len; i++) {
        z[i] = t[i];
    }
}

int ccbn_mod_exp(uint32_t *dst, const uint32_t *base, const uint32_t *exp, const uint32_t *modulus,
                 size_t len_words)
{
    uint32_t n[CCRSA_MAX_MODULUS_WORDS];
    uint32_t a[CCRSA_MAX_MODULUS_WORDS];
    uint32_t e[CCRSA_MAX_MODULUS_WORDS];
    uint32_t r[CCRSA_MAX_MODULUS_WORDS];
    uint32_t bm[CCRSA_MAX_MODULUS_WORDS];
    uint32_t one[CCRSA_MAX_MODULUS_WORDS] = {0};
    uint32_t r2[CCRSA_MAX_MODULUS_WORDS];
    uint32_t n0inv;
    size_t top;
    int n_gt_one = 0;

    if (dst == NULL || base == NULL || exp == NULL || modulus == NULL || len_words == 0 ||
        len_words > CCRSA_MAX_MODULUS_WORDS) {
        return -1;
    }

    /* Big-endian limbs to little-endian, which the arithmetic uses. */
    for (size_t i = 0; i < len_words; i++) {
        n[i] = modulus[len_words - 1 - i];
        a[i] = base[len_words - 1 - i];
        e[i] = exp[len_words - 1 - i];
    }

    if ((n[0] & 1u) == 0) {
        return -1;
    }
    n_gt_one = n[0] > 1u;
    for (size_t i = 1; i < len_words; i++) {
        if (n[i] != 0) {
            n_gt_one = 1;
        }
    }
    if (!n_gt_one) {
        return -1;
    }

    n0inv = bn_mont_inv(n[0]);

    /* r = R mod n, R = 2^(32*len_words), by repeated doubling of 1. */
    r[0] = 1;
    for (size_t i = 1; i < len_words; i++) {
        r[i] = 0;
    }
    for (size_t i = 0; i < 32u * len_words; i++) {
        bn_double_mod(r, n, len_words);
    }
    /* r2 = R^2 mod n: the same doubling applied to R. */
    for (size_t i = 0; i < len_words; i++) {
        r2[i] = r[i];
    }
    for (size_t i = 0; i < 32u * len_words; i++) {
        bn_double_mod(r2, n, len_words);
    }

    /* one = Montgomery form of 1. */
    for (size_t i = 0; i < len_words; i++) {
        one[i] = r[i];
    }

    if (bn_cmp(a, n, len_words) >= 0) {
        bn_sub(a, n, len_words);
    }
    bn_mont_mul(bm, a, r2, n, len_words, n0inv);

    /* Highest set exponent bit, scanning big-endian limb order. */
    top = len_words * 32u;
    while (top > 0) {
        size_t bit = top - 1;
        uint32_t limb = e[bit / 32u];
        if (((limb >> (bit % 32u)) & 1u) != 0) {
            break;
        }
        top--;
    }
    if (top == 0) {
        /* exp == 0: the answer is 1 mod n, and n > 1 here. */
        for (size_t i = 0; i < len_words; i++) {
            dst[i] = 0;
        }
        dst[len_words - 1] = 1;
        return 0;
    }

    for (size_t i = 0; i < len_words; i++) {
        r[i] = one[i];
    }
    for (size_t bit = top; bit-- > 0;) {
        uint32_t limb = e[bit / 32u];
        bn_mont_mul(r, r, r, n, len_words, n0inv);
        if (((limb >> (bit % 32u)) & 1u) != 0) {
            bn_mont_mul(r, r, bm, n, len_words, n0inv);
        }
    }

    /* Out of Montgomery form: multiply by 1. */
    for (size_t i = 0; i < len_words; i++) {
        one[i] = 0;
    }
    one[0] = 1;
    bn_mont_mul(r, r, one, n, len_words, n0inv);

    for (size_t i = 0; i < len_words; i++) {
        dst[len_words - 1 - i] = r[i];
    }
    return 0;
}
