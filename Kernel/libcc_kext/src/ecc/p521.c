/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The ravynOS Authors */

/*
 * NIST P-521 (secp521r1): ECDH and ECDSA with an RFC 6979 nonce, against
 * the contract in <corecrypto/ccp384.h>.
 *
 * Arithmetic is nine 64-bit limbs, little-endian, held in Montgomery form
 * for both the field modulus p and the group order n. One CIOS pass computes a
 * product, so a field or scalar multiply runs the same instructions whatever
 * its operands hold. The scalar multiply is a fixed 576-step Montgomery
 * ladder, and the group law resolves its exceptional cases (P = Q, P = -Q and
 * the point at infinity) by selecting between a general addition and a
 * doubling instead of branching on the operands.
 *
 * The constants are the ones FIPS 186-5 and SEC 2 publish; the suite checks
 * them against the curve equation and the RFC 6979 vectors.
 */

#include <corecrypto/cc.h>
#include <corecrypto/cchmac.h>
#include <corecrypto/ccp384.h>
#include <corecrypto/ccsha.h>

#include <corecrypto/ccmem.h>
#include <stdint.h>

typedef uint64_t u64;
typedef unsigned __int128 u128;

#define LIMBS 9

typedef struct {
    u64 l[LIMBS];
} fe;

static const fe p_mod = {{
    0xFFFFFFFFFFFFFFFFULL,
    0xFFFFFFFFFFFFFFFFULL,
    0xFFFFFFFFFFFFFFFFULL,
    0xFFFFFFFFFFFFFFFFULL,
    0xFFFFFFFFFFFFFFFFULL,
    0xFFFFFFFFFFFFFFFFULL,
    0xFFFFFFFFFFFFFFFFULL,
    0xFFFFFFFFFFFFFFFFULL,
    0x00000000000001FFULL,
}};

static const fe n_mod = {{
    0xBB6FB71E91386409ULL,
    0x3BB5C9B8899C47AEULL,
    0x7FCC0148F709A5D0ULL,
    0x51868783BF2F966BULL,
    0xFFFFFFFFFFFFFFFAULL,
    0xFFFFFFFFFFFFFFFFULL,
    0xFFFFFFFFFFFFFFFFULL,
    0xFFFFFFFFFFFFFFFFULL,
    0x00000000000001FFULL,
}};

static const fe curve_b = {{
    0xEF451FD46B503F00ULL,
    0x3573DF883D2C34F1ULL,
    0x1652C0BD3BB1BF07ULL,
    0x56193951EC7E937BULL,
    0xB8B489918EF109E1ULL,
    0xA2DA725B99B315F3ULL,
    0x929A21A0B68540EEULL,
    0x953EB9618E1C9A1FULL,
    0x0000000000000051ULL,
}};

static const fe gen_x = {{
    0xF97E7E31C2E5BD66ULL,
    0x3348B3C1856A429BULL,
    0xFE1DC127A2FFA8DEULL,
    0xA14B5E77EFE75928ULL,
    0xF828AF606B4D3DBAULL,
    0x9C648139053FB521ULL,
    0x9E3ECB662395B442ULL,
    0x858E06B70404E9CDULL,
    0x00000000000000C6ULL,
}};

static const fe gen_y = {{
    0x88BE94769FD16650ULL,
    0x353C7086A272C240ULL,
    0xC550B9013FAD0761ULL,
    0x97EE72995EF42640ULL,
    0x17AFBD17273E662CULL,
    0x98F54449579B4468ULL,
    0x5C8A5FB42C7D1BD9ULL,
    0x39296A789A3BC004ULL,
    0x0000000000000118ULL,
}};

/* R^2 mod m with R = 2^576, the constant that converts into Montgomery form. */
static const fe rr_p = {{
    0x0000000000000000ULL,
    0x0000400000000000ULL,
    0x0000000000000000ULL,
    0x0000000000000000ULL,
    0x0000000000000000ULL,
    0x0000000000000000ULL,
    0x0000000000000000ULL,
    0x0000000000000000ULL,
    0x0000000000000000ULL,
}};

static const fe rr_n = {{
    0x137CD04DCF15DD04ULL,
    0xF707BADCE5547EA3ULL,
    0x12A78D38794573FFULL,
    0xD3721EF557F75E06ULL,
    0xDD6E23D82E49C7DBULL,
    0xCFF3D142B7756E3EULL,
    0x5BCC6D61A8E567BCULL,
    0x2D8E03D1492D0D45ULL,
    0x000000000000003DULL,
}};

/* p - 2 and n - 2: the exponents of the two inversions (both moduli prime). */
static const fe p_minus_2 = {{
    0xFFFFFFFFFFFFFFFDULL,
    0xFFFFFFFFFFFFFFFFULL,
    0xFFFFFFFFFFFFFFFFULL,
    0xFFFFFFFFFFFFFFFFULL,
    0xFFFFFFFFFFFFFFFFULL,
    0xFFFFFFFFFFFFFFFFULL,
    0xFFFFFFFFFFFFFFFFULL,
    0xFFFFFFFFFFFFFFFFULL,
    0x00000000000001FFULL,
}};

static const fe n_minus_2 = {{
    0xBB6FB71E91386407ULL,
    0x3BB5C9B8899C47AEULL,
    0x7FCC0148F709A5D0ULL,
    0x51868783BF2F966BULL,
    0xFFFFFFFFFFFFFFFAULL,
    0xFFFFFFFFFFFFFFFFULL,
    0xFFFFFFFFFFFFFFFFULL,
    0xFFFFFFFFFFFFFFFFULL,
    0x00000000000001FFULL,
}};

/* -m^-1 mod 2^64 for the CIOS reduction. */
#define P_M0INV 0x0000000000000001ULL
#define N_M0INV 0x1D2F5CCD79A995C7ULL

/* All-ones when v is non-zero, zero otherwise. */
static u64 mask_nonzero(u64 v)
{
    return (u64)0 - ((v | ((u64)0 - v)) >> 63);
}

/* All-ones when a is zero, for use as a selection mask. */
static u64 mask_zero(const fe *a)
{
    u64 acc = 0;

    for (int i = 0; i < LIMBS; i++) {
        acc |= a->l[i];
    }
    return ~mask_nonzero(acc);
}

static int fe_is_zero(const fe *a)
{
    return (int)(mask_zero(a) & 1);
}

static void fe_copy(fe *r, const fe *a)
{
    for (int i = 0; i < LIMBS; i++) {
        r->l[i] = a->l[i];
    }
}

/* mask all-ones takes a, mask zero takes b. */
static void fe_select(fe *r, const fe *a, const fe *b, u64 mask)
{
    for (int i = 0; i < LIMBS; i++) {
        r->l[i] = (a->l[i] & mask) | (b->l[i] & ~mask);
    }
}

static void fe_cswap(fe *a, fe *b, u64 mask)
{
    for (int i = 0; i < LIMBS; i++) {
        u64 t = mask & (a->l[i] ^ b->l[i]);

        a->l[i] ^= t;
        b->l[i] ^= t;
    }
}

/* r = a * b * R^-1 mod m: the CIOS method, one pass, fixed trip counts. */
static void mont_mul(fe *r, const fe *a, const fe *b, const fe *m, u64 m0inv)
{
    u64 t[LIMBS + 2];

    memset(t, 0, sizeof(t));

    for (int i = 0; i < LIMBS; i++) {
        u128 c = 0;

        for (int j = 0; j < LIMBS; j++) {
            u128 s = (u128)a->l[j] * b->l[i] + t[j] + c;

            t[j] = (u64)s;
            c = s >> 64;
        }

        u128 s = (u128)t[LIMBS] + c;

        t[LIMBS] = (u64)s;
        t[LIMBS + 1] = (u64)(s >> 64);

        u64 mi = t[0] * m0inv;

        c = ((u128)mi * m->l[0] + t[0]) >> 64;
        for (int j = 1; j < LIMBS; j++) {
            u128 s2 = (u128)mi * m->l[j] + t[j] + c;

            t[j - 1] = (u64)s2;
            c = s2 >> 64;
        }
        s = (u128)t[LIMBS] + c;
        t[LIMBS - 1] = (u64)s;
        t[LIMBS] = t[LIMBS + 1] + (u64)(s >> 64);
    }

    /*
     * t[0..LIMBS] is below 2m. Subtract m once and keep the difference when
     * there was no borrow, or when the top limb is set: a value above R is
     * brought back below m by that same subtraction.
     */
    u64 d[LIMBS];
    u64 borrow = 0;

    for (int i = 0; i < LIMBS; i++) {
        u128 s = (u128)t[i] - m->l[i] - borrow;

        d[i] = (u64)s;
        borrow = (u64)((s >> 64) & 1);
    }

    u64 take = mask_nonzero(t[LIMBS] | (borrow ^ 1));

    for (int i = 0; i < LIMBS; i++) {
        r->l[i] = (d[i] & take) | (t[i] & ~take);
    }
}

/* r = a + b mod m for a, b < m. */
static void mod_add(fe *r, const fe *a, const fe *b, const fe *m)
{
    u64 s[LIMBS];
    u64 carry = 0;

    for (int i = 0; i < LIMBS; i++) {
        u128 t = (u128)a->l[i] + b->l[i] + carry;

        s[i] = (u64)t;
        carry = (u64)(t >> 64);
    }

    u64 d[LIMBS];
    u64 borrow = 0;

    for (int i = 0; i < LIMBS; i++) {
        u128 t = (u128)s[i] - m->l[i] - borrow;

        d[i] = (u64)t;
        borrow = (u64)((t >> 64) & 1);
    }

    u64 take = mask_nonzero(carry | (borrow ^ 1));

    for (int i = 0; i < LIMBS; i++) {
        r->l[i] = (d[i] & take) | (s[i] & ~take);
    }
}

/* r = a - b mod m for a, b < m. */
static void mod_sub(fe *r, const fe *a, const fe *b, const fe *m)
{
    u64 s[LIMBS];
    u64 borrow = 0;

    for (int i = 0; i < LIMBS; i++) {
        u128 t = (u128)a->l[i] - b->l[i] - borrow;

        s[i] = (u64)t;
        borrow = (u64)((t >> 64) & 1);
    }

    u64 mask = (u64)0 - borrow;
    u64 carry = 0;

    for (int i = 0; i < LIMBS; i++) {
        u128 t = (u128)s[i] + (m->l[i] & mask) + carry;

        r->l[i] = (u64)t;
        carry = (u64)(t >> 64);
    }
}

/* r = a^e in the Montgomery domain. The exponent is a public constant. */
static void mod_pow(fe *r, const fe *a, const fe *e, const fe *m, u64 m0inv)
{
    fe acc;

    fe_copy(&acc, a);
    for (int i = 521 - 2; i >= 0; i--) {
        mont_mul(&acc, &acc, &acc, m, m0inv);
        if (((e->l[i >> 6] >> (i & 63)) & 1) != 0) {
            mont_mul(&acc, &acc, a, m, m0inv);
        }
    }
    fe_copy(r, &acc);
}

static void fe_mul(fe *r, const fe *a, const fe *b)
{
    mont_mul(r, a, b, &p_mod, P_M0INV);
}

static void fe_sqr(fe *r, const fe *a)
{
    mont_mul(r, a, a, &p_mod, P_M0INV);
}

static void fe_add(fe *r, const fe *a, const fe *b)
{
    mod_add(r, a, b, &p_mod);
}

static void fe_sub(fe *r, const fe *a, const fe *b)
{
    mod_sub(r, a, b, &p_mod);
}

static void fe_double(fe *r, const fe *a)
{
    mod_add(r, a, a, &p_mod);
}

static void fe_triple(fe *r, const fe *a)
{
    fe d;

    fe_double(&d, a);
    mod_add(r, &d, a, &p_mod);
}

static void fe_to_mont(fe *r, const fe *a)
{
    mont_mul(r, a, &rr_p, &p_mod, P_M0INV);
}

static void fe_from_mont(fe *r, const fe *a)
{
    static const fe one = {{1}};

    mont_mul(r, a, &one, &p_mod, P_M0INV);
}

static void fe_inv(fe *r, const fe *a)
{
    mod_pow(r, a, &p_minus_2, &p_mod, P_M0INV);
}

static void sc_mul(fe *r, const fe *a, const fe *b)
{
    mont_mul(r, a, b, &n_mod, N_M0INV);
}

static void sc_add(fe *r, const fe *a, const fe *b)
{
    mod_add(r, a, b, &n_mod);
}

static void sc_to_mont(fe *r, const fe *a)
{
    mont_mul(r, a, &rr_n, &n_mod, N_M0INV);
}

static void sc_from_mont(fe *r, const fe *a)
{
    static const fe one = {{1}};

    mont_mul(r, a, &one, &n_mod, N_M0INV);
}

/* r = a^-1 mod n for 0 < a < n, by Fermat: a^(n-2). */
static void sc_inv(fe *r, const fe *a)
{
    fe am, rm;

    sc_to_mont(&am, a);
    mod_pow(&rm, &am, &n_minus_2, &n_mod, N_M0INV);
    sc_from_mont(r, &rm);
    cc_clear(sizeof(am), &am);
    cc_clear(sizeof(rm), &rm);
}

/* 1 when a >= b. */
static int limbs_ge(const fe *a, const fe *b)
{
    u64 borrow = 0;

    for (int i = 0; i < LIMBS; i++) {
        u128 t = (u128)a->l[i] - b->l[i] - borrow;

        borrow = (u64)((t >> 64) & 1);
    }
    return (int)(borrow ^ 1);
}

/* Big-endian nbytes in, little-endian limbs out; nbytes <= LIMBS * 8. */
static void bytes_to_fe(fe *r, const unsigned char *in, size_t nbytes)
{
    memset(r, 0, sizeof(*r));
    for (size_t i = 0; i < nbytes; i++) {
        size_t pos = nbytes - 1 - i;

        r->l[pos / 8] |= (u64)in[i] << ((pos % 8) * 8);
    }
}

/* Big-endian nbytes out; nbytes <= LIMBS * 8. */
static void fe_to_bytes(unsigned char *out, size_t nbytes, const fe *a)
{
    for (size_t i = 0; i < nbytes; i++) {
        size_t pos = nbytes - 1 - i;

        out[i] = (unsigned char)(a->l[pos / 8] >> ((pos % 8) * 8));
    }
}

/* Jacobian point: (X : Y : Z) is (X/Z^2, Y/Z^3), and Z = 0 is infinity. */
typedef struct {
    fe x, y, z;
} pj;

static void pj_set_infinity(pj *r)
{
    memset(r, 0, sizeof(*r));
}

static int pj_is_infinity(const pj *a)
{
    return (int)fe_is_zero(&a->z);
}

static void pj_mont_one(fe *r)
{
    static const fe one = {{1}};

    fe_to_mont(r, &one);
}

/* Doubling for a = -3: delta = Z^2, gamma = Y^2, beta = X gamma,
 * alpha = 3 (X - delta)(X + delta). */
static void pj_double(pj *r, const pj *a)
{
    fe delta, gamma, beta, alpha, t, u, x3, y3, z3, b2, b4, b8, g2, g4;

    fe_sqr(&delta, &a->z);
    fe_sqr(&gamma, &a->y);
    fe_mul(&beta, &a->x, &gamma);
    fe_sub(&t, &a->x, &delta);
    fe_add(&u, &a->x, &delta);
    fe_mul(&alpha, &t, &u);
    fe_triple(&alpha, &alpha);

    fe_double(&b2, &beta);
    fe_double(&b4, &b2);
    fe_double(&b8, &b4);
    fe_sqr(&x3, &alpha);
    fe_sub(&x3, &x3, &b8);

    fe_add(&t, &a->y, &a->z);
    fe_sqr(&z3, &t);
    fe_sub(&z3, &z3, &gamma);
    fe_sub(&z3, &z3, &delta);

    fe_sqr(&g2, &gamma);
    fe_double(&g4, &g2);
    fe_double(&g4, &g4);
    fe_double(&g4, &g4);
    fe_sub(&t, &b4, &x3);
    fe_mul(&t, &alpha, &t);
    fe_sub(&y3, &t, &g4);

    fe_copy(&r->x, &x3);
    fe_copy(&r->y, &y3);
    fe_copy(&r->z, &z3);
}

/* General addition (add-2007-bl), correct when P != Q and when P = -Q. */
static void pj_add_general(pj *r, const pj *a, const pj *b)
{
    fe z1z1, z2z2, u1, u2, s1, s2, h, i, j, rr, v, t, x3, y3, z3;

    fe_sqr(&z1z1, &a->z);
    fe_sqr(&z2z2, &b->z);
    fe_mul(&u1, &a->x, &z2z2);
    fe_mul(&u2, &b->x, &z1z1);
    fe_mul(&s1, &a->y, &b->z);
    fe_mul(&s1, &s1, &z2z2);
    fe_mul(&s2, &b->y, &a->z);
    fe_mul(&s2, &s2, &z1z1);

    fe_sub(&h, &u2, &u1);
    fe_double(&t, &h);
    fe_sqr(&i, &t);
    fe_mul(&j, &h, &i);
    fe_sub(&rr, &s2, &s1);
    fe_double(&rr, &rr);
    fe_mul(&v, &u1, &i);

    fe_sqr(&x3, &rr);
    fe_sub(&x3, &x3, &j);
    fe_double(&t, &v);
    fe_sub(&x3, &x3, &t);

    fe_sub(&t, &v, &x3);
    fe_mul(&t, &rr, &t);
    fe_mul(&s1, &s1, &j);
    fe_double(&s1, &s1);
    fe_sub(&y3, &t, &s1);

    fe_add(&t, &a->z, &b->z);
    fe_sqr(&z3, &t);
    fe_sub(&z3, &z3, &z1z1);
    fe_sub(&z3, &z3, &z2z2);
    fe_mul(&z3, &z3, &h);

    fe_copy(&r->x, &x3);
    fe_copy(&r->y, &y3);
    fe_copy(&r->z, &z3);
}

/* 1 when a and b are the same affine point. */
static u64 pj_equal(const pj *a, const pj *b)
{
    fe z1z1, z2z2, u1, u2, s1, s2, t;
    u64 eq;

    fe_sqr(&z1z1, &a->z);
    fe_sqr(&z2z2, &b->z);
    fe_mul(&u1, &a->x, &z2z2);
    fe_mul(&u2, &b->x, &z1z1);
    fe_mul(&s1, &a->y, &b->z);
    fe_mul(&s1, &s1, &z2z2);
    fe_mul(&s2, &b->y, &a->z);
    fe_mul(&s2, &s2, &z1z1);

    fe_sub(&t, &u1, &u2);
    eq = mask_zero(&t);
    fe_sub(&t, &s1, &s2);
    eq &= mask_zero(&t);
    return eq;
}

/*
 * r = a + b with every exceptional case handled by selection: the general
 * addition wins when the points differ, the doubling when they do not, and an
 * infinity operand hands the result to the other point.
 */
static void pj_add(pj *r, const pj *a, const pj *b)
{
    pj sum, dbl;
    u64 eq, inf_a, inf_b;

    pj_add_general(&sum, a, b);
    pj_double(&dbl, a);
    eq = pj_equal(a, b);
    inf_a = mask_zero(&a->z);
    inf_b = mask_zero(&b->z);

    fe_select(&sum.x, &dbl.x, &sum.x, eq);
    fe_select(&sum.y, &dbl.y, &sum.y, eq);
    fe_select(&sum.z, &dbl.z, &sum.z, eq);

    fe_select(&sum.x, &b->x, &sum.x, inf_a);
    fe_select(&sum.y, &b->y, &sum.y, inf_a);
    fe_select(&sum.z, &b->z, &sum.z, inf_a);

    fe_select(&sum.x, &a->x, &sum.x, inf_b);
    fe_select(&sum.y, &a->y, &sum.y, inf_b);
    fe_select(&sum.z, &a->z, &sum.z, inf_b);

    *r = sum;
}

static void pj_cswap(pj *a, pj *b, u64 mask)
{
    fe_cswap(&a->x, &b->x, mask);
    fe_cswap(&a->y, &b->y, mask);
    fe_cswap(&a->z, &b->z, mask);
}

/* r = [k] p over a fixed 576-step ladder, most significant bit first. */
static void p521_ladder(pj *r, const fe *k, const pj *p)
{
    pj r0, r1;

    pj_set_infinity(&r0);
    r1 = *p;

    for (int i = 576 - 1; i >= 0; i--) {
        u64 bit = (u64)0 - ((k->l[i >> 6] >> (i & 63)) & 1);

        pj_cswap(&r0, &r1, bit);
        pj_add(&r1, &r0, &r1);
        pj_double(&r0, &r0);
        pj_cswap(&r0, &r1, bit);
    }

    *r = r0;
    cc_clear(sizeof(r0), &r0);
    cc_clear(sizeof(r1), &r1);
}

static void pj_base(pj *g)
{
    fe one;

    pj_mont_one(&one);
    fe_to_mont(&g->x, &gen_x);
    fe_to_mont(&g->y, &gen_y);
    fe_copy(&g->z, &one);
}

/* Affine coordinates of a finite point, in the Montgomery domain. */
static void pj_affine(fe *x, fe *y, const pj *a)
{
    fe zi, zi2, zi3;

    fe_inv(&zi, &a->z);
    fe_sqr(&zi2, &zi);
    fe_mul(&zi3, &zi2, &zi);
    fe_mul(x, &a->x, &zi2);
    fe_mul(y, &a->y, &zi3);
    cc_clear(sizeof(zi), &zi);
}

/* Decodes X || Y into a point, rejecting a coordinate >= p or an off-curve pair. */
static int pub_decode(pj *q, const unsigned char pub[CCP521_PUBKEY_BYTES])
{
    fe x, y, lhs, rhs, t, u, bm;

    bytes_to_fe(&x, pub, CCP521_COORD_BYTES);
    bytes_to_fe(&y, pub + CCP521_COORD_BYTES, CCP521_COORD_BYTES);
    if (limbs_ge(&x, &p_mod) != 0 || limbs_ge(&y, &p_mod) != 0) {
        return -1;
    }

    fe_to_mont(&q->x, &x);
    fe_to_mont(&q->y, &y);
    pj_mont_one(&q->z);

    /* y^2 == x^3 - 3x + b */
    fe_sqr(&lhs, &q->y);
    fe_sqr(&t, &q->x);
    fe_mul(&rhs, &t, &q->x);
    fe_triple(&u, &q->x);
    fe_sub(&rhs, &rhs, &u);
    fe_to_mont(&bm, &curve_b);
    fe_add(&rhs, &rhs, &bm);

    fe_sub(&t, &lhs, &rhs);
    if (fe_is_zero(&t) == 0) {
        return -1;
    }
    return 0;
}

/*
 * h mod n for a 64-byte big-endian hash: h < 2^512 < n, so the
 * conditional subtraction leaves it unchanged.
 */
static void hash_to_scalar(fe *r, const unsigned char h[CCP521_HASH_BYTES])
{
    fe t;

    bytes_to_fe(&t, h, CCP521_HASH_BYTES);
    mod_sub(r, &t, &n_mod, &n_mod);
}

static void hmac_hash(unsigned char *out, const unsigned char *key, size_t key_len,
                      const unsigned char *data, size_t data_len)
{
    const struct ccdigest_info *di = ccsha512_di();

    cchmac(di, key_len, key, data_len, data, out);
}

/*
 * RFC 6979 section 3.2: the deterministic nonce for key d and hash h. The
 * digest is 64 bytes and qlen is 521 bits, so T is accumulated until it
 * holds qlen bits and bits2int keeps the leftmost qlen of them.
 */
static void rfc6979_nonce(fe *k, const fe *d, const fe *h)
{
    unsigned char v[64], kk[64], buf[64 + 1 + 2 * CCP521_SCALAR_BYTES];
    unsigned char t[2 * 64 + 1];
    unsigned char dx[CCP521_SCALAR_BYTES], hx[CCP521_SCALAR_BYTES];

    fe_to_bytes(dx, CCP521_SCALAR_BYTES, d);
    fe_to_bytes(hx, CCP521_SCALAR_BYTES, h);

    memset(v, 0x01, sizeof(v));
    memset(kk, 0x00, sizeof(kk));

    for (int round = 0; round < 2; round++) {
        size_t n = 0;

        memcpy(buf + n, v, 64);
        n += 64;
        buf[n] = (unsigned char)(round == 0 ? 0x00 : 0x01);
        n += 1;
        memcpy(buf + n, dx, CCP521_SCALAR_BYTES);
        n += CCP521_SCALAR_BYTES;
        memcpy(buf + n, hx, CCP521_SCALAR_BYTES);
        n += CCP521_SCALAR_BYTES;

        hmac_hash(kk, kk, sizeof(kk), buf, n);
        hmac_hash(v, kk, sizeof(kk), v, sizeof(v));
    }

    for (int tries = 0; tries < 64; tries++) {
        size_t tlen = 0;
        size_t shift;

        memset(t, 0, sizeof(t));
        while (tlen < 521) {
            hmac_hash(v, kk, sizeof(kk), v, sizeof(v));
            memcpy(t + tlen / 8, v, 64);
            tlen += 64 * 8;
        }

        /* k = bits2int(T): the leftmost 521 bits, as a scalar-sized integer. */
        shift = tlen - 521;
        memset(hx, 0, sizeof(hx));
        for (size_t b = 0; b < 521; b++) {
            size_t p = shift + b;
            unsigned char bit = (unsigned char)((t[(tlen / 8 - 1) - p / 8] >> (p % 8)) & 1);

            hx[CCP521_SCALAR_BYTES - 1 - b / 8] |= (unsigned char)(bit << (b % 8));
        }

        bytes_to_fe(k, hx, CCP521_SCALAR_BYTES);
        if (fe_is_zero(k) == 0 && limbs_ge(k, &n_mod) == 0) {
            break;
        }
        buf[0] = 0x00;
        memcpy(buf + 1, v, 64);
        hmac_hash(kk, kk, sizeof(kk), buf, 64 + 1);
        hmac_hash(v, kk, sizeof(kk), v, sizeof(v));
    }

    cc_clear(sizeof(v), v);
    cc_clear(sizeof(kk), kk);
    cc_clear(sizeof(buf), buf);
    cc_clear(sizeof(t), t);
    cc_clear(sizeof(dx), dx);
    cc_clear(sizeof(hx), hx);
}

int ccp521_keygen(unsigned char pub[CCP521_PUBKEY_BYTES], unsigned char priv[CCP521_KEY_BYTES],
                  const unsigned char random[CCP521_KEY_BYTES])
{
    fe d, x, y;
    pj g, q;

    if (pub == NULL || priv == NULL || random == NULL) {
        return -1;
    }

    /*
     * The input is exactly 66 bytes, up to 128 times n, so a fixed
     * number of conditional subtractions reduces it without a data-dependent
     * loop count.
     */
    bytes_to_fe(&d, random, CCP521_SCALAR_BYTES);
    for (int i = 0; i < 128; i++) {
        mod_sub(&d, &d, &n_mod, &n_mod);
    }
    if (fe_is_zero(&d) != 0) {
        d.l[0] = 1;
    }

    pj_base(&g);
    p521_ladder(&q, &d, &g);
    if (pj_is_infinity(&q) != 0) {
        return -1;
    }

    pj_affine(&x, &y, &q);
    fe_from_mont(&x, &x);
    fe_from_mont(&y, &y);
    fe_to_bytes(priv, CCP521_SCALAR_BYTES, &d);
    fe_to_bytes(pub, CCP521_COORD_BYTES, &x);
    fe_to_bytes(pub + CCP521_COORD_BYTES, CCP521_COORD_BYTES, &y);

    cc_clear(sizeof(d), &d);
    return 0;
}

int ccp521_ecdh(unsigned char out[CCP521_COORD_BYTES], const unsigned char pub[CCP521_PUBKEY_BYTES],
                const unsigned char priv[CCP521_KEY_BYTES])
{
    fe d, x, y;
    pj q, r;

    if (out == NULL || pub == NULL || priv == NULL) {
        return -1;
    }

    bytes_to_fe(&d, priv, CCP521_SCALAR_BYTES);
    if (fe_is_zero(&d) != 0 || limbs_ge(&d, &n_mod) != 0) {
        return -1;
    }
    if (pub_decode(&q, pub) != 0) {
        return -1;
    }

    p521_ladder(&r, &d, &q);
    if (pj_is_infinity(&r) != 0) {
        return -1;
    }

    pj_affine(&x, &y, &r);
    fe_from_mont(&x, &x);
    fe_to_bytes(out, CCP521_COORD_BYTES, &x);

    cc_clear(sizeof(d), &d);
    cc_clear(sizeof(x), &x);
    cc_clear(sizeof(y), &y);
    return 0;
}

int ccp521_ecdsa_sign(unsigned char r[CCP521_SCALAR_BYTES], unsigned char s[CCP521_SCALAR_BYTES],
                      const unsigned char msg_hash[CCP521_HASH_BYTES],
                      const unsigned char priv[CCP521_KEY_BYTES])
{
    fe d, h, k, rp, sp, t, kinv, dm, hm, rm, tm, x, y;
    pj base, R;

    if (r == NULL || s == NULL || msg_hash == NULL || priv == NULL) {
        return -1;
    }

    bytes_to_fe(&d, priv, CCP521_SCALAR_BYTES);
    if (fe_is_zero(&d) != 0 || limbs_ge(&d, &n_mod) != 0) {
        return -1;
    }
    hash_to_scalar(&h, msg_hash);
    rfc6979_nonce(&k, &d, &h);

    pj_base(&base);
    p521_ladder(&R, &k, &base);
    if (pj_is_infinity(&R) != 0) {
        return -1;
    }

    pj_affine(&x, &y, &R);
    fe_from_mont(&x, &x);
    mod_sub(&rp, &x, &n_mod, &n_mod);
    if (fe_is_zero(&rp) != 0) {
        return -1;
    }

    /* s = k^-1 (h + r d) mod n, all of it in the Montgomery domain. */
    sc_to_mont(&dm, &d);
    sc_to_mont(&hm, &h);
    sc_to_mont(&rm, &rp);
    sc_to_mont(&tm, &k);

    sc_mul(&t, &rm, &dm);
    sc_add(&t, &t, &hm);
    mod_pow(&kinv, &tm, &n_minus_2, &n_mod, N_M0INV);
    sc_mul(&sp, &kinv, &t);
    sc_from_mont(&sp, &sp);
    if (fe_is_zero(&sp) != 0) {
        return -1;
    }

    fe_to_bytes(r, CCP521_SCALAR_BYTES, &rp);
    fe_to_bytes(s, CCP521_SCALAR_BYTES, &sp);

    cc_clear(sizeof(d), &d);
    cc_clear(sizeof(k), &k);
    cc_clear(sizeof(kinv), &kinv);
    cc_clear(sizeof(dm), &dm);
    cc_clear(sizeof(hm), &hm);
    cc_clear(sizeof(rm), &rm);
    cc_clear(sizeof(tm), &tm);
    return 0;
}

int ccp521_ecdsa_verify(const unsigned char r[CCP521_SCALAR_BYTES],
                        const unsigned char s[CCP521_SCALAR_BYTES],
                        const unsigned char msg_hash[CCP521_HASH_BYTES],
                        const unsigned char pub[CCP521_PUBKEY_BYTES])
{
    fe rp, sp, h, w, u1m, u2m, u1, u2, x, y, hm, wm, t;
    pj q, base, a, b, sum;

    if (r == NULL || s == NULL || msg_hash == NULL || pub == NULL) {
        return -1;
    }

    bytes_to_fe(&rp, r, CCP521_SCALAR_BYTES);
    bytes_to_fe(&sp, s, CCP521_SCALAR_BYTES);
    if (fe_is_zero(&rp) != 0 || limbs_ge(&rp, &n_mod) != 0) {
        return -1;
    }
    if (fe_is_zero(&sp) != 0 || limbs_ge(&sp, &n_mod) != 0) {
        return -1;
    }
    if (pub_decode(&q, pub) != 0) {
        return -1;
    }
    hash_to_scalar(&h, msg_hash);

    sc_inv(&w, &sp);
    sc_to_mont(&hm, &h);
    sc_to_mont(&wm, &w);
    sc_mul(&u1m, &hm, &wm);
    sc_from_mont(&u1, &u1m);
    sc_to_mont(&t, &rp);
    sc_mul(&u2m, &t, &wm);
    sc_from_mont(&u2, &u2m);

    pj_base(&base);
    p521_ladder(&a, &u1, &base);
    p521_ladder(&b, &u2, &q);
    pj_add(&sum, &a, &b);
    if (pj_is_infinity(&sum) != 0) {
        return -1;
    }

    pj_affine(&x, &y, &sum);
    fe_from_mont(&x, &x);
    mod_sub(&x, &x, &n_mod, &n_mod);

    fe_sub(&t, &x, &rp);
    return (fe_is_zero(&t) != 0) ? 0 : -1;
}
