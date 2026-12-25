// SPDX-License-Identifier: BSD-2-Clause
// Copyright (c) 2026 The ravynOS Authors
//
// The Image4 and AMFI interfaces xnu's trust cache code registers against
// (libkern/img4/interface.h, libkern/amfi/amfi.h, TrustCache/API.h). Every
// trust cache object must be a ravynOS RVTC image (rv_trustcache.h) signed by
// the production key (key id 1) or, when this build was compiled with one, by
// the key Tools/rvtc generated for this build (key id 2, ADR-161); anything
// else is refused.

/* libkern.h provides kern_return_t and the kernel types amfi.h uses. */
#include <libkern/libkern.h>

#include <libkern/amfi/amfi.h>

/* The img4 shim needs the kernel target headers, not an SDK. */
#define XNU_KERNEL_PRIVATE 1
#include <libkern/img4/interface.h>
#undef XNU_KERNEL_PRIVATE

#include "../include/rv_trustcache.h"
#include "RavynImage4Internal.h"

#if defined(RV_TC_HAVE_BUILD_KEY)
/* Written by Tools/rvtc into the build directory; never in the tree. */
#include "rv_tc_build_key.h"
#endif

#define RV_IMAGE4_COMPONENT_IMAGE4 1u
#define RV_IMAGE4_COMPONENT_TC 3u
#define RV_IMAGE4_MAX_CACHES 16u
#define RV_IMAGE4_FORMAT_VERSION 1u

static const TrustCache_t *rv_caches[RV_IMAGE4_MAX_CACHES];
static rv_tc_validated_t rv_validated[RV_IMAGE4_MAX_CACHES];
static uint32_t rv_cache_count;

static const rv_tc_key_t rv_tc_keys[] = {
    {.key_id = RVTC_KEY_ID, .public_key = RV_TC_PRODUCTION_PUBLIC_KEY},
#if defined(RV_TC_HAVE_BUILD_KEY)
    {.key_id = RV_TC_BUILD_KEY_ID, .public_key = RV_TC_BUILD_PUBLIC_KEY},
#endif
};

static rv_tc_result_t rv_tc_check(const uint8_t *data, size_t length, rv_tc_validated_t *out)
{
    return rv_tc_validate_keys(data, length, rv_tc_keys, sizeof(rv_tc_keys) / sizeof(rv_tc_keys[0]),
                               out);
}

static void rv_hex(char *out, const uint8_t *bytes, size_t count)
{
    static const char digits[] = "0123456789abcdef";

    for (size_t i = 0; i < count; i++) {
        out[2 * i] = digits[bytes[i] >> 4];
        out[2 * i + 1] = digits[bytes[i] & 0x0f];
    }
    out[2 * count] = 0;
}

static TCReturn_t rv_tc_return(TCReturnError_t error, uint32_t component, uint32_t unique)
{
    TCReturn_t result;

    result.error = error;
    result.component = component;
    result.uniqueError = unique;
    return result;
}

static TCReturn_t rv_tc_ok(void)
{
    return rv_tc_return(kTCReturnSuccess, RV_IMAGE4_COMPONENT_TC, 0);
}

static bool rv_tc_type_static(TCType_t type)
{
    return type == kTCTypeStatic || type == kTCTypeEngineering || type == kTCTypeLegacy;
}

static TCReturn_t rv_tc_add(TrustCacheRuntime_t *runtime, TCType_t type, TrustCache_t *trustCache,
                            const uintptr_t data_addr, const size_t data_size, bool static_load)
{
    const uint8_t *data = (const uint8_t *)data_addr;
    rv_tc_validated_t validated;
    rv_tc_result_t result;

    if (trustCache == NULL || data == NULL || data_size == 0) {
        return rv_tc_return(kTCReturnInvalidParam, RV_IMAGE4_COMPONENT_TC, 0);
    }
    if (static_load) {
        if (!rv_tc_type_static(type)) {
            return rv_tc_return(kTCReturnInvalidParam, RV_IMAGE4_COMPONENT_TC, 0);
        }
    }
    else {
        if (rv_tc_type_static(type) || type < kTCTypeLTRS || type >= kTCTypeTotal) {
            return rv_tc_return(kTCReturnInvalidParam, RV_IMAGE4_COMPONENT_TC, 0);
        }
    }
    result = rv_tc_check(data, data_size, &validated);
    if (result != RVTC_OK) {
        printf("RavynImage4: %s trust cache refused: %s\n", static_load ? "static" : "loadable",
               rv_tc_result_name(result));
        return rv_tc_return(kTCReturnError, RV_IMAGE4_COMPONENT_TC, (uint32_t)result);
    }
    if (rv_cache_count >= RV_IMAGE4_MAX_CACHES) {
        return rv_tc_return(kTCReturnOutOfMemory, RV_IMAGE4_COMPONENT_TC, 0);
    }
    for (uint32_t i = 0; i < rv_cache_count; i++) {
        if (memcmp(rv_caches[i]->uuid, validated.uuid, RVTC_UUID_SIZE) == 0) {
            return rv_tc_return(kTCReturnDuplicate, RV_IMAGE4_COMPONENT_TC, 0);
        }
    }
    trustCache->type = type;
    trustCache->length = (uint32_t)validated.length;
    memcpy(trustCache->uuid, validated.uuid, RVTC_UUID_SIZE);
    trustCache->payload = data;
    rv_caches[rv_cache_count] = trustCache;
    rv_validated[rv_cache_count] = validated;
    rv_cache_count++;
    if (runtime != NULL) {
        runtime->numCaches = rv_cache_count;
    }
    {
        char uuid[2 * RVTC_UUID_SIZE + 1];
        rv_hex(uuid, validated.uuid, RVTC_UUID_SIZE);
        printf(
            "RavynImage4: %s trust cache loaded: %u entries, key id %u, uuid %s\n",
            static_load ? "static" : "loadable", validated.entry_count,
            (unsigned)(data[24] | (data[25] << 8) | (data[26] << 16) | ((uint32_t)data[27] << 24)),
            uuid);
    }
    return rv_tc_ok();
}

static TCReturn_t rv_tc_load_module(TrustCacheRuntime_t *runtime, const TCType_t type,
                                    TrustCache_t *trustCache, const uintptr_t dataAddr,
                                    const size_t dataSize)
{
    return rv_tc_add(runtime, type, trustCache, dataAddr, dataSize, true);
}

static TCReturn_t rv_tc_load(TrustCacheRuntime_t *runtime, TCType_t type, TrustCache_t *trustCache,
                             const uintptr_t payloadAddr, const size_t payloadSize,
                             const uintptr_t manifestAddr, const size_t manifestSize)
{
    const uint8_t *payload = (const uint8_t *)payloadAddr;
    const uint8_t *manifest = (const uint8_t *)manifestAddr;

    /*
     * RVTC images are self-signed and carry no external manifest. xnu's
     * user-space loader passes the object and its external manifest
     * separately, so an RVTC image is accepted there only when the external
     * manifest is the same signed image; any other manifest is refused.
     */
    if (manifestSize != 0) {
        if (manifest == NULL || manifestSize != payloadSize || payload == NULL ||
            memcmp(manifest, payload, payloadSize) != 0) {
            return rv_tc_return(kTCReturnInvalidParam, RV_IMAGE4_COMPONENT_TC, 0);
        }
    }
    return rv_tc_add(runtime, type, trustCache, payloadAddr, payloadSize, false);
}

static const TrustCache_t *rv_tc_find(const TrustCacheQueryToken_t *queryToken,
                                      const uint8_t **entry)
{
    const TrustCache_t *tc = queryToken->trustCache;

    if (tc == NULL || queryToken->trustCacheEntry == NULL) {
        return NULL;
    }
    for (uint32_t i = 0; i < rv_cache_count; i++) {
        if (rv_caches[i] == tc) {
            if (entry != NULL) {
                *entry = (const uint8_t *)queryToken->trustCacheEntry;
            }
            return tc;
        }
    }
    return NULL;
}

static TCReturn_t rv_tc_query(const TrustCacheRuntime_t *runtime, TCQueryType_t queryType,
                              const uint8_t CDHash[kTCEntryHashSize],
                              TrustCacheQueryToken_t *queryToken)
{
    (void)runtime;

    if (CDHash == NULL || queryToken == NULL || queryType >= kTCQueryTypeTotal) {
        return rv_tc_return(kTCReturnInvalidParam, RV_IMAGE4_COMPONENT_TC, 0);
    }
    /* Static caches take precedence over loaded ones. */
    for (uint32_t pass = 0; pass < 2; pass++) {
        for (uint32_t i = 0; i < rv_cache_count; i++) {
            bool is_static = rv_tc_type_static(rv_caches[i]->type);
            const uint8_t *entry;

            if (pass == 0 && !is_static) {
                continue;
            }
            if (pass == 1 && is_static) {
                continue;
            }
            if (queryType == kTCQueryTypeStatic && !is_static) {
                continue;
            }
            if (queryType == kTCQueryTypeLoadable && is_static) {
                continue;
            }
            entry = rv_tc_entry_find(&rv_validated[i], CDHash);
            if (entry != NULL) {
                queryToken->trustCache = rv_caches[i];
                queryToken->trustCacheEntry = entry;
                return rv_tc_ok();
            }
        }
    }
    queryToken->trustCache = NULL;
    queryToken->trustCacheEntry = NULL;
    return rv_tc_return(kTCReturnNotFound, RV_IMAGE4_COMPONENT_TC, 0);
}

static TCReturn_t rv_tc_get_capabilities(const TrustCache_t *trustCache,
                                         TCCapabilities_t *capabilities)
{
    if (trustCache == NULL || capabilities == NULL) {
        return rv_tc_return(kTCReturnInvalidParam, RV_IMAGE4_COMPONENT_TC, 0);
    }
    *capabilities = kTCCapabilityNone;
    return rv_tc_ok();
}

static TCReturn_t rv_tc_query_get_type(const TrustCacheQueryToken_t *queryToken, TCType_t *typeRet)
{
    if (queryToken == NULL || queryToken->trustCache == NULL || typeRet == NULL) {
        return rv_tc_return(kTCReturnInvalidParam, RV_IMAGE4_COMPONENT_TC, 0);
    }
    *typeRet = queryToken->trustCache->type;
    return rv_tc_ok();
}

static TCReturn_t rv_tc_query_get_capabilities(const TrustCacheQueryToken_t *queryToken,
                                               TCCapabilities_t *capabilities)
{
    if (queryToken == NULL || queryToken->trustCache == NULL || capabilities == NULL) {
        return rv_tc_return(kTCReturnInvalidParam, RV_IMAGE4_COMPONENT_TC, 0);
    }
    *capabilities = kTCCapabilityNone;
    return rv_tc_ok();
}

static TCReturn_t rv_tc_query_get_hash_type(const TrustCacheQueryToken_t *queryToken,
                                            uint8_t *hashTypeRet)
{
    const uint8_t *entry = NULL;

    if (hashTypeRet == NULL || rv_tc_find(queryToken, &entry) == NULL) {
        return rv_tc_return(kTCReturnInvalidParam, RV_IMAGE4_COMPONENT_TC, 0);
    }
    *hashTypeRet = entry[20];
    return rv_tc_ok();
}

static TCReturn_t rv_tc_query_get_flags(const TrustCacheQueryToken_t *queryToken,
                                        uint64_t *flagsRet)
{
    const uint8_t *entry = NULL;

    if (flagsRet == NULL || rv_tc_find(queryToken, &entry) == NULL) {
        return rv_tc_return(kTCReturnInvalidParam, RV_IMAGE4_COMPONENT_TC, 0);
    }
    *flagsRet = (uint64_t)entry[21];
    return rv_tc_ok();
}

static TCReturn_t rv_tc_query_get_constraint_category(const TrustCacheQueryToken_t *queryToken,
                                                      uint8_t *constraintCategoryRet)
{
    const uint8_t *entry = NULL;

    if (constraintCategoryRet == NULL || rv_tc_find(queryToken, &entry) == NULL) {
        return rv_tc_return(kTCReturnInvalidParam, RV_IMAGE4_COMPONENT_TC, 0);
    }
    *constraintCategoryRet = entry[22];
    return rv_tc_ok();
}

static TCReturn_t rv_tc_query_get_uuid(const TrustCacheQueryToken_t *queryToken,
                                       uint8_t returnUUID[kUUIDSize])
{
    if (queryToken == NULL || queryToken->trustCache == NULL || returnUUID == NULL) {
        return rv_tc_return(kTCReturnInvalidParam, RV_IMAGE4_COMPONENT_TC, 0);
    }
    memcpy(returnUUID, queryToken->trustCache->uuid, kUUIDSize);
    return rv_tc_ok();
}

static TCReturn_t rv_tc_construct_invalid(TrustCache_t *trustCache, const uint8_t *moduleAddr,
                                          size_t moduleSize)
{
    (void)trustCache;
    (void)moduleAddr;
    (void)moduleSize;
    /* Replacing a cache with an invalid one is not implemented. */
    return rv_tc_return(kTCReturnError, RV_IMAGE4_COMPONENT_TC, 0);
}

static TCReturn_t rv_tc_check_runtime_for_uuid(const TrustCacheRuntime_t *runtime,
                                               const uint8_t checkUUID[kUUIDSize],
                                               const TrustCache_t **trustCacheRet)
{
    (void)runtime;

    if (checkUUID == NULL) {
        return rv_tc_return(kTCReturnInvalidParam, RV_IMAGE4_COMPONENT_TC, 0);
    }
    for (uint32_t i = 0; i < rv_cache_count; i++) {
        if (memcmp(rv_caches[i]->uuid, checkUUID, kUUIDSize) == 0) {
            if (trustCacheRet != NULL) {
                *trustCacheRet = rv_caches[i];
            }
            return rv_tc_ok();
        }
    }
    if (trustCacheRet != NULL) {
        *trustCacheRet = NULL;
    }
    return rv_tc_return(kTCReturnNotFound, RV_IMAGE4_COMPONENT_TC, 0);
}

static TCReturn_t rv_tc_extract_module(TrustCache_t *trustCache, const uint8_t *dataAddr,
                                       size_t dataSize)
{
    rv_tc_validated_t validated;
    rv_tc_result_t result;

    if (trustCache == NULL || dataAddr == NULL || dataSize == 0) {
        return rv_tc_return(kTCReturnInvalidParam, RV_IMAGE4_COMPONENT_TC, 0);
    }
    result = rv_tc_check(dataAddr, dataSize, &validated);
    if (result != RVTC_OK) {
        return rv_tc_return(kTCReturnError, RV_IMAGE4_COMPONENT_TC, (uint32_t)result);
    }
    trustCache->length = (uint32_t)validated.length;
    memcpy(trustCache->uuid, validated.uuid, RVTC_UUID_SIZE);
    trustCache->payload = dataAddr;
    return rv_tc_ok();
}

static TCReturn_t rv_tc_get_module(const TrustCache_t *trustCache, const uint8_t **moduleAddrRet,
                                   size_t *moduleSizeRet)
{
    if (trustCache == NULL || moduleAddrRet == NULL || moduleSizeRet == NULL ||
        trustCache->payload == NULL) {
        return rv_tc_return(kTCReturnInvalidParam, RV_IMAGE4_COMPONENT_TC, 0);
    }
    *moduleAddrRet = trustCache->payload;
    *moduleSizeRet = trustCache->length;
    return rv_tc_ok();
}

static TCReturn_t rv_tc_get_uuid(const TrustCache_t *trustCache, uint8_t returnUUID[kUUIDSize])
{
    if (trustCache == NULL || returnUUID == NULL) {
        return rv_tc_return(kTCReturnInvalidParam, RV_IMAGE4_COMPONENT_TC, 0);
    }
    memcpy(returnUUID, trustCache->uuid, kUUIDSize);
    return rv_tc_ok();
}

/*
 * Only i4if_version is set. It stays below 15 so xnu's payload extraction from
 * an embedded IMG4 object declines cleanly (kern_trustcache.c,
 * load_trust_cache_with_type); the retired and IMG4 v15+ entries are absent.
 */
static const img4_interface_t rv_image4_interface = {
    .i4if_version = RV_IMAGE4_FORMAT_VERSION,
};

/*
 * xnu calls the OSEntitlements half of the AMFI interface without a NULL
 * check on every cs_blob and every IOTaskHasEntitlement query. ravynOS has no
 * entitlement store yet, so contexts need no adjustment (exec must not fail),
 * and every entitlement query is refused: no task or blob is entitled.
 */
static kern_return_t rv_ent_adjust_context(void *os_entitlements, struct cs_blob *code_signing_blob,
                                           const CEContext_t *ce_ctx)
{
    (void)os_entitlements;
    (void)code_signing_blob;
    (void)ce_ctx;
    return KERN_SUCCESS;
}

static kern_return_t rv_ent_adjust_context_with_monitor(void *os_entitlements,
                                                        const CEQueryContext_t ce_ctx,
                                                        const void *monitor_sig_obj,
                                                        const char *identity,
                                                        const uint32_t code_signing_flags)
{
    (void)os_entitlements;
    (void)ce_ctx;
    (void)monitor_sig_obj;
    (void)identity;
    (void)code_signing_flags;
    return KERN_SUCCESS;
}

static kern_return_t rv_ent_adjust_context_without_monitor(void *os_entitlements,
                                                           struct cs_blob *code_signing_blob)
{
    (void)os_entitlements;
    (void)code_signing_blob;
    return KERN_SUCCESS;
}

static kern_return_t rv_ent_query_boolean(const void *os_entitlements, const char *entitlement_name)
{
    (void)os_entitlements;
    (void)entitlement_name;
    return KERN_DENIED;
}

static kern_return_t rv_ent_query_boolean_with_proc(const proc_t proc, const char *entitlement_name)
{
    (void)proc;
    (void)entitlement_name;
    return KERN_DENIED;
}

static kern_return_t rv_ent_query_string(const void *os_entitlements, const char *entitlement_name,
                                         const char *entitlement_value)
{
    (void)os_entitlements;
    (void)entitlement_name;
    (void)entitlement_value;
    return KERN_DENIED;
}

static kern_return_t rv_ent_query_string_with_proc(const proc_t proc, const char *entitlement_name,
                                                   const char *entitlement_value)
{
    (void)proc;
    (void)entitlement_name;
    (void)entitlement_value;
    return KERN_DENIED;
}

static kern_return_t rv_ent_copy_as_object(const void *os_entitlements,
                                           const char *entitlement_name, void **entitlement_object)
{
    (void)os_entitlements;
    (void)entitlement_name;
    if (entitlement_object != NULL) {
        *entitlement_object = NULL;
    }
    return KERN_DENIED;
}

static kern_return_t rv_ent_copy_as_object_with_proc(const proc_t proc,
                                                     const char *entitlement_name,
                                                     void **entitlement_object)
{
    (void)proc;
    (void)entitlement_name;
    if (entitlement_object != NULL) {
        *entitlement_object = NULL;
    }
    return KERN_DENIED;
}

static void rv_ent_invalidate(void *os_entitlements)
{
    (void)os_entitlements;
}

static void *rv_ent_as_dict(void *os_entitlements)
{
    (void)os_entitlements;
    return NULL;
}

static bool rv_ent_get_xml_blob(void *os_entitlements, CS_GenericBlob **blob)
{
    (void)os_entitlements;
    if (blob != NULL) {
        *blob = NULL;
    }
    return false;
}

static bool rv_ent_get_transmuted_blob(void *os_entitlements, const CS_GenericBlob **blob)
{
    (void)os_entitlements;
    if (blob != NULL) {
        *blob = NULL;
    }
    return false;
}

static bool rv_amfi_get_legacy_profile_exemptions(const uint8_t **profile, size_t *profileLength)
{
    (void)profile;
    (void)profileLength;
    return false;
}

static bool rv_amfi_get_udid(const uint8_t **udid, size_t *udidLength)
{
    (void)udid;
    (void)udidLength;
    return false;
}

static void *rv_amfi_query_context_to_object(CEQueryContext_t ctx)
{
    (void)ctx;
    return NULL;
}

static const amfi_t rv_amfi_interface = {
    .OSEntitlements_invalidate = rv_ent_invalidate,
    .OSEntitlements_asdict = rv_ent_as_dict,
    .OSEntitlements_get_transmuted = rv_ent_get_transmuted_blob,
    .OSEntitlements_get_xml = rv_ent_get_xml_blob,
    .get_legacy_profile_exemptions = rv_amfi_get_legacy_profile_exemptions,
    .get_udid = rv_amfi_get_udid,
    .query_context_to_object = rv_amfi_query_context_to_object,
    .TrustCache =
        {
            .version = TRUST_CACHE_INTERFACE_VERSION,
            .loadModule = rv_tc_load_module,
            .load = rv_tc_load,
            .query = rv_tc_query,
            .getCapabilities = rv_tc_get_capabilities,
            .queryGetTCType = rv_tc_query_get_type,
            .queryGetCapabilities = rv_tc_query_get_capabilities,
            .queryGetHashType = rv_tc_query_get_hash_type,
            .queryGetFlags = rv_tc_query_get_flags,
            .queryGetConstraintCategory = rv_tc_query_get_constraint_category,
            .queryGetUUID = rv_tc_query_get_uuid,
            .constructInvalid = rv_tc_construct_invalid,
            .checkRuntimeForUUID = rv_tc_check_runtime_for_uuid,
            .extractModule = rv_tc_extract_module,
            .getModule = rv_tc_get_module,
            .getUUID = rv_tc_get_uuid,
        },
    .OSEntitlements =
        {
            .version = OSENTITLEMENTS_INTERFACE_VERSION,
            .adjustContext = rv_ent_adjust_context,
            .adjustContextWithMonitor = rv_ent_adjust_context_with_monitor,
            .adjustContextWithoutMonitor = rv_ent_adjust_context_without_monitor,
            .queryEntitlementBoolean = rv_ent_query_boolean,
            .queryEntitlementBooleanWithProc = rv_ent_query_boolean_with_proc,
            .queryEntitlementString = rv_ent_query_string,
            .queryEntitlementStringWithProc = rv_ent_query_string_with_proc,
            .copyEntitlementAsOSObject = rv_ent_copy_as_object,
            .copyEntitlementAsOSObjectWithProc = rv_ent_copy_as_object_with_proc,
        },
};

/*
 * The trust cache a cdhash is in, for the MAC policy (RavynImage4Policy.c):
 * static caches first, as query does. Returns the cache's type, or
 * kTCTypeInvalid when no cache holds the cdhash.
 */
TCType_t rv_image4_lookup(const uint8_t cdhash[RVTC_HASH_SIZE])
{
    TrustCacheQueryToken_t token;
    TCReturn_t result = rv_tc_query(NULL, kTCQueryTypeAll, cdhash, &token);

    if (result.error != kTCReturnSuccess || token.trustCache == NULL) {
        return kTCTypeInvalid;
    }
    return token.trustCache->type;
}

void rv_image4_hex(char *out, const uint8_t *bytes, size_t count)
{
    rv_hex(out, bytes, count);
}

int rv_image4_register(void)
{
    img4_interface_register(&rv_image4_interface);
    amfi_interface_register(&rv_amfi_interface);
    return rv_image4_policy_register();
}
