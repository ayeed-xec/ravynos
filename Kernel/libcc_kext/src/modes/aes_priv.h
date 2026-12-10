/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The ravynOS Authors */

/*
 * The bitsliced block functions, by name, for the portable backend. Nothing
 * outside `src/modes` includes this: a caller of <corecrypto/ccaes.h> uses
 * `ccaes_encrypt_block()`, which goes through the dispatch seam, and the
 * portable backend is what that seam returns when there is no AES-NI.
 */

#ifndef LIBCC_KEXT_AES_PRIV_H
#define LIBCC_KEXT_AES_PRIV_H

#include <corecrypto/ccaes.h>

void ccaes_raw_encrypt_block(const struct ccaes_key *key, const void *in, void *out);
void ccaes_raw_decrypt_block(const struct ccaes_key *key, const void *in, void *out);

#if defined(__x86_64__) || defined(__i386__)
/* The VAES backend: the same seam, with four blocks per instruction. */
const struct ccaes_impl *ccaes_vaes_impl(void);
#endif

#endif /* LIBCC_KEXT_AES_PRIV_H */
