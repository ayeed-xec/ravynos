/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The ravynOS Authors */

/* SHA-1 and SHA-2 (256/384/512) as `struct ccdigest_info` objects. */

#ifndef _CORECRYPTO_CCSHA_H_
#define _CORECRYPTO_CCSHA_H_

#include <corecrypto/ccdigest.h>

extern const struct ccdigest_info ccsha1_di;
extern const struct ccdigest_info ccsha256_di;
extern const struct ccdigest_info ccsha384_di;
extern const struct ccdigest_info ccsha512_di;

#endif /* _CORECRYPTO_CCSHA_H_ */
