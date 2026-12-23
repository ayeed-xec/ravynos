/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The ravynOS Authors */
#ifndef RV_TRUSTCACHE_H
#define RV_TRUSTCACHE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * ravynOS trust cache, version 1 (little-endian on disk):
 *
 *   header (64 bytes)
 *   entries[entry_count] (32 bytes each)
 *   Ed25519 signature (64 bytes) over header + entries
 *
 * The signature is checked against a pinned public key and the header's key id.
 * Nothing here parses Apple's Image4 manifest format.
 */
#define RVTC_VERSION 1u
#define RVTC_HEADER_SIZE 64u
#define RVTC_ENTRY_SIZE 32u
#define RVTC_SIGNATURE_SIZE 64u
#define RVTC_HASH_SIZE 20u
#define RVTC_UUID_SIZE 16u
#define RVTC_MAX_ENTRIES 4096u
#define RVTC_MAX_BYTES (RVTC_HEADER_SIZE + RVTC_MAX_ENTRIES * RVTC_ENTRY_SIZE + RVTC_SIGNATURE_SIZE)
#define RVTC_KEY_ID 1u

/* Entry hash types use the code signing blob values. */
#define RVTC_HASH_SHA1 1u
#define RVTC_HASH_SHA256 2u

/* The only entry flag defined in version 1: a platform binary. */
#define RVTC_FLAG_PLATFORM 0x01u

typedef enum {
    RVTC_OK = 0,
    RVTC_ERR_TOO_SHORT,
    RVTC_ERR_MAGIC,
    RVTC_ERR_VERSION,
    RVTC_ERR_LAYOUT,
    RVTC_ERR_KEY_ID,
    RVTC_ERR_TRUNCATED,
    RVTC_ERR_TRAILING,
    RVTC_ERR_ENTRY,
    RVTC_ERR_SIGNATURE,
} rv_tc_result_t;

typedef struct {
    const uint8_t *data;
    size_t length;
    uint32_t entry_count;
    uint8_t uuid[RVTC_UUID_SIZE];
} rv_tc_validated_t;

extern const uint8_t rv_tc_production_public_key[32];

const char *rv_tc_result_name(rv_tc_result_t result);

/*
 * Validates a trust cache image in place. On RVTC_OK, out describes it and the
 * entries can be read with rv_tc_entry_contains. Any unsigned, wrongly signed,
 * wrongly keyed or malformed image is refused.
 */
rv_tc_result_t rv_tc_validate(const uint8_t *data, size_t length, const uint8_t public_key[32],
                              uint32_t expected_key_id, rv_tc_validated_t *out);

const uint8_t *rv_tc_entry_find(const rv_tc_validated_t *tc, const uint8_t cdhash[RVTC_HASH_SIZE]);
bool rv_tc_entry_contains(const rv_tc_validated_t *tc, const uint8_t cdhash[RVTC_HASH_SIZE],
                          uint8_t *hash_type, uint8_t *flags);

#ifdef __cplusplus
}
#endif

#endif /* RV_TRUSTCACHE_H */
