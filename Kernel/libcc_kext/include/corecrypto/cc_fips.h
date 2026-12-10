/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The ravynOS Authors */

/*
 * FIPS 140-3 style power-on self-tests.
 *
 * `ccfips_post()` runs one known-answer test per algorithm this library
 * provides, each pinned to a published vector (FIPS 197, FIPS 180-4, FIPS 203,
 * FIPS 204, NIST SP 800-38A/C/D, SP 800-90A, RFC 4231, RFC 6979, RFC 8032,
 * RFC 8439, draft-connolly-cfrg-xwing-kem and the NIST ACVP sets). The
 * expected bytes live in `fips/cc_fips.c`; none of them is produced by this
 * library.
 *
 * Every entry point returns 0 when all its known-answer tests pass and -1 on
 * the first failure. `ccfips_last_failure()` then names the failing test until
 * the next entry point runs.
 */

#ifndef _CORECRYPTO_CC_FIPS_H_
#define _CORECRYPTO_CC_FIPS_H_

/* Runs every known-answer test, stopping at the first failure. */
int ccfips_post(void);

/*
 * The test that failed in the last `ccfips_post()` or per-algorithm call, or
 * NULL when it passed. The returned string is static and never freed.
 */
const char *ccfips_last_failure(void);

/* One entry point per algorithm, each with the same 0 / -1 contract. */
int ccfips_post_aes128_ecb(void);
int ccfips_post_aes128_cbc(void);
int ccfips_post_aes256_ecb(void);
int ccfips_post_aes256_cbc(void);
int ccfips_post_sha1(void);
int ccfips_post_sha256(void);
int ccfips_post_sha512(void);
int ccfips_post_hmac_sha256(void);
int ccfips_post_drbg_hmac(void);
int ccfips_post_gcm(void);
int ccfips_post_ccm(void);
int ccfips_post_chacha20poly1305(void);
int ccfips_post_mlkem768(void);
int ccfips_post_mldsa65(void);
int ccfips_post_xwing(void);
int ccfips_post_p256_ecdsa(void);
int ccfips_post_ed25519(void);
int ccfips_post_rsa_verify(void);

#endif /* _CORECRYPTO_CC_FIPS_H_ */
