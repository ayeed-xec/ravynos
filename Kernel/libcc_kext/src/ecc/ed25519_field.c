/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The ravynOS Authors */

/*
 * Field and group arithmetic for Ed25519 (RFC 8032 section 5.1): the field
 * GF(2^255 - 19) in five 51-bit limbs, points on the twisted Edwards curve
 * -x^2 + y^2 = 1 + d x^2 y^2 in extended coordinates, and scalars modulo the
 * group order L.
 *
 * The limb formulas are the usual 51-bit schoolbook ones; a field element is
 * kept loosely reduced between operations (limbs below 2^54, the product
 * accumulated in 128 bits) and is reduced canonically only in `fe_tobytes`
 * and `fe_frombytes`. Addition is the complete extended formula for a = -1,
 * so the double-and-add ladder never needs an exceptional case and its
 * control flow depends only on the bit count, never on the scalar.
 *
 * Bech32-style constant-time scalar multiply is deliberately not used: the
 * ladder doubles and conditionally adds at every bit with `ge_cmov`, which is
 * slower but has no table indexing and no data-dependent branch.
 */

#include <corecrypto/cc.h>
#include <corecrypto/cced25519.h>

#include <corecrypto/ccmem.h>

#define MASK51 0x7ffffffffffffULL
#define CARRY51(x) ((x) >> 51)

typedef struct cced25519_fe fe;
typedef struct cced25519_ge ge;

static const fe FE_D = {{0x34dca135978a3ULL, 0x1a8283b156ebdULL, 0x5e7a26001c029ULL,
                         0x739c663a03cbbULL, 0x52036cee2b6ffULL}};
static const fe FE_D2 = {{0x69b9426b2f159ULL, 0x35050762add7aULL, 0x3cf44c0038052ULL,
                          0x6738cc7407977ULL, 0x2406d9dc56dffULL}};
static const fe FE_SQRTM1 = {{0x61b274a0ea0b0ULL, 0x0d5a5fc8f189dULL, 0x7ef5e9cbd0c60ULL,
                              0x78595a6804c9eULL, 0x2b8324804fc1dULL}};
static const fe FE_ONE = {{1, 0, 0, 0, 0}};

/* 2p, so fe_sub never underflows for loosely reduced inputs while every
 * limb stays below 2^53 and fe_mul's 128-bit accumulators cannot overflow. */
#define SUB0 0xfffffffffffdaULL
#define SUB1 0xffffffffffffeULL

static uint64_t load64(const unsigned char *p)
{
    uint64_t r = 0;

    for (int i = 7; i >= 0; i--) {
        r = (r << 8) | (uint64_t)p[i];
    }
    return r;
}

static void fe_0(fe *h)
{
    for (int i = 0; i < 5; i++) {
        h->v[i] = 0;
    }
}

static void fe_1(fe *h)
{
    fe_0(h);
    h->v[0] = 1;
}

/* Copies `g` into `f` when b is 1, leaves `f` alone when b is 0. */
static void fe_cmov(fe *f, const fe *g, uint64_t b)
{
    uint64_t mask = (uint64_t)0 - b;

    for (int i = 0; i < 5; i++) {
        f->v[i] ^= mask & (f->v[i] ^ g->v[i]);
    }
}

void cced25519_fe_add(fe *h, const fe *f, const fe *g)
{
    for (int i = 0; i < 5; i++) {
        h->v[i] = f->v[i] + g->v[i];
    }
}

void cced25519_fe_sub(fe *h, const fe *f, const fe *g)
{
    h->v[0] = f->v[0] + SUB0 - g->v[0];
    h->v[1] = f->v[1] + SUB1 - g->v[1];
    h->v[2] = f->v[2] + SUB1 - g->v[2];
    h->v[3] = f->v[3] + SUB1 - g->v[3];
    h->v[4] = f->v[4] + SUB1 - g->v[4];
}

void cced25519_fe_mul(fe *h, const fe *f, const fe *g)
{
    unsigned __int128 r0, r1, r2, r3, r4;
    uint64_t s0, s1, s2, s3, s4, q;

    r0 = (unsigned __int128)f->v[0] * g->v[0] +
         19 * ((unsigned __int128)f->v[1] * g->v[4] + (unsigned __int128)f->v[2] * g->v[3] +
               (unsigned __int128)f->v[3] * g->v[2] + (unsigned __int128)f->v[4] * g->v[1]);
    r1 = (unsigned __int128)f->v[0] * g->v[1] + (unsigned __int128)f->v[1] * g->v[0] +
         19 * ((unsigned __int128)f->v[2] * g->v[4] + (unsigned __int128)f->v[3] * g->v[3] +
               (unsigned __int128)f->v[4] * g->v[2]);
    r2 = (unsigned __int128)f->v[0] * g->v[2] + (unsigned __int128)f->v[1] * g->v[1] +
         (unsigned __int128)f->v[2] * g->v[0] +
         19 * ((unsigned __int128)f->v[3] * g->v[4] + (unsigned __int128)f->v[4] * g->v[3]);
    r3 = (unsigned __int128)f->v[0] * g->v[3] + (unsigned __int128)f->v[1] * g->v[2] +
         (unsigned __int128)f->v[2] * g->v[1] + (unsigned __int128)f->v[3] * g->v[0] +
         19 * ((unsigned __int128)f->v[4] * g->v[4]);
    r4 = (unsigned __int128)f->v[0] * g->v[4] + (unsigned __int128)f->v[1] * g->v[3] +
         (unsigned __int128)f->v[2] * g->v[2] + (unsigned __int128)f->v[3] * g->v[1] +
         (unsigned __int128)f->v[4] * g->v[0];

    q = (uint64_t)CARRY51(r0);
    s0 = (uint64_t)r0 & MASK51;
    r1 += q;
    q = (uint64_t)CARRY51(r1);
    s1 = (uint64_t)r1 & MASK51;
    r2 += q;
    q = (uint64_t)CARRY51(r2);
    s2 = (uint64_t)r2 & MASK51;
    r3 += q;
    q = (uint64_t)CARRY51(r3);
    s3 = (uint64_t)r3 & MASK51;
    r4 += q;
    q = (uint64_t)CARRY51(r4);
    s4 = (uint64_t)r4 & MASK51;

    s0 += q * 19;
    s1 += CARRY51(s0);
    s0 &= MASK51;
    s2 += CARRY51(s1);
    s1 &= MASK51;
    s3 += CARRY51(s2);
    s2 &= MASK51;
    s4 += CARRY51(s3);
    s3 &= MASK51;
    s0 += 19 * CARRY51(s4);
    s4 &= MASK51;
    s1 += CARRY51(s0);
    s0 &= MASK51;

    h->v[0] = s0;
    h->v[1] = s1;
    h->v[2] = s2;
    h->v[3] = s3;
    h->v[4] = s4;
}

static void fe_sq(fe *h, const fe *f)
{
    unsigned __int128 r0, r1, r2, r3, r4;
    uint64_t s0, s1, s2, s3, s4, q;

    r0 = (unsigned __int128)f->v[0] * f->v[0] +
         38 * ((unsigned __int128)f->v[1] * f->v[4] + (unsigned __int128)f->v[2] * f->v[3]);
    r1 = 2 * (unsigned __int128)f->v[0] * f->v[1] + 38 * (unsigned __int128)f->v[2] * f->v[4] +
         19 * (unsigned __int128)f->v[3] * f->v[3];
    r2 = (unsigned __int128)f->v[1] * f->v[1] + 2 * (unsigned __int128)f->v[0] * f->v[2] +
         38 * (unsigned __int128)f->v[3] * f->v[4];
    r3 = 2 * (unsigned __int128)f->v[0] * f->v[3] + 2 * (unsigned __int128)f->v[1] * f->v[2] +
         19 * (unsigned __int128)f->v[4] * f->v[4];
    r4 = 2 * (unsigned __int128)f->v[1] * f->v[3] + 2 * (unsigned __int128)f->v[0] * f->v[4] +
         (unsigned __int128)f->v[2] * f->v[2];

    q = (uint64_t)CARRY51(r0);
    s0 = (uint64_t)r0 & MASK51;
    r1 += q;
    q = (uint64_t)CARRY51(r1);
    s1 = (uint64_t)r1 & MASK51;
    r2 += q;
    q = (uint64_t)CARRY51(r2);
    s2 = (uint64_t)r2 & MASK51;
    r3 += q;
    q = (uint64_t)CARRY51(r3);
    s3 = (uint64_t)r3 & MASK51;
    r4 += q;
    q = (uint64_t)CARRY51(r4);
    s4 = (uint64_t)r4 & MASK51;

    s0 += q * 19;
    s1 += CARRY51(s0);
    s0 &= MASK51;
    s2 += CARRY51(s1);
    s1 &= MASK51;
    s3 += CARRY51(s2);
    s2 &= MASK51;
    s4 += CARRY51(s3);
    s3 &= MASK51;
    s0 += 19 * CARRY51(s4);
    s4 &= MASK51;
    s1 += CARRY51(s0);
    s0 &= MASK51;

    h->v[0] = s0;
    h->v[1] = s1;
    h->v[2] = s2;
    h->v[3] = s3;
    h->v[4] = s4;
}

static void fe_neg(fe *h, const fe *f)
{
    fe zero;

    fe_0(&zero);
    cced25519_fe_sub(h, &zero, f);
}

/* h = 1/f, by the fixed addition chain for p - 2. */
static void fe_invert(fe *h, const fe *f)
{
    fe t0, t1, t2, t3;
    int i;

    fe_sq(&t0, f);
    fe_sq(&t1, &t0);
    fe_sq(&t1, &t1);
    cced25519_fe_mul(&t1, f, &t1);
    cced25519_fe_mul(&t0, &t0, &t1);
    fe_sq(&t2, &t0);
    cced25519_fe_mul(&t1, &t1, &t2);
    fe_sq(&t2, &t1);
    for (i = 1; i < 5; i++) {
        fe_sq(&t2, &t2);
    }
    cced25519_fe_mul(&t1, &t2, &t1);
    fe_sq(&t2, &t1);
    for (i = 1; i < 10; i++) {
        fe_sq(&t2, &t2);
    }
    cced25519_fe_mul(&t2, &t2, &t1);
    fe_sq(&t3, &t2);
    for (i = 1; i < 20; i++) {
        fe_sq(&t3, &t3);
    }
    cced25519_fe_mul(&t2, &t3, &t2);
    fe_sq(&t2, &t2);
    for (i = 1; i < 10; i++) {
        fe_sq(&t2, &t2);
    }
    cced25519_fe_mul(&t1, &t2, &t1);
    fe_sq(&t2, &t1);
    for (i = 1; i < 50; i++) {
        fe_sq(&t2, &t2);
    }
    cced25519_fe_mul(&t2, &t2, &t1);
    fe_sq(&t3, &t2);
    for (i = 1; i < 100; i++) {
        fe_sq(&t3, &t3);
    }
    cced25519_fe_mul(&t2, &t3, &t2);
    fe_sq(&t2, &t2);
    for (i = 1; i < 50; i++) {
        fe_sq(&t2, &t2);
    }
    cced25519_fe_mul(&t1, &t2, &t1);
    fe_sq(&t1, &t1);
    for (i = 1; i < 5; i++) {
        fe_sq(&t1, &t1);
    }
    cced25519_fe_mul(h, &t1, &t0);
}

/* h = f^(2^252 - 3), the exponent the square-root step needs. */
static void fe_pow22523(fe *h, const fe *f)
{
    fe t0, t1, t2;
    int i;

    fe_sq(&t0, f);
    fe_sq(&t1, &t0);
    fe_sq(&t1, &t1);
    cced25519_fe_mul(&t1, f, &t1);
    cced25519_fe_mul(&t0, &t0, &t1);
    fe_sq(&t0, &t0);
    cced25519_fe_mul(&t0, &t1, &t0);
    fe_sq(&t1, &t0);
    for (i = 1; i < 5; i++) {
        fe_sq(&t1, &t1);
    }
    cced25519_fe_mul(&t0, &t1, &t0);
    fe_sq(&t1, &t0);
    for (i = 1; i < 10; i++) {
        fe_sq(&t1, &t1);
    }
    cced25519_fe_mul(&t1, &t1, &t0);
    fe_sq(&t2, &t1);
    for (i = 1; i < 20; i++) {
        fe_sq(&t2, &t2);
    }
    cced25519_fe_mul(&t1, &t2, &t1);
    fe_sq(&t1, &t1);
    for (i = 1; i < 10; i++) {
        fe_sq(&t1, &t1);
    }
    cced25519_fe_mul(&t0, &t1, &t0);
    fe_sq(&t1, &t0);
    for (i = 1; i < 50; i++) {
        fe_sq(&t1, &t1);
    }
    cced25519_fe_mul(&t1, &t1, &t0);
    fe_sq(&t2, &t1);
    for (i = 1; i < 100; i++) {
        fe_sq(&t2, &t2);
    }
    cced25519_fe_mul(&t1, &t2, &t1);
    fe_sq(&t1, &t1);
    for (i = 1; i < 50; i++) {
        fe_sq(&t1, &t1);
    }
    cced25519_fe_mul(&t0, &t1, &t0);
    fe_sq(&t0, &t0);
    fe_sq(&t0, &t0);
    cced25519_fe_mul(h, &t0, f);
}

/* Returns 0 and writes the canonical encoding of h. */
void cced25519_fe_tobytes(unsigned char s[32], const fe *h)
{
    uint64_t t[5], u[5], c, mask;
    int i;

    for (i = 0; i < 5; i++) {
        t[i] = h->v[i];
    }
    /* Three passes fully carry limbs that may have grown to 2^54 in fe_add. */
    for (int pass = 0; pass < 3; pass++) {
        for (i = 0; i < 4; i++) {
            c = CARRY51(t[i]);
            t[i] &= MASK51;
            t[i + 1] += c;
        }
        c = CARRY51(t[4]);
        t[4] &= MASK51;
        t[0] += c * 19;
    }

    /* t is now below 2^255; select t + 19 - 2^255 (that is, t - p) when t >= p. */
    c = 19;
    for (i = 0; i < 5; i++) {
        u[i] = t[i] + c;
        c = CARRY51(u[i]);
        u[i] &= MASK51;
    }
    mask = (uint64_t)0 - c;
    for (i = 0; i < 5; i++) {
        t[i] = (u[i] & mask) | (t[i] & ~mask);
    }
    {
        uint64_t w[4];

        w[0] = t[0] | (t[1] << 51);
        w[1] = (t[1] >> 13) | (t[2] << 38);
        w[2] = (t[2] >> 26) | (t[3] << 25);
        w[3] = (t[3] >> 39) | (t[4] << 12);
        for (i = 0; i < 8; i++) {
            s[i] = (unsigned char)(w[0] >> (8 * i));
            s[8 + i] = (unsigned char)(w[1] >> (8 * i));
            s[16 + i] = (unsigned char)(w[2] >> (8 * i));
            s[24 + i] = (unsigned char)(w[3] >> (8 * i));
        }
    }
}

/* Returns 0 when the 32-byte little-endian value is a canonical y < p. */
int cced25519_fe_frombytes(fe *h, const unsigned char s[32])
{
    uint64_t t[5], c;

    h->v[0] = load64(s) & MASK51;
    h->v[1] = (load64(s + 6) >> 3) & MASK51;
    h->v[2] = (load64(s + 12) >> 6) & MASK51;
    h->v[3] = (load64(s + 19) >> 1) & MASK51;
    h->v[4] = (load64(s + 24) >> 12) & MASK51;

    /* y >= p exactly when adding 19 carries out of bit 255. */
    c = 19;
    for (int i = 0; i < 5; i++) {
        t[i] = h->v[i] + c;
        c = CARRY51(t[i]);
    }
    return c != 0 ? -1 : 0;
}

static int fe_isnegative(const fe *f)
{
    unsigned char s[32];

    cced25519_fe_tobytes(s, f);
    return s[0] & 1;
}

static int fe_isnonzero(const fe *f)
{
    unsigned char s[32];
    unsigned int acc = 0;

    cced25519_fe_tobytes(s, f);
    for (int i = 0; i < 32; i++) {
        acc |= (unsigned int)s[i];
    }
    return acc != 0;
}

static void ge_cmov(ge *r, const ge *a, uint64_t b)
{
    fe_cmov(&r->X, &a->X, b);
    fe_cmov(&r->Y, &a->Y, b);
    fe_cmov(&r->Z, &a->Z, b);
    fe_cmov(&r->T, &a->T, b);
}

void cced25519_ge_add(ge *r, const ge *p, const ge *q)
{
    fe a, b, c, d, e, f, g, h, t;

    cced25519_fe_sub(&a, &p->Y, &p->X);
    cced25519_fe_sub(&t, &q->Y, &q->X);
    cced25519_fe_mul(&a, &a, &t);
    cced25519_fe_add(&b, &p->Y, &p->X);
    cced25519_fe_add(&t, &q->Y, &q->X);
    cced25519_fe_mul(&b, &b, &t);
    cced25519_fe_mul(&c, &p->T, &q->T);
    cced25519_fe_mul(&c, &c, &FE_D2);
    cced25519_fe_mul(&d, &p->Z, &q->Z);
    cced25519_fe_add(&d, &d, &d);
    cced25519_fe_sub(&e, &b, &a);
    cced25519_fe_sub(&f, &d, &c);
    cced25519_fe_add(&g, &d, &c);
    cced25519_fe_add(&h, &b, &a);
    cced25519_fe_mul(&r->X, &e, &f);
    cced25519_fe_mul(&r->Y, &g, &h);
    cced25519_fe_mul(&r->T, &e, &h);
    cced25519_fe_mul(&r->Z, &f, &g);
}

static void ge_double(ge *r, const ge *p)
{
    fe a, b, c, d, e, f, g, h;

    fe_sq(&a, &p->X);
    fe_sq(&b, &p->Y);
    fe_sq(&c, &p->Z);
    cced25519_fe_add(&c, &c, &c);
    fe_neg(&d, &a);
    cced25519_fe_add(&e, &p->X, &p->Y);
    fe_sq(&e, &e);
    cced25519_fe_sub(&e, &e, &a);
    cced25519_fe_sub(&e, &e, &b);
    cced25519_fe_add(&g, &d, &b);
    cced25519_fe_sub(&f, &g, &c);
    cced25519_fe_sub(&h, &d, &b);
    cced25519_fe_mul(&r->X, &e, &f);
    cced25519_fe_mul(&r->Y, &g, &h);
    cced25519_fe_mul(&r->T, &e, &h);
    cced25519_fe_mul(&r->Z, &f, &g);
}

static void ge_identity(ge *h)
{
    fe_0(&h->X);
    fe_1(&h->Y);
    fe_1(&h->Z);
    fe_0(&h->T);
}

void cced25519_ge_encode(unsigned char s[32], const ge *h)
{
    fe zi, x, y;

    fe_invert(&zi, &h->Z);
    cced25519_fe_mul(&x, &h->X, &zi);
    cced25519_fe_mul(&y, &h->Y, &zi);
    cced25519_fe_tobytes(s, &y);
    s[31] ^= (unsigned char)((unsigned int)fe_isnegative(&x) << 7);
}

int cced25519_ge_decode(ge *h, const unsigned char s[32])
{
    fe u, v, v3, vxx, check;
    unsigned char t[32];
    unsigned int sign;

    memcpy(t, s, sizeof(t));
    sign = (unsigned int)(t[31] >> 7);
    t[31] &= 0x7f;
    if (cced25519_fe_frombytes(&h->Y, t) != 0) {
        return -1;
    }
    fe_1(&h->Z);
    fe_sq(&u, &h->Y);
    cced25519_fe_mul(&v, &u, &FE_D);
    cced25519_fe_sub(&u, &u, &FE_ONE); /* u = y^2 - 1 */
    cced25519_fe_add(&v, &v, &FE_ONE); /* v = d y^2 + 1 */

    fe_sq(&v3, &v);
    cced25519_fe_mul(&v3, &v3, &v); /* v3 = v^3 */
    fe_sq(&h->X, &v3);
    cced25519_fe_mul(&h->X, &h->X, &v);
    cced25519_fe_mul(&h->X, &h->X, &u); /* x = u v^7 */
    fe_pow22523(&h->X, &h->X);
    cced25519_fe_mul(&h->X, &h->X, &v3);
    cced25519_fe_mul(&h->X, &h->X, &u); /* x = u v^3 (u v^7)^((p-5)/8) */

    fe_sq(&vxx, &h->X);
    cced25519_fe_mul(&vxx, &vxx, &v);
    cced25519_fe_sub(&check, &vxx, &u);
    if (fe_isnonzero(&check)) {
        cced25519_fe_add(&check, &vxx, &u);
        if (fe_isnonzero(&check)) {
            return -1;
        }
        cced25519_fe_mul(&h->X, &h->X, &FE_SQRTM1);
    }
    if (!fe_isnonzero(&h->X) && sign != 0) {
        return -1; /* x = 0 with the sign bit set is not a point encoding */
    }
    if ((unsigned int)fe_isnegative(&h->X) != sign) {
        fe_neg(&h->X, &h->X);
    }
    cced25519_fe_mul(&h->T, &h->X, &h->Y);
    return 0;
}

int cced25519_ge_base(ge *h)
{
    static const unsigned char base[32] = {
        0x58, 0x66, 0x66, 0x66, 0x66, 0x66, 0x66, 0x66, 0x66, 0x66, 0x66,
        0x66, 0x66, 0x66, 0x66, 0x66, 0x66, 0x66, 0x66, 0x66, 0x66, 0x66,
        0x66, 0x66, 0x66, 0x66, 0x66, 0x66, 0x66, 0x66, 0x66, 0x66,
    };

    return cced25519_ge_decode(h, base);
}

void cced25519_ge_scalarmult(ge *r, const ge *p, const unsigned char s[32])
{
    ge q, t;

    ge_identity(&q);
    for (int i = 255; i >= 0; i--) {
        uint64_t bit = (uint64_t)((s[(unsigned)i >> 3] >> ((unsigned)i & 7)) & 1);
        ge_double(&q, &q);
        cced25519_ge_add(&t, &q, p);
        ge_cmov(&q, &t, bit);
    }
    *r = q;
}

int cced25519_ge_is_small_order(const ge *h)
{
    static const unsigned char identity[32] = {1};
    ge q;
    unsigned char enc[32];

    q = *h;
    ge_double(&q, &q);
    ge_double(&q, &q);
    ge_double(&q, &q);
    cced25519_ge_encode(enc, &q);
    return cc_cmp_safe(sizeof(enc), enc, identity) == 0;
}

/*
 * Scalars, modulo L = 2^252 + 27742317777372353535851937790883648493.
 * Reduction is a fixed 512-iteration shift-and-subtract: the remainder stays
 * below L, so it always fits the eight limbs, and the conditional subtraction
 * is a mask, not a branch.
 */
static const uint32_t SC_L[8] = {
    0x5cf5d3edU, 0x5812631aU, 0xa2f79cd6U, 0x14def9deU,
    0x00000000U, 0x00000000U, 0x00000000U, 0x10000000U,
};

static void sc_reduce_limbs(unsigned char out[32], const uint32_t w[16])
{
    uint32_t r[8] = {0, 0, 0, 0, 0, 0, 0, 0};

    for (int bit = 511; bit >= 0; bit--) {
        uint32_t carry = (w[(unsigned)bit >> 5] >> ((unsigned)bit & 31)) & 1U;

        for (int j = 0; j < 8; j++) {
            uint32_t next = r[j] >> 31;

            r[j] = (r[j] << 1) | carry;
            carry = next;
        }

        uint32_t d[8];
        uint64_t borrow = 0;

        for (int j = 0; j < 8; j++) {
            uint64_t t = (uint64_t)r[j] - (uint64_t)SC_L[j] - borrow;

            d[j] = (uint32_t)t;
            borrow = (t >> 63) & 1U;
        }
        uint32_t sel = (uint32_t)(borrow - 1U); /* all ones when r >= L */
        for (int j = 0; j < 8; j++) {
            r[j] = (d[j] & sel) | (r[j] & ~sel);
        }
    }

    for (int j = 0; j < 8; j++) {
        out[4 * j] = (unsigned char)(r[j] & 0xffU);
        out[4 * j + 1] = (unsigned char)((r[j] >> 8) & 0xffU);
        out[4 * j + 2] = (unsigned char)((r[j] >> 16) & 0xffU);
        out[4 * j + 3] = (unsigned char)((r[j] >> 24) & 0xffU);
    }
}

void cced25519_sc_reduce(unsigned char out[32], const unsigned char *in, size_t len)
{
    uint32_t w[16] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
    size_t n = len < 64 ? len : 64;

    for (size_t i = 0; i < n; i++) {
        w[i >> 2] |= (uint32_t)in[i] << (8 * (i & 3));
    }
    sc_reduce_limbs(out, w);
}

void cced25519_sc_muladd(unsigned char out[32], const unsigned char a[32],
                         const unsigned char b[32], const unsigned char c[32])
{
    uint32_t al[8], bl[8], cl[8], w[16];
    uint32_t p[16] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
    uint64_t carry;
    int i, j;

    for (j = 0; j < 8; j++) {
        al[j] = (uint32_t)a[4 * j] | (uint32_t)a[4 * j + 1] << 8 | (uint32_t)a[4 * j + 2] << 16 |
                (uint32_t)a[4 * j + 3] << 24;
        bl[j] = (uint32_t)b[4 * j] | (uint32_t)b[4 * j + 1] << 8 | (uint32_t)b[4 * j + 2] << 16 |
                (uint32_t)b[4 * j + 3] << 24;
        cl[j] = (uint32_t)c[4 * j] | (uint32_t)c[4 * j + 1] << 8 | (uint32_t)c[4 * j + 2] << 16 |
                (uint32_t)c[4 * j + 3] << 24;
    }

    for (i = 0; i < 8; i++) {
        carry = 0;
        for (j = 0; j < 8; j++) {
            uint64_t t = (uint64_t)p[i + j] + (uint64_t)al[i] * (uint64_t)bl[j] + carry;

            p[i + j] = (uint32_t)t;
            carry = t >> 32;
        }
        p[i + 8] = (uint32_t)carry;
    }

    carry = 0;
    for (j = 0; j < 8; j++) {
        uint64_t t = (uint64_t)p[j] + (uint64_t)cl[j] + carry;

        p[j] = (uint32_t)t;
        carry = t >> 32;
    }
    for (j = 8; j < 16 && carry != 0; j++) {
        uint64_t t = (uint64_t)p[j] + carry;

        p[j] = (uint32_t)t;
        carry = t >> 32;
    }

    for (j = 0; j < 16; j++) {
        w[j] = p[j];
    }
    sc_reduce_limbs(out, w);
}

int cced25519_sc_is_canonical(const unsigned char s[32])
{
    for (int j = 7; j >= 0; j--) {
        uint32_t limb = (uint32_t)s[4 * j] | (uint32_t)s[4 * j + 1] << 8 |
                        (uint32_t)s[4 * j + 2] << 16 | (uint32_t)s[4 * j + 3] << 24;

        if (limb != SC_L[j]) {
            return limb < SC_L[j];
        }
    }
    return 0;
}
