#!/usr/bin/env bash
# SPDX-License-Identifier: BSD-2-Clause
# Copyright (c) 2026 The ravynOS Authors
#
# Builds the libmalloc component for x86_64 and arm64 and, for each, checks
# that libsystem_malloc.dylib:
#
#   1. has Apple's identity: LC_ID_DYLIB /usr/lib/system/libsystem_malloc.dylib,
#      current version 812.100.31 (the vendor pin's), compatibility version
#      1.0.0, and LC_SUB_FRAMEWORK naming its umbrella, System;
#   2. links libsystem_kernel, libsystem_platform, libsystem_pthread and
#      libcorecrypto (the SHA-256 that xzone_malloc.c's bucketing keys use);
#   3. exports the malloc entry points and the zone API.
#
# rv test sets RV to the rv that runs this script. Each run builds into a new
# directory under tests/ in RV_BUILD_DIR and deletes nothing (AGENTS.md).

set -euo pipefail

here=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd -P)
root=$(cd "$here/../../.." && pwd -P)
tests="${RV_BUILD_DIR:-$root/build}/tests"
mkdir -p "$tests"
out=$(mktemp -d "$tests/libmalloc.XXXXXX")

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

identity() {
    local headers
    headers=$(llvm-objdump --macho --private-headers "$1")
    grep -A5 'cmd LC_ID_DYLIB' <<<"$headers" | grep -q 'name /usr/lib/system/libsystem_malloc.dylib ' &&
        grep -A5 'cmd LC_ID_DYLIB' <<<"$headers" | grep -q 'current version 812.100.31' &&
        grep -A5 'cmd LC_ID_DYLIB' <<<"$headers" | grep -q 'compatibility version 1.0.0' &&
        grep -A3 'cmd LC_SUB_FRAMEWORK' <<<"$headers" | grep -q 'umbrella System '
}

links_lower() {
    local headers
    headers=$(llvm-objdump --macho --private-headers "$1")
    for lib in libsystem_kernel libsystem_platform libsystem_pthread; do
        grep -A3 'cmd LC_LOAD_DYLIB' <<<"$headers" |
            grep -q "name /usr/lib/system/$lib.dylib "
    done &&
        grep -A3 'cmd LC_LOAD_DYLIB' <<<"$headers" |
        grep -q 'name /usr/lib/libcorecrypto.dylib '
}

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
    if ! RV_BUILD_DIR=$out "$RV" --root "$root" build -t "$arch-ravynos" libmalloc >"$out/$arch.log" 2>&1; then
        tail -n 20 "$out/$arch.log" >&2
        echo "libmalloc: rv build -t $arch-ravynos failed" >&2
        failed=$((failed + 3))
        continue
    fi
    dylib=$out/$arch-ravynos/libmalloc/libsystem_malloc.dylib
    check "$arch: identity" identity "$dylib"
    check "$arch: links libsystem_kernel, libsystem_platform, libsystem_pthread and libcorecrypto" links_lower "$dylib"
    check "$arch: allocator exports" exports "$dylib" \
        _malloc _free _calloc _realloc _malloc_size _posix_memalign \
        _malloc_default_zone _malloc_zone_malloc _malloc_zone_free \
        _malloc_create_zone _malloc_destroy_zone
done

echo "libmalloc: $passed passed, $failed failed"
