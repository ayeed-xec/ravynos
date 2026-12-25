// SPDX-License-Identifier: BSD-2-Clause
// Copyright (c) 2026 The ravynOS Authors
//
// ravynOS trust cache parser and signature check (rv_trustcache.h). Shared by
// the RavynImage4 kext and its host test suite.

#include "../include/rv_ed25519.h"
#include "../include/rv_trustcache.h"

const uint8_t rv_tc_production_public_key[32] = RV_TC_PRODUCTION_PUBLIC_KEY;

static uint32_t rv_load32_le(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

const char *rv_tc_result_name(rv_tc_result_t result)
{
    switch (result) {
    case RVTC_OK:
        return "ok";
    case RVTC_ERR_TOO_SHORT:
        return "too short";
    case RVTC_ERR_MAGIC:
        return "bad magic";
    case RVTC_ERR_VERSION:
        return "unsupported version";
    case RVTC_ERR_LAYOUT:
        return "bad layout";
    case RVTC_ERR_KEY_ID:
        return "unknown key id";
    case RVTC_ERR_TRUNCATED:
        return "truncated image";
    case RVTC_ERR_TRAILING:
        return "trailing bytes";
    case RVTC_ERR_ENTRY:
        return "invalid entry";
    case RVTC_ERR_SIGNATURE:
        return "bad signature";
    }
    return "unknown";
}

static bool rv_entry_valid(const uint8_t *entry)
{
    bool nonzero = false;

    for (unsigned i = 0; i < RVTC_HASH_SIZE; i++) {
        if (entry[i] != 0) {
            nonzero = true;
        }
    }
    if (!nonzero) {
        return false;
    }
    if (entry[20] != RVTC_HASH_SHA1 && entry[20] != RVTC_HASH_SHA256) {
        return false;
    }
    if ((entry[21] & ~RVTC_FLAG_PLATFORM) != 0) {
        return false;
    }
    if (entry[22] != 0) {
        return false;
    }
    for (unsigned i = 23; i < RVTC_ENTRY_SIZE; i++) {
        if (entry[i] != 0) {
            return false;
        }
    }
    return true;
}

rv_tc_result_t rv_tc_validate(const uint8_t *data, size_t length, const uint8_t public_key[32],
                              uint32_t expected_key_id, rv_tc_validated_t *out)
{
    uint32_t version, header_size, entry_count, entry_size, flags, key_id;
    size_t signed_length, total;
    static const char magic[4] = {'R', 'V', 'T', 'C'};

    if (data == NULL || out == NULL) {
        return RVTC_ERR_TOO_SHORT;
    }
    if (length < RVTC_HEADER_SIZE + RVTC_SIGNATURE_SIZE) {
        return RVTC_ERR_TOO_SHORT;
    }
    for (unsigned i = 0; i < 4; i++) {
        if (data[i] != (uint8_t)magic[i]) {
            return RVTC_ERR_MAGIC;
        }
    }
    version = rv_load32_le(data + 4);
    if (version != RVTC_VERSION) {
        return RVTC_ERR_VERSION;
    }
    header_size = rv_load32_le(data + 8);
    entry_count = rv_load32_le(data + 12);
    entry_size = rv_load32_le(data + 16);
    flags = rv_load32_le(data + 20);
    key_id = rv_load32_le(data + 24);

    if (header_size != RVTC_HEADER_SIZE || entry_size != RVTC_ENTRY_SIZE || flags != 0) {
        return RVTC_ERR_LAYOUT;
    }
    if (key_id != expected_key_id) {
        return RVTC_ERR_KEY_ID;
    }
    if (entry_count > RVTC_MAX_ENTRIES) {
        return RVTC_ERR_LAYOUT;
    }
    for (unsigned i = 44; i < RVTC_HEADER_SIZE; i++) {
        if (data[i] != 0) {
            return RVTC_ERR_LAYOUT;
        }
    }

    total = RVTC_HEADER_SIZE + (size_t)entry_count * RVTC_ENTRY_SIZE + RVTC_SIGNATURE_SIZE;
    if (length < total) {
        return RVTC_ERR_TRUNCATED;
    }
    if (length > total) {
        return RVTC_ERR_TRAILING;
    }

    for (uint32_t i = 0; i < entry_count; i++) {
        const uint8_t *entry = data + RVTC_HEADER_SIZE + (size_t)i * RVTC_ENTRY_SIZE;
        if (!rv_entry_valid(entry)) {
            return RVTC_ERR_ENTRY;
        }
    }

    signed_length = total - RVTC_SIGNATURE_SIZE;
    if (!rv_ed25519_verify(data + signed_length, data, signed_length, public_key)) {
        return RVTC_ERR_SIGNATURE;
    }

    out->data = data;
    out->length = length;
    out->entry_count = entry_count;
    for (unsigned i = 0; i < RVTC_UUID_SIZE; i++) {
        out->uuid[i] = data[28 + i];
    }
    return RVTC_OK;
}

rv_tc_result_t rv_tc_validate_keys(const uint8_t *data, size_t length, const rv_tc_key_t *keys,
                                   size_t key_count, rv_tc_validated_t *out)
{
    rv_tc_result_t result = RVTC_ERR_KEY_ID;

    if (keys == NULL) {
        return RVTC_ERR_KEY_ID;
    }
    for (size_t i = 0; i < key_count; i++) {
        result = rv_tc_validate(data, length, keys[i].public_key, keys[i].key_id, out);
        if (result != RVTC_ERR_KEY_ID) {
            return result;
        }
    }
    return result;
}

bool rv_tc_entry_contains(const rv_tc_validated_t *tc, const uint8_t cdhash[RVTC_HASH_SIZE],
                          uint8_t *hash_type, uint8_t *flags)
{
    for (uint32_t i = 0; i < tc->entry_count; i++) {
        const uint8_t *entry = tc->data + RVTC_HEADER_SIZE + (size_t)i * RVTC_ENTRY_SIZE;
        bool match = true;
        for (unsigned j = 0; j < RVTC_HASH_SIZE; j++) {
            if (entry[j] != cdhash[j]) {
                match = false;
                break;
            }
        }
        if (match) {
            if (hash_type != NULL) {
                *hash_type = entry[20];
            }
            if (flags != NULL) {
                *flags = entry[21];
            }
            return true;
        }
    }
    return false;
}

const uint8_t *rv_tc_entry_find(const rv_tc_validated_t *tc, const uint8_t cdhash[RVTC_HASH_SIZE])
{
    for (uint32_t i = 0; i < tc->entry_count; i++) {
        const uint8_t *entry = tc->data + RVTC_HEADER_SIZE + (size_t)i * RVTC_ENTRY_SIZE;
        bool match = true;
        for (unsigned j = 0; j < RVTC_HASH_SIZE; j++) {
            if (entry[j] != cdhash[j]) {
                match = false;
                break;
            }
        }
        if (match) {
            return entry;
        }
    }
    return NULL;
}
