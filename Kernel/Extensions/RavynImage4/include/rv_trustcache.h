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
/* Key id 1: the production key, whose private half is kept off the tree. */
#define RVTC_KEY_ID 1u
/*
 * Key id 2: a key Tools/rvtc generates for one build. Its public half is
 * compiled into that build's kext (RV_TC_BUILD_PUBLIC_KEY) and its private half
 * is never written, so only caches signed by that build are accepted.
 */
#define RV_TC_BUILD_KEY_ID 2u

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

/* The production public key, pinned; rv_tc_production_public_key holds it. */
#define RV_TC_PRODUCTION_PUBLIC_KEY                                                                \
    {                                                                                              \
        0x45, 0x74, 0x99, 0x25, 0x0a, 0x0b, 0xff, 0xac, 0x8c, 0x97, 0x4d, 0x83, 0x22, 0x4a, 0xbf,  \
            0x1f, 0x97, 0x3b, 0x28, 0x9d, 0x9c, 0x00, 0x5f, 0x50, 0x4b, 0xbf, 0xad, 0x98, 0x31,    \
            0x02, 0xb4, 0x43                                                                       \
    }

extern const uint8_t rv_tc_production_public_key[32];

/* A key the validator accepts: the key id an image names and its public key. */
typedef struct {
    uint32_t key_id;
    uint8_t public_key[32];
} rv_tc_key_t;

const char *rv_tc_result_name(rv_tc_result_t result);

/*
 * Validates a trust cache image in place. On RVTC_OK, out describes it and the
 * entries can be read with rv_tc_entry_contains. Any unsigned, wrongly signed,
 * wrongly keyed or malformed image is refused.
 */
rv_tc_result_t rv_tc_validate(const uint8_t *data, size_t length, const uint8_t public_key[32],
                              uint32_t expected_key_id, rv_tc_validated_t *out);

/*
 * Validates against a key ring: the key whose id the image names is used, and
 * an image naming an id the ring lacks is refused with RVTC_ERR_KEY_ID.
 */
rv_tc_result_t rv_tc_validate_keys(const uint8_t *data, size_t length, const rv_tc_key_t *keys,
                                   size_t key_count, rv_tc_validated_t *out);

const uint8_t *rv_tc_entry_find(const rv_tc_validated_t *tc, const uint8_t cdhash[RVTC_HASH_SIZE]);
bool rv_tc_entry_contains(const rv_tc_validated_t *tc, const uint8_t cdhash[RVTC_HASH_SIZE],
                          uint8_t *hash_type, uint8_t *flags);

#ifdef __cplusplus
}
#endif

#endif /* RV_TRUSTCACHE_H */
