/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The ravynOS Authors */

/*
 * NIST P-256 (secp256r1) key agreement and signatures.
 *
 * P-256 is the first curve in this `ccec` family. A private key is a 32-byte
 * big-endian scalar in [1, n-1]; a public key is the 64-byte concatenation of
 * the affine coordinates X || Y, each 32 bytes big-endian, with no SEC1 0x04
 * prefix. Every function returns 0 on success and -1 on any rejection: a
 * public key that does not decode to a point on y^2 = x^3 - 3x + b over GF(p),
 * a scalar out of range, or an r/s pair outside [1, n-1]. Nothing aborts.
 *
 * ECDH returns the X coordinate of [d]Q, as NIST SP 800-56A and RFC 5114 use
 * it. ECDSA signing derives its nonce with RFC 6979 (HMAC-SHA256) from the
 * private key and the message hash; `nonce32` is optional extra input to that
 * derivation (RFC 6979 section 3.6), not the nonce itself. Pass NULL to get the
 * deterministic signature the RFC's test vectors specify.
 *
 * The implementation is one translation unit, src/ecc/p256.c: fixed-size
 * limb arithmetic, no allocation, and a fixed 256-step ladder whose control
 * flow does not depend on the scalar.
 */

#ifndef _CORECRYPTO_CCEC_H_
#define _CORECRYPTO_CCEC_H_

#include <corecrypto/cc.h>

#define CCEC_P256_PUBKEY_NBYTES 64
#define CCEC_P256_PRIVKEY_NBYTES 32
#define CCEC_P256_HASH_NBYTES 32

size_t ccec_p256_pubkey_nbytes(void);
size_t ccec_p256_privkey_nbytes(void);

/*
 * Derives a key pair from 32 caller-supplied random bytes. The bytes are
 * reduced modulo n (one conditional subtraction); the impossible zero scalar
 * is replaced by one. `pub` is written as X || Y.
 */
int ccp256_keygen(unsigned char pub[CCEC_P256_PUBKEY_NBYTES],
                  unsigned char priv[CCEC_P256_PRIVKEY_NBYTES],
                  const unsigned char random32[CCEC_P256_PRIVKEY_NBYTES]);

/* out = X([priv]pub), 32 bytes big-endian. */
int ccp256_ecdh(unsigned char out[CCEC_P256_HASH_NBYTES],
                const unsigned char pub[CCEC_P256_PUBKEY_NBYTES],
                const unsigned char priv[CCEC_P256_PRIVKEY_NBYTES]);

/*
 * Signs the 32-byte message hash. `nonce32` may be NULL; when non-NULL its 32
 * bytes are additional data for the RFC 6979 nonce derivation.
 */
int ccp256_ecdsa_sign(unsigned char r[CCEC_P256_HASH_NBYTES],
                      unsigned char s[CCEC_P256_HASH_NBYTES],
                      const unsigned char msg_hash32[CCEC_P256_HASH_NBYTES],
                      const unsigned char priv[CCEC_P256_PRIVKEY_NBYTES],
                      const unsigned char nonce32[CCEC_P256_PRIVKEY_NBYTES]);

/* Returns 0 only for a valid signature with 1 <= r,s < n. */
int ccp256_ecdsa_verify(const unsigned char r[CCEC_P256_HASH_NBYTES],
                        const unsigned char s[CCEC_P256_HASH_NBYTES],
                        const unsigned char msg_hash32[CCEC_P256_HASH_NBYTES],
                        const unsigned char pub[CCEC_P256_PUBKEY_NBYTES]);

#endif /* _CORECRYPTO_CCEC_H_ */
