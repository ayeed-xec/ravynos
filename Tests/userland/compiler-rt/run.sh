#!/usr/bin/env bash
# SPDX-License-Identifier: BSD-2-Clause
# Copyright (c) 2026 The ravynOS Authors
#
# Builds the compiler-rt component for x86_64 and arm64 and, for each, checks
# that libcompiler_rt.dylib:
#
#   1. has Apple's identity: LC_ID_DYLIB /usr/lib/system/libcompiler_rt.dylib,
#      current version 21.1.6, compatibility version 1.0.0, and LC_SUB_FRAMEWORK
#      naming its umbrella, System;
#   2. links libsystem_platform;
#   3. exports the compiler builtins for integer arithmetic, floating point,
#      complex arithmetic and bit counting (ADR-105).
#
# rv test sets RV to the rv that runs this script. Each run builds into a new
# directory under tests/ in RV_BUILD_DIR and deletes nothing (AGENTS.md).

set -euo pipefail

here=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd -P)
root=$(cd "$here/../../.." && pwd -P)
tests="${RV_BUILD_DIR:-$root/build}/tests"
mkdir -p "$tests"
out=$(mktemp -d "$tests/compiler-rt.XXXXXX")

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
    grep -A5 'cmd LC_ID_DYLIB' <<<"$headers" | grep -q 'name /usr/lib/system/libcompiler_rt.dylib ' &&
        grep -A5 'cmd LC_ID_DYLIB' <<<"$headers" | grep -q 'current version 21.1.6' &&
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
    if ! RV_BUILD_DIR=$out "$RV" --root "$root" build -t "$arch-ravynos" compiler-rt >"$out/$arch.log" 2>&1; then
        tail -n 20 "$out/$arch.log" >&2
        echo "compiler-rt: rv build -t $arch-ravynos failed" >&2
        failed=$((failed + 3))
        continue
    fi
    dylib=$out/$arch-ravynos/compiler-rt/libcompiler_rt.dylib
    check "$arch: identity" identity "$dylib"
    check "$arch: links libsystem_platform" links_platform "$dylib"
    extra=()
    if [ "$arch" = x86_64 ]; then
        extra=(___floatundixf ___fixxfdi ___powixf2)
    fi
    check "$arch: compiler builtins exports" exports "$dylib" \
        ___adddf3 ___divti3 ___udivdi3 ___muldc3 ___extendsfdf2 \
        ___truncdfsf2 ___fixdfdi ___floatsisf ___popcountdi2 ___clzsi2 \
        "${extra[@]}"
done

echo "compiler-rt: $passed passed, $failed failed"
