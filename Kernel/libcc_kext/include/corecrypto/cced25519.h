/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The ravynOS Authors */

/*
 * Ed25519 signatures (RFC 8032 section 5.1, PureEdDSA).
 *
 * A seed is 32 bytes; the public key and both halves of the signature are
 * 32 bytes each. `cced25519_sign` hashes the seed inside every call, so the
 * caller only keeps the seed. `cced25519_verify` returns 0 only for a
 * signature that satisfies the group equation with a canonical S; any
 * malformed key, R or S returns -1 instead of aborting.
 *
 * The field and point arithmetic lives in src/ecc/ed25519_field.c and is
 * shared between the two translation units through the declarations at the
 * bottom of this header; nothing there is part of the public interface.
 */

#ifndef _CORECRYPTO_CCED25519_H_
#define _CORECRYPTO_CCED25519_H_

#include <stddef.h>
#include <stdint.h>

#define CCED25519_SEED_SIZE 32
#define CCED25519_PUBLIC_KEY_SIZE 32
#define CCED25519_SIGNATURE_SIZE 64

/* Derives the public key A = [a]B from the 32-byte seed. */
void cced25519_public_key(unsigned char pub[CCED25519_PUBLIC_KEY_SIZE],
                          const unsigned char seed[CCED25519_SEED_SIZE]);

/*
 * Signs `len` bytes at `msg` with the seed. `sig` may not overlap `msg`; it
 * may overlap `seed` (the seed is read before the signature is written).
 */
void cced25519_sign(unsigned char sig[CCED25519_SIGNATURE_SIZE], const void *msg, size_t len,
                    const unsigned char seed[CCED25519_SEED_SIZE]);

/* Returns 0 for a valid signature, -1 for anything else. */
int cced25519_verify(const unsigned char pub[CCED25519_PUBLIC_KEY_SIZE],
                     const unsigned char sig[CCED25519_SIGNATURE_SIZE], const void *msg,
                     size_t len);

/*
 * As `cced25519_verify`, but also refuses a public key or R that is a
 * small-order point, the malleability the plain equation alone permits.
 */
int cced25519_verify_strict(const unsigned char pub[CCED25519_PUBLIC_KEY_SIZE],
                            const unsigned char sig[CCED25519_SIGNATURE_SIZE], const void *msg,
                            size_t len);

/*
 * Internal: shared between ed25519.c and ed25519_field.c.
 *
 * A field element is five little-endian 51-bit limbs representing an integer
 * modulo p = 2^255 - 19. A point is in extended twisted Edwards coordinates
 * (X:Y:Z:T) with x = X/Z, y = Y/Z and T = XY/Z.
 */
struct cced25519_fe {
    uint64_t v[5];
};

struct cced25519_ge {
    struct cced25519_fe X, Y, Z, T;
};

/* Field arithmetic. `fe_frombytes` rejects a non-canonical y (>= p). */
int cced25519_fe_frombytes(struct cced25519_fe *h, const unsigned char s[32]);
void cced25519_fe_tobytes(unsigned char s[32], const struct cced25519_fe *h);
void cced25519_fe_add(struct cced25519_fe *h, const struct cced25519_fe *f,
                      const struct cced25519_fe *g);
void cced25519_fe_sub(struct cced25519_fe *h, const struct cced25519_fe *f,
                      const struct cced25519_fe *g);
void cced25519_fe_mul(struct cced25519_fe *h, const struct cced25519_fe *f,
                      const struct cced25519_fe *g);

/* Point operations: decode/encode, add, and constant-time double-and-add. */
int cced25519_ge_decode(struct cced25519_ge *h, const unsigned char s[32]);
void cced25519_ge_encode(unsigned char s[32], const struct cced25519_ge *h);
void cced25519_ge_add(struct cced25519_ge *r, const struct cced25519_ge *a,
                      const struct cced25519_ge *b);
int cced25519_ge_base(struct cced25519_ge *h);
void cced25519_ge_scalarmult(struct cced25519_ge *r, const struct cced25519_ge *p,
                             const unsigned char s[32]);
int cced25519_ge_is_small_order(const struct cced25519_ge *h);

/*
 * Scalar arithmetic modulo the group order
 * L = 2^252 + 27742317777372353535851937790883648493.
 * `sc_reduce` takes `len` little-endian bytes; `sc_muladd` computes
 * a*b + c. `sc_is_canonical` reports whether S < L.
 */
void cced25519_sc_reduce(unsigned char out[32], const unsigned char *in, size_t len);
void cced25519_sc_muladd(unsigned char out[32], const unsigned char a[32],
                         const unsigned char b[32], const unsigned char c[32]);
int cced25519_sc_is_canonical(const unsigned char s[32]);

#endif /* _CORECRYPTO_CCED25519_H_ */
