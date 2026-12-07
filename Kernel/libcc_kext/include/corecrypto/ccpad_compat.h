/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The ravynOS Authors */

/*
 * Table-facing CBC-CS3 entry points (Kernel/libcc_kext, milestone M8).
 *
 * `g_crypto_funcs` wants `ccpad_cts3_encrypt_fn` and `ccpad_cts3_decrypt_fn`
 * in Apple's shape:
 *
 *   size_t (*)(const struct ccmode_cbc *cbc, cccbc_ctx *cbc_key,
 *              cccbc_iv *iv, size_t nbytes, const void *in, void *out)
 *
 * Apple calls that the "cbc" mode even for CTS3: the key is already expanded
 * by `cccbc_init()` and the IV is a separate 16-byte block.  This tree has no
 * `cccbc_ctx`/`cccbc_iv` typedefs (its ccmode_cbc context is a plain
 * `struct ccaes_key`), so the two names are supplied here.  They alias the
 * layouts `ccpad_cts3_*` already uses, which keeps the bridge a memcpy and
 * leaves the frozen `ccpad.h` alone.
 *
 * The compat entry points build a `struct ccpad_cts3_ctx` from the caller's
 * key and IV, call `ccpad_cts3_encrypt()`/`_decrypt()`, and copy the CBC
 * chaining value C_n (the last full ciphertext block) back to `*iv` so a
 * caller can chain segments.  For encryption C_n is in `out`, for decryption
 * it is in `in`.  They return `nbytes` on success and 0 on failure, matching
 * the table's size_t convention.
 */

#ifndef _CORECRYPTO_CCPAD_COMPAT_H_
#define _CORECRYPTO_CCPAD_COMPAT_H_

#include <corecrypto/cc.h>
#include <corecrypto/ccaes.h>
#include <corecrypto/ccpad.h>

typedef struct ccaes_key cccbc_ctx;
typedef unsigned char cccbc_iv[CCAES_BLOCK_SIZE];

typedef size_t (*ccpad_cts3_crypt_fn_t)(const struct ccmode_cbc *cbc, cccbc_ctx *cbc_key,
                                        cccbc_iv *iv, size_t nbytes, const void *in, void *out);

size_t ccpad_cts3_encrypt_compat(const struct ccmode_cbc *cbc, cccbc_ctx *cbc_key, cccbc_iv *iv,
                                 size_t nbytes, const void *in, void *out);
size_t ccpad_cts3_decrypt_compat(const struct ccmode_cbc *cbc, cccbc_ctx *cbc_key, cccbc_iv *iv,
                                 size_t nbytes, const void *in, void *out);

#endif /* _CORECRYPTO_CCPAD_COMPAT_H_ */
