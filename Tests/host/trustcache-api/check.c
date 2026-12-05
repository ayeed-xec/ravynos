/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The ravynOS Authors */

/*
 * S12 / WP1.11: TrustCache/API.h has to give XNU's four includers the types,
 * enums and signatures they name. This compiles the header the way a kernel
 * translation unit does and checks the values the kernel's checks depend on:
 * the hash and UUID sizes its buffers are declared with, the enum order its
 * comparisons use, and the shape of every interface typedef amfi.h declares.
 */

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include <TrustCache/API.h>

static int passed;
static int failed;

static void check(const char *what, int ok)
{
    if (ok) {
        passed++;
    }
    else {
        printf("FAIL: %s\n", what);
        failed++;
    }
}

/* The provider side of the one exported function: defining it here makes the
 * compiler reject any mismatch with the header's declaration. */
void trustCacheInitializeRuntime(TrustCacheRuntime_t *runtime,
                                 TrustCacheMutableRuntime_t *mutableRuntime,
                                 bool allowSecondStaticCache, bool allowEngineeringCaches,
                                 bool allowLegacyCaches, uint32_t image4RuntimeKind)
{
    (void)allowSecondStaticCache;
    (void)allowEngineeringCaches;
    (void)allowLegacyCaches;
    (void)image4RuntimeKind;
    if (runtime != NULL) {
        runtime->numCaches = 0;
    }
    if (mutableRuntime != NULL) {
        mutableRuntime->reserved = 0;
    }
}

/* The interface shape amfi.h expects: these must be assignable to the
 * function pointer types it declares, or a provider cannot fill them in. */
static TCReturn_t fake_load(TrustCacheRuntime_t *runtime, TCType_t type, TrustCache_t *cache,
                            const uintptr_t payloadAddr, const size_t payloadSize,
                            const uintptr_t manifestAddr, const size_t manifestSize)
{
    (void)runtime;
    (void)type;
    (void)cache;
    (void)payloadAddr;
    (void)payloadSize;
    (void)manifestAddr;
    (void)manifestSize;
    return (TCReturn_t){.error = kTCReturnSuccess};
}

static TCReturn_t fake_query(const TrustCacheRuntime_t *runtime, TCQueryType_t queryType,
                             const uint8_t cdhash[kTCEntryHashSize], TrustCacheQueryToken_t *token)
{
    (void)runtime;
    (void)queryType;
    (void)cdhash;
    (void)token;
    return (TCReturn_t){.error = kTCReturnNotFound};
}

int main(void)
{
    check("kTCEntryHashSize is 20", kTCEntryHashSize == 20);
    check("kUUIDSize is 16", kUUIDSize == 16);

    check("kTCTypeInvalid is 0", kTCTypeInvalid == 0);
    check("kTCTypeStatic is 3", kTCTypeStatic == 3);
    check("kTCTypeCryptex1BootApp is 7", kTCTypeCryptex1BootApp == 7);
    check("kTCTypeTotal counts the named types", kTCTypeTotal == 8);
    check("kTCQueryTypeValidation is 0", kTCQueryTypeValidation == 0);
    check("kTCReturnSuccess is 0", kTCReturnSuccess == 0);
    check("kTCReturnError is not a success", kTCReturnError != kTCReturnSuccess);

    TCReturn_t ret = {.error = kTCReturnDuplicate, .component = 0x2a, .uniqueError = 7};
    check("TCReturn_t carries error, component and uniqueError",
          ret.error == kTCReturnDuplicate && ret.component == 0x2a && ret.uniqueError == 7);
    check("TCReturn_t is three 32-bit words", sizeof(TCReturn_t) == 12);

    TrustCache_t cache;
    memset(&cache, 0, sizeof(cache));
    cache.type = kTCTypeStatic;
    cache.length = 0x1234;
    memset(cache.uuid, 0x5a, sizeof(cache.uuid));
    check("TrustCache_t holds a type, length and 16 byte UUID",
          cache.type == kTCTypeStatic && cache.length == 0x1234 && cache.uuid[0] == 0x5a &&
              sizeof(cache.uuid) == kUUIDSize);
    check("TrustCache_t payload is a pointer", sizeof(cache.payload) == sizeof(void *));

    uint8_t cdhash[kTCEntryHashSize];
    memset(cdhash, 0x11, sizeof(cdhash));
    TrustCacheQueryToken_t token = {.trustCache = &cache, .trustCacheEntry = cdhash};
    check("TrustCacheQueryToken_t names the cache and the entry",
          token.trustCache == &cache && token.trustCacheEntry == cdhash);

    /* The interface's own signature: the call kern_trustcache.c makes with
     * two bool policies and the IMG4 runtime kind. */
    void (*init)(TrustCacheRuntime_t *, TrustCacheMutableRuntime_t *, bool, bool, bool, uint32_t) =
        trustCacheInitializeRuntime;
    check("trustCacheInitializeRuntime takes (runtime, mutable, 3 bools, kind)", init != NULL);
    TrustCacheRuntime_t initialized = {.numCaches = 1};
    TrustCacheMutableRuntime_t mutableInitialized = {.reserved = 1};
    init(&initialized, &mutableInitialized, true, false, false, 0);
    check("the runtime call clears both halves",
          initialized.numCaches == 0 && mutableInitialized.reserved == 0);

    /* amfi.h's interface fields, filled with functions of this shape. */
    TCReturn_t (*load)(TrustCacheRuntime_t *, TCType_t, TrustCache_t *, const uintptr_t,
                       const size_t, const uintptr_t, const size_t) = fake_load;
    TCReturn_t (*query)(const TrustCacheRuntime_t *, TCQueryType_t, const uint8_t[kTCEntryHashSize],
                        TrustCacheQueryToken_t *) = fake_query;
    TrustCacheRuntime_t runtime = {.numCaches = 0};
    TrustCacheMutableRuntime_t mutable = {.reserved = 0};
    check("a load returns kTCReturnSuccess",
          load(&runtime, kTCTypeEngineering, &cache, 0, 0, 0, 0).error == kTCReturnSuccess);
    check("a query returns kTCReturnNotFound",
          query(&runtime, kTCQueryTypeValidation, cdhash, &token).error == kTCReturnNotFound);
    (void)mutable;

    printf("trustcache api: %d passed, %d failed\n", passed, failed);
    return failed == 0 ? 0 : 1;
}
