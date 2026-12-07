/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The ravynOS Authors */

/*
 * The bridge to XNU's crypto table (M8).
 *
 * XNU defines `g_crypto_funcs` itself, as NULL, and fills it only through
 * `register_crypto_functions()`. This is the table that call is handed: one
 * provider, every entry a real entry point of this library.
 *
 * `struct crypto_functions` comes from XNU's own header when the kernel headers
 * are on the include path, and from the byte-for-byte mirror in
 * cryptodispatch.h when they are not, so the provider source compiles in both
 * worlds. Tests/host/libcc_kext_registry compiles it against the real header
 * and proves the two declarations agree.
 */

#ifndef _CORECRYPTO_CCKEXT_H_
#define _CORECRYPTO_CCKEXT_H_

#include <corecrypto/cryptodispatch.h>

/*
 * Returns the table. Built once, on the first call, before any thread can see
 * it; the caller passes it to register_crypto_functions() and does not modify
 * it afterwards.
 */
crypto_functions_t cckeckext_crypto_functions(void);

#endif /* _CORECRYPTO_CCKEXT_H_ */
