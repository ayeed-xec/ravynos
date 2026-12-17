// SPDX-License-Identifier: BSD-2-Clause
// Copyright (c) 2026 The ravynOS Authors

// The headers `rv availability` writes from AvailabilityVersions' templates
// and release table: the numbers of the releases, and the macros that mark a
// declaration, each taking as many platforms as the table has.

#include <Availability.h>
#include <AvailabilityMacros.h>
#include <os/availability.h>

#if __MAC_10_4 != 1040 || __MAC_10_15 != 101500 || __MAC_14_3 != 140300
#error "macOS release numbers"
#endif
#if __IPHONE_17_3 != 170300 || __WATCHOS_10_3 != 100300 || __TVOS_17_3 != 170300
#error "release numbers of the other platforms"
#endif
#if MAC_OS_X_VERSION_10_9 != 1090 || MAC_OS_VERSION_13_0 != 130000
#error "the older names of the macOS releases"
#endif
// The newest release Apple's published table has.
#if __MAC_OS_X_VERSION_MAX_ALLOWED != __MAC_14_3
#error "the newest macOS release of the table"
#endif
// The deployment target the tree builds for is newer than any of them.
#if __MAC_OS_X_VERSION_MIN_REQUIRED < __MAC_14_3
#error "the deployment target comes from the compiler"
#endif

extern int a(void) __OSX_AVAILABLE_STARTING(__MAC_10_4, __IPHONE_2_0);
extern int b(void) API_AVAILABLE(macos(10.12), ios(10.0), tvos(10.0), watchos(3.0));
extern int c(void) API_DEPRECATED("gone", macos(10.4, 10.12), ios(2.0, 10.0));
extern int d(void) API_DEPRECATED_WITH_REPLACEMENT("b", macos(10.4, 10.12));
// bridgeos is left out: the table has it, but this clang has no such platform.
extern int e(void) API_UNAVAILABLE(ios, tvos, watchos, visionos, driverkit);
extern int f(void) __API_AVAILABLE(macos(11.0)) __API_UNAVAILABLE(ios);
API_AVAILABLE_BEGIN(macos(12.0))
extern int g(void);
API_AVAILABLE_END

int use(void);
int use(void)
{
    return a() + b() + e() + f() + g();
}
