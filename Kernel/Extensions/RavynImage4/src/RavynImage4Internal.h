/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The ravynOS Authors */
#ifndef RAVYN_IMAGE4_INTERNAL_H
#define RAVYN_IMAGE4_INTERNAL_H

#include <stddef.h>
#include <stdint.h>

#include <TrustCache/API.h>

#include "../include/rv_trustcache.h"

/* The type of the trust cache holding cdhash, or kTCTypeInvalid. */
TCType_t rv_image4_lookup(const uint8_t cdhash[RVTC_HASH_SIZE]);

/* Lower-case hex of count bytes into out, which holds 2 * count + 1. */
void rv_image4_hex(char *out, const uint8_t *bytes, size_t count);

/* Registers the code signature policy (RavynImage4Policy.c). */
int rv_image4_policy_register(void);

#endif /* RAVYN_IMAGE4_INTERNAL_H */
