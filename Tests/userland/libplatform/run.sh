#!/usr/bin/env bash
# SPDX-License-Identifier: BSD-2-Clause
# Copyright (c) 2026 The ravynOS Authors
#
# Builds the libplatform component for x86_64 and arm64 and, for each, checks
# that libsystem_platform.dylib:
#
#   1. has Apple's identity: LC_ID_DYLIB /usr/lib/system/libsystem_platform.dylib,
#      current version 375.120.2 (the vendor pin's), compatibility version
#      1.0.0, and LC_SUB_FRAMEWORK naming its umbrella, System;
#   2. links libsystem_kernel (imports resolve there; the upward edge became
#      an ordinary dependency, GAP-66, ADR-101);
#   3. exports the string primitives, atomics and the lock, semaphore and
#      alloc-once functions libpthread imports
#      (_platform_memmove, _platform_bzero, _platform_memcmp, _platform_strlen,
#      _platform_strlcpy, _platform_strlcat, _platform_strcmp, _platform_strncmp,
#      _platform_strnlen, _platform_strstr, _platform_memset_pattern4),
#      _simple_getenv, and the bit helpers ffsll/flsll;
#   4. exports the timingsafe enable/restore pair the tree defines for the
#      architecture.
#
# rv test sets RV to the rv that runs this script. Each run builds into a new
# directory under tests/ in RV_BUILD_DIR (default: the generated build/) and
# deletes nothing (AGENTS.md).

set -euo pipefail

here=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd -P)
root=$(cd "$here/../../.." && pwd -P)
tests="${RV_BUILD_DIR:-$root/build}/tests"
mkdir -p "$tests"
out=$(mktemp -d "$tests/libplatform.XXXXXX")

passed=0
failed=0
check() {
    local what=$1
    shift
    if "$@" >"$out/check.log" 2>&1; then
        passed=$((passed + 1))
    else
        failed=$((failed + 1))
        echo "FAIL: $what" >&2
        head -n 20 "$out/check.log" >&2
    fi
}

# identity <dylib>
identity() {
    local headers
    headers=$(llvm-objdump --macho --private-headers "$1")
    grep -A5 'cmd LC_ID_DYLIB' <<<"$headers" | grep -q 'name /usr/lib/system/libsystem_platform.dylib ' &&
        grep -A5 'cmd LC_ID_DYLIB' <<<"$headers" | grep -q 'current version 375.120.2' &&
        grep -A5 'cmd LC_ID_DYLIB' <<<"$headers" | grep -q 'compatibility version 1.0.0' &&
        grep -A3 'cmd LC_SUB_FRAMEWORK' <<<"$headers" | grep -q 'umbrella System '
}

# links_kernel <dylib>
links_kernel() {
    llvm-objdump --macho --private-headers "$1" |
        grep -A3 'cmd LC_LOAD_DYLIB' |
        grep -q 'name /usr/lib/system/libsystem_kernel.dylib '
}

# exports <dylib> <symbol>...
exports() {
    local dylib=$1 defined symbol
    shift
    defined=$(llvm-nm -gUj "$dylib")
    for symbol in "$@"; do
        if ! grep -qxF -- "$symbol" <<<"$defined"; then
            echo "missing export: $symbol"
            return 1
        fi
    done
}

for arch in x86_64 arm64; do
    if ! RV_BUILD_DIR=$out "$RV" --root "$root" build -t "$arch-ravynos" libplatform >"$out/$arch.log" 2>&1; then
        tail -n 20 "$out/$arch.log" >&2
        echo "libplatform: rv build -t $arch-ravynos failed" >&2
        failed=$((failed + 4))
        continue
    fi
    dylib=$out/$arch-ravynos/libplatform/libsystem_platform.dylib
    check "$arch: identity" identity "$dylib"
    check "$arch: links libsystem_kernel" links_kernel "$dylib"
    check "$arch: string and atomic exports" exports "$dylib" \
        __platform_memmove __platform_bzero __platform_memcmp __platform_strlen \
        __platform_strlcpy __platform_strlcat __platform_strcmp __platform_strncmp \
        __platform_strnlen __platform_strstr __platform_memset_pattern4 \
        __simple_getenv _ffsll _flsll _os_unfair_lock_lock_with_options \
        __os_semaphore_wait __os_semaphore_signal __os_alloc_once
    check "$arch: timingsafe exports" exports "$dylib" \
        _timingsafe_enable_if_supported _timingsafe_restore_if_supported
done

echo "libplatform: $passed passed, $failed failed"
