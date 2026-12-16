/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The ravynOS Authors */

/*
 * ML-KEM (FIPS 203), all three parameter sets, written from the standard's
 * algorithms:
 *
 *   Algorithm 4/5   ByteEncode_d / ByteDecode_d
 *   Algorithm 6     SampleNTT (rejection sampling from the XOF stream)
 *   Algorithm 7     SamplePolyCBD_eta
 *   Algorithm 8     NTT^{-1}
 *   Algorithm 9     NTT
 *   Algorithm 10    MultiplyNTTs
 *   Algorithm 11    BaseCaseMultiply
 *   Algorithm 12    Compress_d
 *   Algorithm 13    Decompress_d
 *   Algorithm 14    K-PKE.KeyGen, 15 Encrypt, 16 Decrypt
 *   Algorithm 19    ML-KEM.KeyGen, 20 Encaps, 21 Decaps
 *
 * Coefficients are held in [0, q) as int16_t: q is 3329, so a normalised
 * coefficient always fits, and the arithmetic below reduces after every
 * multiply. The polynomial multiplications in the NTT domain are the plain
 * integer products of the standard; no Montgomery form is used, which keeps the
 * zeta table trivially checkable (it is generated from 17 as the standard
 * defines, not transcribed).
 *
 * The one place this differs from a straight reading of the standard is that
 * the matrix A is never stored: a row is generated, multiplied into the
 * accumulator and dropped, so peak stack is a few polynomials rather than k^2
 * of them (a kernel stack cannot carry 16 KiB of matrix).
 */

#include <corecrypto/ccmlkem.h>

#include <corecrypto/ccmem.h>
#include <corecrypto/ccsha3.h>

#define MLK_N 256
#define MLK_Q 3329

/* FIPS 203 Table 2: k, eta1, eta2, du, dv. */
struct mlk_params {
    unsigned k;
    unsigned eta1;
    unsigned eta2;
    unsigned du;
    unsigned dv;
    size_t pk_nbytes;
    size_t sk_nbytes;
    size_t ct_nbytes;
};

static const struct mlk_params mlk_table[3] = {
    /* 512 */ {2, 3, 2, 10, 4, 800, 1632, 768},
    /* 768 */ {3, 2, 2, 10, 4, 1184, 2400, 1088},
    /* 1024 */ {4, 2, 2, 11, 5, 1568, 3168, 1568},
};

static const struct mlk_params *mlk_get(enum ccmlkem_param param)
{
    unsigned i = (unsigned)param;

    if (i >= sizeof(mlk_table) / sizeof(mlk_table[0])) {
        return 0;
    }
    return &mlk_table[i];
}

size_t ccmlkem_pk_nbytes(enum ccmlkem_param param)
{
    const struct mlk_params *p = mlk_get(param);

    return p ? p->pk_nbytes : 0;
}

size_t ccmlkem_sk_nbytes(enum ccmlkem_param param)
{
    const struct mlk_params *p = mlk_get(param);

    return p ? p->sk_nbytes : 0;
}

size_t ccmlkem_ct_nbytes(enum ccmlkem_param param)
{
    const struct mlk_params *p = mlk_get(param);

    return p ? p->ct_nbytes : 0;
}

/* ---- arithmetic in Z_q -------------------------------------------------- */

static int16_t mlk_norm(int32_t a)
{
    a %= MLK_Q;
    if (a < 0) {
        a += MLK_Q;
    }
    return (int16_t)a;
}

static int16_t mlk_add(int32_t a, int32_t b)
{
    return mlk_norm(a + b);
}

static int16_t mlk_sub(int32_t a, int32_t b)
{
    return mlk_norm(a - b);
}

static int16_t mlk_mul(int32_t a, int32_t b)
{
    return mlk_norm(a * b);
}

/* ---- the zeta tables, generated from 17 as FIPS 203 section 4.3 defines ---- */

/*
 * BitRev7 reverses seven bits, so BitRev7(i) is the index of the i-th root of
 * unity the NTT uses. pow17[e] = 17^e mod q for e < 256, which covers both
 * zeta = 17^BitRev7(i) and the base-case multipliers 17^(2*BitRev7(i)+1).
 */
static unsigned mlk_bitrev7(unsigned i)
{
    unsigned r = 0;
    unsigned b;

    for (b = 0; b < 7; b++) {
        r |= ((i >> b) & 1u) << (6 - b);
    }
    return r;
}

static void mlk_powers17(int16_t pow17[256])
{
    int32_t acc = 1;
    unsigned e;

    for (e = 0; e < 256; e++) {
        pow17[e] = (int16_t)acc;
        acc = mlk_mul(acc, 17);
    }
}

/* ---- NTT, Algorithms 8 to 11 -------------------------------------------- */

static void mlk_ntt(int16_t f[MLK_N], const int16_t pow17[256])
{
    unsigned i = 1;
    unsigned len;

    for (len = 128; len >= 2; len >>= 1) {
        unsigned start;

        for (start = 0; start < MLK_N; start += 2 * len) {
            int16_t zeta = pow17[mlk_bitrev7(i)];
            unsigned j;

            i++;
            for (j = start; j < start + len; j++) {
                int16_t t = mlk_mul(zeta, f[j + len]);

                f[j + len] = mlk_sub(f[j], t);
                f[j] = mlk_add(f[j], t);
            }
        }
    }
}

static void mlk_invntt(int16_t f[MLK_N], const int16_t pow17[256])
{
    int i = 127;
    unsigned len;

    for (len = 2; len <= 128; len <<= 1) {
        unsigned start;

        for (start = 0; start < MLK_N; start += 2 * len) {
            int16_t zeta = pow17[mlk_bitrev7((unsigned)i)];
            unsigned j;

            i--;
            for (j = start; j < start + len; j++) {
                int16_t t = f[j];

                f[j] = mlk_add(t, f[j + len]);
                f[j + len] = mlk_mul(zeta, mlk_sub(f[j + len], t));
            }
        }
    }
    /* 3303 is 128^-1 mod q, which the standard applies after the butterflies. */
    for (i = 0; i < MLK_N; i++) {
        f[i] = mlk_mul(f[i], 3303);
    }
}

static void mlk_mulntt(int16_t h[MLK_N], const int16_t f[MLK_N], const int16_t g[MLK_N],
                       const int16_t pow17[256])
{
    unsigned i;

    for (i = 0; i < 128; i++) {
        int16_t gamma = pow17[2 * mlk_bitrev7(i) + 1];
        int16_t a0 = f[2 * i];
        int16_t a1 = f[2 * i + 1];
        int16_t b0 = g[2 * i];
        int16_t b1 = g[2 * i + 1];

        /* BaseCaseMultiply (Algorithm 11). */
        h[2 * i] = mlk_add(mlk_mul(a0, b0), mlk_mul(mlk_mul(a1, b1), gamma));
        h[2 * i + 1] = mlk_add(mlk_mul(a0, b1), mlk_mul(a1, b0));
    }
}

/* ---- encoding, Algorithms 4 and 5, and Compress/Decompress 12 and 13 ----- */

static void mlk_byte_encode(uint8_t *out, const int16_t f[MLK_N], unsigned d)
{
    uint32_t acc = 0;
    unsigned bits = 0;
    size_t o = 0;
    unsigned i;

    for (i = 0; i < MLK_N; i++) {
        acc |= ((uint32_t)f[i] & ((1u << d) - 1u)) << bits;
        bits += d;
        while (bits >= 8) {
            out[o++] = (uint8_t)(acc & 0xffu);
            acc >>= 8;
            bits -= 8;
        }
    }
    if (bits != 0) {
        out[o] = (uint8_t)(acc & 0xffu);
    }
}

static void mlk_byte_decode(int16_t f[MLK_N], const uint8_t *in, unsigned d)
{
    uint32_t acc = 0;
    unsigned bits = 0;
    size_t o = 0;
    unsigned i;

    for (i = 0; i < MLK_N; i++) {
        while (bits < d) {
            acc |= (uint32_t)in[o++] << bits;
            bits += 8;
        }
        f[i] = (int16_t)(acc & ((1u << d) - 1u));
        acc >>= d;
        bits -= d;
    }
}

/*
 * Compress_d(x) = round(2^d / q * x) mod 2^d, done in integers so the rounding
 * is the standard's: (x << d) + q/2 over q, the reference's arithmetic. q is
 * odd, so q/2 is the floor.
 */
static int16_t mlk_compress(int32_t x, unsigned d)
{
    uint32_t v = (((uint32_t)mlk_norm(x) << d) + (uint32_t)(MLK_Q / 2)) / (uint32_t)MLK_Q;

    return (int16_t)(v & ((1u << d) - 1u));
}

static int16_t mlk_decompress(int32_t y, unsigned d)
{
    uint32_t v = ((uint32_t)y * (uint32_t)MLK_Q + (1u << (d - 1))) >> d;

    return mlk_norm((int32_t)v);
}

/* ---- sampling, Algorithms 6 and 7 --------------------------------------- */

/*
 * PRF_eta(s, b) = SHAKE256(s || b, 64 * eta): the single-byte counter is the
 * domain, exactly as the standard writes it.
 */
static void mlk_prf(uint8_t *out, size_t outlen, const uint8_t s[32], uint8_t b)
{
    struct ccsha3_ctx ctx;

    ccshake256_init(&ctx);
    ccshake_update(&ctx, 32, s);
    ccshake_update(&ctx, 1, &b);
    ccshake_final(&ctx);
    ccshake_squeeze(&ctx, outlen, out);
}

/* SamplePolyCBD_eta: the difference of the two eta-bit halves of each 2*eta
 * bits of B, bits taken little-endian within each byte. */
static void mlk_cbd(int16_t f[MLK_N], const uint8_t *b, unsigned eta)
{
    unsigned i;

    for (i = 0; i < MLK_N; i++) {
        int32_t x = 0;
        int32_t y = 0;
        unsigned j;

        for (j = 0; j < eta; j++) {
            size_t bit = 2 * (size_t)i * eta + j;

            x += (int32_t)((b[bit >> 3] >> (bit & 7u)) & 1u);
        }
        for (j = 0; j < eta; j++) {
            size_t bit = 2 * (size_t)i * eta + eta + j;

            y += (int32_t)((b[bit >> 3] >> (bit & 7u)) & 1u);
        }
        f[i] = mlk_norm(x - y);
    }
}

/*
 * SampleNTT (Algorithm 6): read three bytes at a time from the SHAKE128 stream
 * and keep the two 12-bit halves that are below q. The XOF stream is squeezed a
 * rate block at a time so one call does not cost 256 squeezes.
 */
static void mlk_uniform(int16_t a[MLK_N], const uint8_t rho[32], uint8_t x, uint8_t y)
{
    struct ccsha3_ctx ctx;
    uint8_t buf[CCSHA3_MAX_RATE];
    size_t have = 0;
    size_t used = 0;
    unsigned j = 0;

    ccshake128_init(&ctx);
    ccshake_update(&ctx, 32, rho);
    ccshake_update(&ctx, 1, &x);
    ccshake_update(&ctx, 1, &y);
    ccshake_final(&ctx);

    while (j < MLK_N) {
        unsigned d1, d2;

        if (have - used < 3) {
            if (used != 0) {
                memmove(buf, buf + used, have - used);
                have -= used;
                used = 0;
            }
            ccshake_squeeze(&ctx, sizeof(buf) - have, buf + have);
            have = sizeof(buf);
        }
        d1 = (unsigned)buf[used] + 256u * ((unsigned)buf[used + 1] & 0x0fu);
        d2 = ((unsigned)buf[used + 1] >> 4) + 16u * (unsigned)buf[used + 2];
        used += 3;
        if (d1 < MLK_Q) {
            a[j++] = (int16_t)d1;
        }
        if (d2 < MLK_Q && j < MLK_N) {
            a[j++] = (int16_t)d2;
        }
    }
}

/* ---- K-PKE, Algorithms 14 to 16 ----------------------------------------- */

/*
 * The shared body of key generation and encryption: A is generated a row at a
 * time. `transposed` selects Â[i][j] = SampleNTT(rho || j || i) or the
 * transpose Â^T[i][j] = SampleNTT(rho || i || j) (Algorithm 15 uses A^T).
 */
static void mlk_gen_row(int16_t row[MLK_N], const uint8_t rho[32], unsigned i, unsigned j,
                        int transposed)
{
    if (transposed) {
        mlk_uniform(row, rho, (uint8_t)i, (uint8_t)j);
    }
    else {
        mlk_uniform(row, rho, (uint8_t)j, (uint8_t)i);
    }
}

/* t_hat = A o s_hat + e_hat, one accumulator per row. */
static void mlk_matvec(int16_t out[4][MLK_N], const uint8_t rho[32], const int16_t s_hat[4][MLK_N],
                       const struct mlk_params *p, const int16_t pow17[256], int transposed)
{
    unsigned i;

    for (i = 0; i < p->k; i++) {
        int16_t row[MLK_N];
        int16_t prod[MLK_N];
        unsigned j;
        unsigned c;

        for (c = 0; c < MLK_N; c++) {
            out[i][c] = 0;
        }
        for (j = 0; j < p->k; j++) {
            mlk_gen_row(row, rho, i, j, transposed);
            mlk_mulntt(prod, row, s_hat[j], pow17);
            for (c = 0; c < MLK_N; c++) {
                out[i][c] = mlk_add(out[i][c], prod[c]);
            }
        }
    }
}

/* K-PKE.KeyGen (Algorithm 14). Writes ek (encapsulation key) and dk (PKE key). */
static void mlk_pke_keygen(const struct mlk_params *p, const uint8_t d[32], uint8_t *ek,
                           uint8_t *dk)
{
    uint8_t g[64];
    uint8_t dk_in[33];
    int16_t s[4][MLK_N];
    int16_t e[4][MLK_N];
    int16_t t[4][MLK_N];
    int16_t prf[64 * 3];
    int16_t pow17[256];
    unsigned i;
    unsigned c;
    uint8_t n = 0;

    mlk_powers17(pow17);

    memcpy(dk_in, d, 32);
    dk_in[32] = (uint8_t)p->k;
    ccsha3_digest(ccsha3_512_di(), sizeof(dk_in), dk_in, g);

    for (i = 0; i < p->k; i++) {
        mlk_prf((uint8_t *)prf, 64 * p->eta1, g + 32, n++);
        mlk_cbd(s[i], (const uint8_t *)prf, p->eta1);
    }
    for (i = 0; i < p->k; i++) {
        mlk_prf((uint8_t *)prf, 64 * p->eta1, g + 32, n++);
        mlk_cbd(e[i], (const uint8_t *)prf, p->eta1);
    }

    for (i = 0; i < p->k; i++) {
        mlk_ntt(s[i], pow17);
        mlk_ntt(e[i], pow17);
    }

    /* t_hat = A o s_hat + e_hat, in the NTT domain. */
    mlk_matvec(t, g, s, p, pow17, 0);
    for (i = 0; i < p->k; i++) {
        for (c = 0; c < MLK_N; c++) {
            t[i][c] = mlk_add(t[i][c], e[i][c]);
        }
        mlk_byte_encode(dk + i * 384, s[i], 12);
        mlk_byte_encode(ek + i * 384, t[i], 12);
    }
    memcpy(ek + p->k * 384, g, 32);
}

/* K-PKE.Encrypt (Algorithm 15): c1 = Compress_du(u), c2 = Compress_dv(v). */
static void mlk_pke_encrypt(const struct mlk_params *p, const uint8_t *ek, const uint8_t m[32],
                            const uint8_t r[32], uint8_t *ct)
{
    int16_t t_hat[4][MLK_N];
    int16_t y[4][MLK_N];
    int16_t u[4][MLK_N];
    int16_t v[MLK_N];
    int16_t mu[MLK_N];
    int16_t prf[64 * 3];
    int16_t tmp[MLK_N];
    int16_t pow17[256];
    const uint8_t *rho = ek + p->k * 384;
    uint8_t n = 0;
    unsigned i;
    unsigned c;

    mlk_powers17(pow17);

    for (i = 0; i < p->k; i++) {
        mlk_byte_decode(t_hat[i], ek + i * 384, 12);
    }
    for (i = 0; i < p->k; i++) {
        mlk_prf((uint8_t *)prf, 64 * p->eta1, r, n++);
        mlk_cbd(y[i], (const uint8_t *)prf, p->eta1);
        mlk_ntt(y[i], pow17);
    }

    /* u = NTT^-1(A^T o y_hat) + e1, e1 sampled in the same loop. */
    mlk_matvec(u, rho, y, p, pow17, 1);
    for (i = 0; i < p->k; i++) {
        mlk_prf((uint8_t *)prf, 64 * p->eta2, r, n++);
        mlk_cbd(tmp, (const uint8_t *)prf, p->eta2);
        mlk_invntt(u[i], pow17);
        for (c = 0; c < MLK_N; c++) {
            u[i][c] = mlk_add(u[i][c], tmp[c]);
        }
        /* The encoding reads d bits per coefficient: compress first. */
        for (c = 0; c < MLK_N; c++) {
            u[i][c] = mlk_compress(u[i][c], p->du);
        }
        mlk_byte_encode(ct + i * 32 * p->du, u[i], p->du);
    }

    /* v = NTT^-1(t_hat . y_hat) + e2 + Decompress_1(ByteDecode_1(m)). */
    for (c = 0; c < MLK_N; c++) {
        v[c] = 0;
    }
    for (i = 0; i < p->k; i++) {
        mlk_mulntt(tmp, t_hat[i], y[i], pow17);
        for (c = 0; c < MLK_N; c++) {
            v[c] = mlk_add(v[c], tmp[c]);
        }
    }
    mlk_invntt(v, pow17);

    for (i = 0; i < MLK_N; i++) {
        size_t bit = i; /* ByteDecode_1: one bit per coefficient */

        mu[i] = mlk_decompress((m[bit >> 3] >> (bit & 7u)) & 1u, 1);
    }
    mlk_prf((uint8_t *)prf, 64 * p->eta2, r, n++);
    mlk_cbd(tmp, (const uint8_t *)prf, p->eta2);
    for (c = 0; c < MLK_N; c++) {
        v[c] = mlk_add(mlk_add(v[c], tmp[c]), mu[c]);
        v[c] = mlk_compress(v[c], p->dv);
    }
    mlk_byte_encode(ct + p->k * 32 * p->du, v, p->dv);
}

/* K-PKE.Decrypt (Algorithm 16): m = ByteEncode_1(Compress_1(v - s_hat . u)). */
static void mlk_pke_decrypt(const struct mlk_params *p, const uint8_t *dk, const uint8_t *ct,
                            uint8_t m[32])
{
    int16_t s_hat[4][MLK_N];
    int16_t u[MLK_N];
    int16_t w[MLK_N];
    int16_t tmp[MLK_N];
    int16_t pow17[256];
    unsigned i;
    unsigned c;

    mlk_powers17(pow17);

    for (c = 0; c < MLK_N; c++) {
        w[c] = 0;
    }
    for (i = 0; i < p->k; i++) {
        mlk_byte_decode(s_hat[i], dk + i * 384, 12);
        mlk_byte_decode(u, ct + i * 32 * p->du, p->du);
        for (c = 0; c < MLK_N; c++) {
            u[c] = mlk_decompress(u[c], p->du);
        }
        mlk_ntt(u, pow17);
        mlk_mulntt(tmp, s_hat[i], u, pow17);
        for (c = 0; c < MLK_N; c++) {
            w[c] = mlk_add(w[c], tmp[c]);
        }
    }
    mlk_invntt(w, pow17);
    mlk_byte_decode(u, ct + p->k * 32 * p->du, p->dv);
    for (c = 0; c < MLK_N; c++) {
        u[c] = mlk_decompress(u[c], p->dv);
    }
    memset(m, 0, 32);
    for (c = 0; c < MLK_N; c++) {
        int16_t bit = mlk_compress(mlk_sub(u[c], w[c]), 1);

        if (bit != 0) {
            m[c >> 3] |= (uint8_t)(1u << (c & 7u));
        }
    }
}

/* ---- ML-KEM, Algorithms 19 to 21 ---------------------------------------- */

/*
 * mlk_h computes H(x) = SHA3-256(x), and mlk_g the pair (K, r) = G(x) =
 * SHA3-512(x), both split as the standard does.
 */
static void mlk_h(uint8_t out[32], size_t len, const void *in)
{
    ccsha3_digest(ccsha3_256_di(), len, in, out);
}

static void mlk_g(uint8_t out[64], size_t len, const void *in)
{
    ccsha3_digest(ccsha3_512_di(), len, in, out);
}

/* A mask that is all ones when the two sides differ, without a branch. */
static uint8_t mlk_ct_diff(const uint8_t *a, const uint8_t *b, size_t len)
{
    uint8_t acc = 0;
    size_t i;

    for (i = 0; i < len; i++) {
        acc |= (uint8_t)(a[i] ^ b[i]);
    }
    /* 0 -> 0x00, non-zero -> 0xff: the sign bit is set for any non-zero acc. */
    return (uint8_t)(0u - (((uint32_t)acc | (0u - (uint32_t)acc)) >> 31));
}

int ccmlkem_keygen(enum ccmlkem_param param, const uint8_t d[CCMLKEM_SEED_NBYTES],
                   const uint8_t z[CCMLKEM_SEED_NBYTES], uint8_t *pk, uint8_t *sk)
{
    const struct mlk_params *p = mlk_get(param);
    uint8_t *dk = sk;

    if (p == 0 || d == 0 || z == 0 || pk == 0 || sk == 0) {
        return -1;
    }
    /* dk = dk_PKE || ek || H(ek) || z */
    mlk_pke_keygen(p, d, dk + p->k * 384, dk);
    memcpy(pk, dk + p->k * 384, p->pk_nbytes);
    mlk_h(dk + p->k * 384 + p->pk_nbytes, p->pk_nbytes, dk + p->k * 384);
    memcpy(dk + p->k * 384 + p->pk_nbytes + 32, z, 32);
    return 0;
}

int ccmlkem_encaps(enum ccmlkem_param param, const uint8_t *pk, const uint8_t m[CCMLKEM_MSG_NBYTES],
                   uint8_t *ct, uint8_t ss[CCMLKEM_SS_NBYTES])
{
    const struct mlk_params *p = mlk_get(param);
    uint8_t buf[64];
    uint8_t kr[64];

    if (p == 0 || pk == 0 || m == 0 || ct == 0 || ss == 0) {
        return -1;
    }
    memcpy(buf, m, 32);
    mlk_h(buf + 32, p->pk_nbytes, pk);
    mlk_g(kr, sizeof(buf), buf);
    memcpy(ss, kr, 32);
    mlk_pke_encrypt(p, pk, m, kr + 32, ct);
    return 0;
}

int ccmlkem_decaps(enum ccmlkem_param param, const uint8_t *sk, const uint8_t *ct,
                   uint8_t ss[CCMLKEM_SS_NBYTES])
{
    const struct mlk_params *p = mlk_get(param);
    const uint8_t *dk;
    const uint8_t *ek;
    const uint8_t *h;
    const uint8_t *z;
    uint8_t buf[64];
    uint8_t kr[64];
    uint8_t ct2[1568];
    uint8_t kbar[32];
    uint8_t mask;
    size_t ctlen;
    size_t i;

    if (p == 0 || sk == 0 || ct == 0 || ss == 0) {
        return -1;
    }
    ctlen = p->ct_nbytes;
    dk = sk;
    ek = sk + p->k * 384;
    h = ek + p->pk_nbytes;
    z = h + 32;

    mlk_pke_decrypt(p, dk, ct, buf);
    memcpy(buf + 32, h, 32);
    mlk_g(kr, sizeof(buf), buf);

    /* c' = Encrypt(ek, m', r'); K_bar = J(z || c). */
    mlk_pke_encrypt(p, ek, buf, kr + 32, ct2);
    {
        struct ccsha3_ctx ctx;

        ccshake256_init(&ctx);
        ccshake_update(&ctx, 32, z);
        ccshake_update(&ctx, ctlen, ct);
        ccshake_final(&ctx);
        ccshake_squeeze(&ctx, 32, kbar);
    }

    /* K = K' when c == c', K_bar otherwise, selected without a branch. */
    mask = mlk_ct_diff(ct, ct2, ctlen);
    for (i = 0; i < 32; i++) {
        ss[i] = (uint8_t)((kr[i] & (uint8_t)~mask) | (kbar[i] & mask));
    }
    return 0;
}
