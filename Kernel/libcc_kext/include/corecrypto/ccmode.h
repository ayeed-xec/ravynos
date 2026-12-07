/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The ravynOS Authors */

/*
 * The aggregate mode header, at the name XNU includes: <corecrypto/ccmode.h>.
 *
 * Apple's file of this name gathers every mode header it ships. This one gathers
 * the modes this library implements, so a translation unit that includes
 * <corecrypto/ccmode.h> gets the mode structures this library's accessors
 * return, and not a second, incompatible definition of the same names from the
 * vendored header. Modes this library does not implement (SIV) are absent by
 * design; a caller that needs one does not get a stub here.
 */

#ifndef _CORECRYPTO_CCMODE_H_
#define _CORECRYPTO_CCMODE_H_

#include <corecrypto/ccaes.h>         /* ccmode_ecb, ccmode_cbc, ccmode_ctr */
#include <corecrypto/ccccm.h>         /* ccmode_ccm */
#include <corecrypto/ccgcm.h>         /* ccmode_gcm, ccgcm_ctx */
#include <corecrypto/ccmode_compat.h> /* the DES mode accessors, ccgcm_init_with_iv */
#include <corecrypto/ccpad.h>         /* ccpad_cts3 */
#include <corecrypto/ccwrap.h>        /* ccmode_kw */
#include <corecrypto/ccxts.h>         /* ccmode_xts */

#endif /* _CORECRYPTO_CCMODE_H_ */
