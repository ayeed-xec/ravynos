/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The ravynOS Authors */

#ifndef LIBCC_KEXT_ECC_P256_PRIV_H
#define LIBCC_KEXT_ECC_P256_PRIV_H

#include <stdint.h>

int ccp256_field_matches(const uint64_t a[4], const uint64_t b[4]);

#endif /* LIBCC_KEXT_ECC_P256_PRIV_H */
