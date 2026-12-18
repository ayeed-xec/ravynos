#!/usr/bin/env bash
# SPDX-License-Identifier: BSD-2-Clause
# Copyright (c) 2026 The ravynOS Authors
#
# Builds the libclosure component for x86_64 and arm64 and, for each, checks
# that libsystem_blocks.dylib:
#
#   1. has Apple's identity: LC_ID_DYLIB /usr/lib/system/libsystem_blocks.dylib,
#      current version 96.0.0, compatibility version 1.0.0, and LC_SUB_FRAMEWORK
#      naming its umbrella, System;
#   2. links libsystem_platform;
#   3. exports the Blocks runtime, the byref helpers, and the six NSBlock class
#      names the compiler emits as a block's isa (Blocks.alias, ADR-104).
#
# rv test sets RV to the rv that runs this script. Each run builds into a new
# directory under tests/ in RV_BUILD_DIR and deletes nothing (AGENTS.md).

set -euo pipefail

here=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd -P)
root=$(cd "$here/../../.." && pwd -P)
tests="${RV_BUILD_DIR:-$root/build}/tests"
mkdir -p "$tests"
out=$(mktemp -d "$tests/libclosure.XXXXXX")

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
    grep -A5 'cmd LC_ID_DYLIB' <<<"$headers" | grep -q 'name /usr/lib/system/libsystem_blocks.dylib ' &&
        grep -A5 'cmd LC_ID_DYLIB' <<<"$headers" | grep -q 'current version 96.0.0' &&
        grep -A5 'cmd LC_ID_DYLIB' <<<"$headers" | grep -q 'compatibility version 1.0.0' &&
        grep -A3 'cmd LC_SUB_FRAMEWORK' <<<"$headers" | grep -q 'umbrella System '
}

links_platform() {
    llvm-objdump --macho --private-headers "$1" |
        grep -A3 'cmd LC_LOAD_DYLIB' |
        grep -q 'name /usr/lib/system/libsystem_platform.dylib '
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
    if ! RV_BUILD_DIR=$out "$RV" --root "$root" build -t "$arch-ravynos" libclosure >"$out/$arch.log" 2>&1; then
        tail -n 20 "$out/$arch.log" >&2
        echo "libclosure: rv build -t $arch-ravynos failed" >&2
        failed=$((failed + 3))
        continue
    fi
    dylib=$out/$arch-ravynos/libclosure/libsystem_blocks.dylib
    check "$arch: identity" identity "$dylib"
    check "$arch: links libsystem_platform" links_platform "$dylib"
    check "$arch: Blocks runtime and NSBlock class exports" exports "$dylib" \
        __Block_copy __Block_release __Block_object_assign __Block_object_dispose \
        __Block_use_RR2 __Block_layout \
        __NSConcreteStackBlock __NSConcreteMallocBlock __NSConcreteAutoBlock \
        __NSConcreteFinalizingBlock __NSConcreteGlobalBlock \
        __NSConcreteWeakBlockVariable
done

echo "libclosure: $passed passed, $failed failed"
