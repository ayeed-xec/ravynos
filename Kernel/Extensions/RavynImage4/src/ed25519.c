// SPDX-License-Identifier: BSD-2-Clause
// Copyright (c) 2026 The ravynOS Authors
//
// Ed25519 signature verification from RFC 8032. Field elements use five
// 51-bit limbs; points use extended coordinates (X, Y, Z, T) with a = -1.
// Verification only, so field operations are not constant time.

#include "../include/rv_ed25519.h"

typedef unsigned __int128 rv_u128;

typedef struct {
    uint64_t v[5];
} rv_fe;

typedef struct {
    rv_fe X, Y, Z, T;
} rv_point;

#define RV_FE_MASK ((1ULL << 51) - 1)

static const uint8_t rv_const_d[32] = {163, 120, 89,  19,  202, 77,  235, 117, 171, 216, 65,
                                       65,  77,  10,  112, 0,   152, 232, 121, 119, 121, 64,
                                       199, 140, 115, 254, 111, 43,  238, 108, 3,   82};
static const uint8_t rv_const_bx[32] = {26,  213, 37,  143, 96,  45,  86,  201, 178, 167, 37,
                                        149, 96,  199, 44,  105, 92,  220, 214, 253, 49,  226,
                                        164, 192, 254, 83,  110, 205, 211, 54,  105, 33};
static const uint8_t rv_const_by[32] = {88,  102, 102, 102, 102, 102, 102, 102, 102, 102, 102,
                                        102, 102, 102, 102, 102, 102, 102, 102, 102, 102, 102,
                                        102, 102, 102, 102, 102, 102, 102, 102, 102, 102};
static const uint8_t rv_const_l[32] = {237, 211, 245, 92,  26, 99, 18, 88, 214, 156, 247,
                                       162, 222, 249, 222, 20, 0,  0,  0,  0,   0,   0,
                                       0,   0,   0,   0,   0,  0,  0,  0,  0,   16};
static const uint8_t rv_const_sqrtm1[32] = {176, 160, 14, 74,  39,  27,  238, 196, 120, 228, 47,
                                            173, 6,   24, 67,  47,  167, 215, 251, 61,  153, 0,
                                            77,  43,  11, 223, 193, 79,  128, 36,  131, 43};

static void rv_fe_zero(rv_fe *h)
{
    for (unsigned i = 0; i < 5; i++) {
        h->v[i] = 0;
    }
}

static void rv_fe_one(rv_fe *h)
{
    rv_fe_zero(h);
    h->v[0] = 1;
}

static void rv_fe_copy(rv_fe *h, const rv_fe *f)
{
    for (unsigned i = 0; i < 5; i++) {
        h->v[i] = f->v[i];
    }
}

static void rv_fe_carry(rv_fe *h)
{
    uint64_t c;

    c = h->v[0] >> 51;
    h->v[0] &= RV_FE_MASK;
    h->v[1] += c;
    c = h->v[1] >> 51;
    h->v[1] &= RV_FE_MASK;
    h->v[2] += c;
    c = h->v[2] >> 51;
    h->v[2] &= RV_FE_MASK;
    h->v[3] += c;
    c = h->v[3] >> 51;
    h->v[3] &= RV_FE_MASK;
    h->v[4] += c;
    c = h->v[4] >> 51;
    h->v[4] &= RV_FE_MASK;
    h->v[0] += c * 19;
    c = h->v[0] >> 51;
    h->v[0] &= RV_FE_MASK;
    h->v[1] += c;
}

static void rv_fe_add(rv_fe *h, const rv_fe *f, const rv_fe *g)
{
    for (unsigned i = 0; i < 5; i++) {
        h->v[i] = f->v[i] + g->v[i];
    }
    rv_fe_carry(h);
}

static void rv_fe_sub(rv_fe *h, const rv_fe *f, const rv_fe *g)
{
    static const uint64_t two_p[5] = {2 * (RV_FE_MASK - 18), 2 * RV_FE_MASK, 2 * RV_FE_MASK,
                                      2 * RV_FE_MASK, 2 * RV_FE_MASK};
    for (unsigned i = 0; i < 5; i++) {
        h->v[i] = f->v[i] + two_p[i] - g->v[i];
    }
    rv_fe_carry(h);
}

static void rv_fe_mul(rv_fe *h, const rv_fe *f, const rv_fe *g)
{
    rv_u128 c[5] = {0, 0, 0, 0, 0};

    for (unsigned i = 0; i < 5; i++) {
        for (unsigned j = 0; j < 5; j++) {
            rv_u128 prod = (rv_u128)f->v[i] * g->v[j];
            unsigned k = i + j;
            if (k < 5) {
                c[k] += prod;
            }
            else {
                c[k - 5] += prod * 19;
            }
        }
    }

    c[1] += c[0] >> 51;
    c[0] &= RV_FE_MASK;
    c[2] += c[1] >> 51;
    c[1] &= RV_FE_MASK;
    c[3] += c[2] >> 51;
    c[2] &= RV_FE_MASK;
    c[4] += c[3] >> 51;
    c[3] &= RV_FE_MASK;
    c[0] += (c[4] >> 51) * 19;
    c[4] &= RV_FE_MASK;
    c[1] += c[0] >> 51;
    c[0] &= RV_FE_MASK;

    for (unsigned i = 0; i < 5; i++) {
        h->v[i] = (uint64_t)c[i];
    }
    rv_fe_carry(h);
}

static void rv_fe_sq(rv_fe *h, const rv_fe *f)
{
    rv_fe_mul(h, f, f);
}

static void rv_fe_frombytes(rv_fe *h, const uint8_t s[32])
{
    rv_fe_zero(h);
    for (unsigned bit = 0; bit < 255; bit++) {
        if ((s[bit / 8] >> (bit % 8)) & 1) {
            h->v[bit / 51] |= 1ULL << (bit % 51);
        }
    }
}

static bool rv_fe_ge_p(const rv_fe *t)
{
    for (unsigned i = 0; i < 5; i++) {
        if (t->v[i] > RV_FE_MASK) {
            return true;
        }
    }
    for (int i = 4; i >= 1; i--) {
        if (t->v[i] != RV_FE_MASK) {
            return false;
        }
    }
    return t->v[0] >= RV_FE_MASK - 18;
}

static void rv_fe_tobytes(uint8_t s[32], const rv_fe *f)
{
    rv_fe t = *f;

    rv_fe_carry(&t);
    if (rv_fe_ge_p(&t)) {
        uint64_t p[5] = {RV_FE_MASK - 18, RV_FE_MASK, RV_FE_MASK, RV_FE_MASK, RV_FE_MASK};
        uint64_t borrow = 0;
        for (unsigned i = 0; i < 5; i++) {
            uint64_t pi = p[i] + borrow;
            if (t.v[i] < pi) {
                t.v[i] = t.v[i] + (1ULL << 51) - pi;
                borrow = 1;
            }
            else {
                t.v[i] -= pi;
                borrow = 0;
            }
        }
    }

    for (unsigned i = 0; i < 32; i++) {
        s[i] = 0;
    }
    for (unsigned bit = 0; bit < 255; bit++) {
        if ((t.v[bit / 51] >> (bit % 51)) & 1) {
            s[bit / 8] |= (uint8_t)(1u << (bit % 8));
        }
    }
}

static bool rv_fe_equal(const rv_fe *f, const rv_fe *g)
{
    uint8_t a[32], b[32];

    rv_fe_tobytes(a, f);
    rv_fe_tobytes(b, g);
    for (unsigned i = 0; i < 32; i++) {
        if (a[i] != b[i]) {
            return false;
        }
    }
    return true;
}

static bool rv_fe_iszero(const rv_fe *f)
{
    uint8_t a[32];

    rv_fe_tobytes(a, f);
    for (unsigned i = 0; i < 32; i++) {
        if (a[i] != 0) {
            return false;
        }
    }
    return true;
}

static void rv_fe_neg(rv_fe *h, const rv_fe *f)
{
    rv_fe z;

    rv_fe_zero(&z);
    rv_fe_sub(h, &z, f);
}

#ifdef RV_ED25519_ENABLE_SIGN
/* out = base^(p - 2), the multiplicative inverse for base != 0. */
static void rv_fe_invert(rv_fe *out, const rv_fe *base)
{
    rv_fe r;

    rv_fe_one(&r);
    for (int bit = 254; bit >= 0; bit--) {
        rv_fe_sq(&r, &r);
        if (bit != 2 && bit != 4) {
            rv_fe_mul(&r, &r, base);
        }
    }
    rv_fe_copy(out, &r);
}
#endif

/* out = base^((p - 5) / 8) = base^(2^252 - 3). */
static void rv_fe_pow2523(rv_fe *out, const rv_fe *base)
{
    rv_fe r;

    rv_fe_one(&r);
    for (int bit = 251; bit >= 0; bit--) {
        rv_fe_sq(&r, &r);
        if (bit != 1) {
            rv_fe_mul(&r, &r, base);
        }
    }
    rv_fe_copy(out, &r);
}

static void rv_point_zero(rv_point *p)
{
    rv_fe_zero(&p->X);
    rv_fe_one(&p->Y);
    rv_fe_one(&p->Z);
    rv_fe_zero(&p->T);
}

static void rv_point_add(rv_point *out, const rv_point *p, const rv_point *q, const rv_fe *d)
{
    rv_fe a, b, c, dd, e, f, g, h, t1, t2;

    rv_fe_sub(&t1, &p->Y, &p->X);
    rv_fe_sub(&t2, &q->Y, &q->X);
    rv_fe_mul(&a, &t1, &t2);

    rv_fe_add(&t1, &p->Y, &p->X);
    rv_fe_add(&t2, &q->Y, &q->X);
    rv_fe_mul(&b, &t1, &t2);

    rv_fe_mul(&t1, &p->T, &q->T);
    rv_fe_mul(&c, &t1, d);
    rv_fe_add(&c, &c, &c);

    rv_fe_mul(&t1, &p->Z, &q->Z);
    rv_fe_add(&dd, &t1, &t1);

    rv_fe_sub(&e, &b, &a);
    rv_fe_sub(&f, &dd, &c);
    rv_fe_add(&g, &dd, &c);
    rv_fe_add(&h, &b, &a);

    rv_fe_mul(&out->X, &e, &f);
    rv_fe_mul(&out->Y, &g, &h);
    rv_fe_mul(&out->T, &e, &h);
    rv_fe_mul(&out->Z, &f, &g);
}

static void rv_point_double(rv_point *out, const rv_point *p)
{
    rv_fe a, b, c, h, e, g, f, t1, t2;

    rv_fe_sq(&a, &p->X);
    rv_fe_sq(&b, &p->Y);
    rv_fe_sq(&c, &p->Z);
    rv_fe_add(&c, &c, &c);
    rv_fe_add(&h, &a, &b);

    rv_fe_add(&t1, &p->X, &p->Y);
    rv_fe_sq(&t2, &t1);
    rv_fe_sub(&e, &h, &t2);
    rv_fe_sub(&g, &a, &b);
    rv_fe_add(&f, &c, &g);

    rv_fe_mul(&out->X, &e, &f);
    rv_fe_mul(&out->Y, &g, &h);
    rv_fe_mul(&out->T, &e, &h);
    rv_fe_mul(&out->Z, &f, &g);
}

static void rv_scalarmult(rv_point *out, const rv_point *p, const uint8_t scalar[32],
                          const rv_fe *d)
{
    rv_point r;

    rv_point_zero(&r);
    for (int bit = 255; bit >= 0; bit--) {
        rv_point_double(&r, &r);
        if ((scalar[bit / 8] >> (bit % 8)) & 1) {
            rv_point_add(&r, &r, p, d);
        }
    }
    *out = r;
}

static bool rv_point_equal(const rv_point *p, const rv_point *q)
{
    rv_fe x1, x2, y1, y2;

    rv_fe_mul(&x1, &p->X, &q->Z);
    rv_fe_mul(&x2, &q->X, &p->Z);
    rv_fe_mul(&y1, &p->Y, &q->Z);
    rv_fe_mul(&y2, &q->Y, &p->Z);
    return rv_fe_equal(&x1, &x2) && rv_fe_equal(&y1, &y2);
}

static bool rv_point_decompress(rv_point *out, const uint8_t s[32], const rv_fe *d,
                                const rv_fe *sqrtm1)
{
    uint8_t tmp[32];
    unsigned sign = s[31] >> 7;
    rv_fe y, y2, u, v, v2, v3, v7, x, t, check;

    for (unsigned i = 0; i < 32; i++) {
        tmp[i] = s[i];
    }
    tmp[31] &= 0x7f;

    rv_fe_frombytes(&y, tmp);
    if (rv_fe_ge_p(&y)) {
        return false;
    }

    rv_fe_sq(&y2, &y);
    rv_fe_sub(&u, &y2, &(rv_fe){{1, 0, 0, 0, 0}});
    rv_fe_mul(&v, d, &y2);
    rv_fe_add(&v, &v, &(rv_fe){{1, 0, 0, 0, 0}});

    rv_fe_sq(&v2, &v);
    rv_fe_mul(&v3, &v2, &v);
    rv_fe_sq(&v7, &v3);
    rv_fe_mul(&v7, &v7, &v);

    rv_fe_mul(&x, &u, &v3);
    rv_fe_mul(&t, &u, &v7);
    rv_fe_pow2523(&t, &t);
    rv_fe_mul(&x, &x, &t);

    rv_fe_sq(&check, &x);
    rv_fe_mul(&check, &check, &v);
    if (!rv_fe_equal(&check, &u)) {
        rv_fe_mul(&x, &x, sqrtm1);
        rv_fe_sq(&check, &x);
        rv_fe_mul(&check, &check, &v);
        if (!rv_fe_equal(&check, &u)) {
            return false;
        }
    }

    if (rv_fe_iszero(&x)) {
        if (sign == 1) {
            return false;
        }
    }
    else {
        uint8_t xb[32];
        rv_fe_tobytes(xb, &x);
        if ((xb[0] & 1) != sign) {
            rv_fe_neg(&x, &x);
        }
    }

    rv_fe_copy(&out->X, &x);
    rv_fe_copy(&out->Y, &y);
    rv_fe_one(&out->Z);
    rv_fe_mul(&out->T, &x, &y);
    return true;
}

static bool rv_scalar_lt(const uint8_t a[32], const uint8_t b[32])
{
    for (int i = 31; i >= 0; i--) {
        if (a[i] != b[i]) {
            return a[i] < b[i];
        }
    }
    return false;
}

static void rv_scalar_sub(uint8_t a[32], const uint8_t b[32])
{
    unsigned borrow = 0;

    for (unsigned i = 0; i < 32; i++) {
        unsigned bi = (unsigned)b[i] + borrow;
        if ((unsigned)a[i] < bi) {
            a[i] = (uint8_t)(a[i] + 256 - bi);
            borrow = 1;
        }
        else {
            a[i] = (uint8_t)(a[i] - bi);
            borrow = 0;
        }
    }
}

static void rv_scalar_mod_l(uint8_t out[32], const uint8_t hash[64])
{
    uint8_t r[32];

    for (unsigned i = 0; i < 32; i++) {
        r[i] = 0;
    }
    for (int bit = 511; bit >= 0; bit--) {
        uint8_t carry = (uint8_t)((hash[bit / 8] >> (bit % 8)) & 1);
        for (unsigned i = 0; i < 32; i++) {
            uint8_t next = (uint8_t)(r[i] >> 7);
            r[i] = (uint8_t)((r[i] << 1) | carry);
            carry = next;
        }
        if (!rv_scalar_lt(r, rv_const_l)) {
            rv_scalar_sub(r, rv_const_l);
        }
    }
    for (unsigned i = 0; i < 32; i++) {
        out[i] = r[i];
    }
}

bool rv_ed25519_verify(const uint8_t signature[64], const uint8_t *message, size_t message_length,
                       const uint8_t public_key[32])
{
    rv_fe d, sqrtm1;
    rv_point base, A, R, sB, hA, sum;
    rv_sha512_ctx_t sha;
    uint8_t hash[64];
    uint8_t h[32];

    if (!rv_scalar_lt(signature + 32, rv_const_l)) {
        return false;
    }

    rv_fe_frombytes(&d, rv_const_d);
    rv_fe_frombytes(&sqrtm1, rv_const_sqrtm1);

    rv_fe_frombytes(&base.X, rv_const_bx);
    rv_fe_frombytes(&base.Y, rv_const_by);
    rv_fe_one(&base.Z);
    rv_fe_mul(&base.T, &base.X, &base.Y);

    if (!rv_point_decompress(&A, public_key, &d, &sqrtm1)) {
        return false;
    }
    if (!rv_point_decompress(&R, signature, &d, &sqrtm1)) {
        return false;
    }

    rv_sha512_init(&sha);
    rv_sha512_update(&sha, signature, 32);
    rv_sha512_update(&sha, public_key, 32);
    rv_sha512_update(&sha, message, message_length);
    rv_sha512_final(&sha, hash);
    rv_scalar_mod_l(h, hash);

    rv_scalarmult(&sB, &base, signature + 32, &d);
    rv_scalarmult(&hA, &A, h, &d);
    rv_point_add(&sum, &R, &hA, &d);

    return rv_point_equal(&sB, &sum);
}

#ifdef RV_ED25519_ENABLE_SIGN
/*
 * Host-only Ed25519 signing (RFC 8032), for the host suite and Tools/rvtc.
 * Never compiled into the kext.
 */
static void rv_scalar_add_l(uint8_t out[32], const uint8_t a[32], const uint8_t b[32])
{
    uint8_t r[33];
    unsigned carry = 0;

    for (unsigned i = 0; i < 32; i++) {
        unsigned s = (unsigned)a[i] + (unsigned)b[i] + carry;
        r[i] = (uint8_t)s;
        carry = s >> 8;
    }
    r[32] = (uint8_t)carry;
    while (r[32] != 0 || !rv_scalar_lt(r, rv_const_l)) {
        unsigned borrow = 0;
        for (unsigned i = 0; i < 32; i++) {
            unsigned bi = (unsigned)rv_const_l[i] + borrow;
            if ((unsigned)r[i] < bi) {
                r[i] = (uint8_t)((unsigned)r[i] + 256 - bi);
                borrow = 1;
            }
            else {
                r[i] = (uint8_t)((unsigned)r[i] - bi);
                borrow = 0;
            }
        }
        r[32] = (uint8_t)((unsigned)r[32] - borrow);
    }
    for (unsigned i = 0; i < 32; i++) {
        out[i] = r[i];
    }
}

static void rv_scalar_muladd_l(uint8_t out[32], const uint8_t k[32], const uint8_t a[32],
                               const uint8_t r[32])
{
    uint8_t acc[32], tmp[32];

    for (unsigned i = 0; i < 32; i++) {
        acc[i] = 0;
    }
    for (int bit = 255; bit >= 0; bit--) {
        rv_scalar_add_l(tmp, acc, acc);
        for (unsigned i = 0; i < 32; i++) {
            acc[i] = tmp[i];
        }
        if ((k[bit / 8] >> (bit % 8)) & 1) {
            rv_scalar_add_l(tmp, acc, a);
            for (unsigned i = 0; i < 32; i++) {
                acc[i] = tmp[i];
            }
        }
    }
    rv_scalar_add_l(out, acc, r);
}

static void rv_point_compress(uint8_t out[32], const rv_point *p)
{
    rv_fe zinv, x, y;
    uint8_t xb[32];

    rv_fe_invert(&zinv, &p->Z);
    rv_fe_mul(&x, &p->X, &zinv);
    rv_fe_mul(&y, &p->Y, &zinv);
    rv_fe_tobytes(out, &y);
    rv_fe_tobytes(xb, &x);
    if (xb[0] & 1) {
        out[31] |= 0x80;
    }
    else {
        out[31] &= 0x7f;
    }
}

void rv_ed25519_sign(const uint8_t seed[32], const uint8_t *message, size_t message_length,
                     uint8_t signature[64], uint8_t public_key[32])
{
    rv_fe d, sqrtm1;
    rv_point base, aB, rB;
    rv_sha512_ctx_t sha;
    uint8_t h[64], prefix[32], a[32], k[32], r[32];

    rv_fe_frombytes(&d, rv_const_d);
    rv_fe_frombytes(&sqrtm1, rv_const_sqrtm1);
    rv_fe_frombytes(&base.X, rv_const_bx);
    rv_fe_frombytes(&base.Y, rv_const_by);
    rv_fe_one(&base.Z);
    rv_fe_mul(&base.T, &base.X, &base.Y);

    rv_sha512_init(&sha);
    rv_sha512_update(&sha, seed, 32);
    rv_sha512_final(&sha, h);

    for (unsigned i = 0; i < 32; i++) {
        a[i] = h[i];
        prefix[i] = h[32 + i];
    }
    a[0] &= 248;
    a[31] &= 127;
    a[31] |= 64;

    rv_scalarmult(&aB, &base, a, &d);
    rv_point_compress(public_key, &aB);

    rv_sha512_init(&sha);
    rv_sha512_update(&sha, prefix, 32);
    rv_sha512_update(&sha, message, message_length);
    rv_sha512_final(&sha, h);
    rv_scalar_mod_l(r, h);

    rv_scalarmult(&rB, &base, r, &d);
    rv_point_compress(signature, &rB);

    rv_sha512_init(&sha);
    rv_sha512_update(&sha, signature, 32);
    rv_sha512_update(&sha, public_key, 32);
    rv_sha512_update(&sha, message, message_length);
    rv_sha512_final(&sha, h);
    rv_scalar_mod_l(k, h);

    rv_scalar_muladd_l(signature + 32, k, a, r);
    (void)sqrtm1;
}
#endif
