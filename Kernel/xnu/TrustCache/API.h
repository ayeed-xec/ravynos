/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The ravynOS Authors */

/*
 * TrustCache/API.h - what the trust cache implementation must provide to XNU
 * (S12, WP1.11). The tree includes this header from bsd/sys/trust_caches.h,
 * osfmk/vm/pmap_cs.h and libkern/libkern/amfi/amfi.h, and bsd/kern/
 * kern_trustcache.c drives everything through it, so the names and the
 * signatures below are the ones those four read.
 *
 * This is not Apple's upstream header. It declares the surface the vendored
 * kernel uses and nothing more: TCQueryType_t names one value because no
 * caller in the tree passes another, and the runtime structs carry only the
 * members kern_trustcache.c touches. Widen them when a caller needs more.
 */

#ifndef _TRUSTCACHE_API_H_
#define _TRUSTCACHE_API_H_

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* A cdhash is SHA-256's 20 byte prefix; a UUID is 16 bytes. */
#define kTCEntryHashSize 20
#ifndef kUUIDSize
#define kUUIDSize 16
#endif

/* Bit field: what a cache may vouch for. kTCCapabilityNone is "nothing". */
typedef uint64_t TCCapabilities_t;
enum {
    kTCCapabilityNone = 0,
};

/* Where a cache came from. The order is the order the checks use: static
 * caches are trusted first, the Cryptex1 pair carry the boot OS and boot app. */
typedef enum {
    kTCTypeInvalid = 0,
    kTCTypeLTRS,
    kTCTypeDTRS,
    kTCTypeStatic,
    kTCTypeEngineering,
    kTCTypeLegacy,
    kTCTypeCryptex1BootOS,
    kTCTypeCryptex1BootApp,
    kTCTypeTotal,
} TCType_t;

/* What a query matches on. */
typedef enum {
    kTCQueryTypeValidation = 0,
    kTCQueryTypeTotal,
} TCQueryType_t;

/* Why an operation stopped. kTCReturnError is the catch-all. */
typedef enum {
    kTCReturnSuccess = 0,
    kTCReturnInvalidParam,
    kTCReturnNotFound,
    kTCReturnDuplicate,
    kTCReturnOutOfMemory,
    kTCReturnUniqueError,
    kTCReturnError,
} TCReturnError_t;

/* What every interface call returns. component names the failing part of the
 * operation and uniqueError carries the component's own code. */
typedef struct TCReturn {
    TCReturnError_t error;
    uint32_t component;
    uint32_t uniqueError;
} TCReturn_t;

/* One loaded cache. The payload is the signed trust cache image itself; it is
 * read in place, so it must stay mapped for the cache's lifetime. */
typedef struct TrustCache {
    TCType_t type;
    uint32_t length;
    uint8_t uuid[kUUIDSize];
    const uint8_t *payload;
} TrustCache_t;

/* The set of caches loaded so far. The runtime is fixed at
 * trustCacheInitializeRuntime; the mutable half is what later loads change. */
typedef struct TrustCacheRuntime {
    uint32_t numCaches;
} TrustCacheRuntime_t;

typedef struct TrustCacheMutableRuntime {
    uint32_t reserved;
} TrustCacheMutableRuntime_t;

/* What a query found: the cache that vouched and the entry inside it. */
typedef struct TrustCacheQueryToken {
    const TrustCache_t *trustCache;
    const void *trustCacheEntry;
} TrustCacheQueryToken_t;

/*
 * Sets up both halves of the runtime and records the policy this boot allows:
 * a second static cache, engineering caches and legacy caches. image4RuntimeKind
 * is the IMG4_RUNTIME_* value the caller booted with.
 */
void trustCacheInitializeRuntime(TrustCacheRuntime_t *runtime,
                                 TrustCacheMutableRuntime_t *mutableRuntime,
                                 bool allowSecondStaticCache, bool allowEngineeringCaches,
                                 bool allowLegacyCaches, uint32_t image4RuntimeKind);

#ifdef __cplusplus
}
#endif

#endif /* _TRUSTCACHE_API_H_ */
