#!/usr/bin/env bash
# SPDX-License-Identifier: BSD-2-Clause
# Copyright (c) 2026 The ravynOS Authors
#
# Builds the Libc component for x86_64 and arm64 and, for each, checks that
# libsystem_c.dylib:
#
#   1. has Apple's identity: LC_ID_DYLIB /usr/lib/system/libsystem_c.dylib,
#      current version 1752.120.2, compatibility version 1.0.0, and
#      LC_SUB_FRAMEWORK naming its umbrella, System;
#   2. imports only symbols the sibling libsystem_* libraries export
#      (libsystem_kernel, libsystem_platform, libsystem_pthread,
#      libsystem_malloc, libsystem_blocks);
#   3. exports the fixed list of string and wide-string functions the
#      manifest's source subset defines (ADR-99).
#
# rv test sets RV to the rv that runs this script. Each run builds into a new
# directory under tests/ in RV_BUILD_DIR (default: the generated build/) and
# deletes nothing (AGENTS.md).

set -euo pipefail

here=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd -P)
root=$(cd "$here/../../.." && pwd -P)
tests="${RV_BUILD_DIR:-$root/build}/tests"
mkdir -p "$tests"
out=$(mktemp -d "$tests/libsystem_c.XXXXXX")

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
    grep -A5 'cmd LC_ID_DYLIB' <<<"$headers" | grep -q 'name /usr/lib/system/libsystem_c.dylib ' &&
        grep -A5 'cmd LC_ID_DYLIB' <<<"$headers" | grep -q 'current version 1752.120.2' &&
        grep -A5 'cmd LC_ID_DYLIB' <<<"$headers" | grep -q 'compatibility version 1.0.0' &&
        grep -A3 'cmd LC_SUB_FRAMEWORK' <<<"$headers" | grep -q 'umbrella System '
}

# imports_only_siblings <dylib> <sibling>...
imports_only_siblings() {
    local dylib=$1 exported symbol rc=0
    shift
    exported=$(for lib in "$@"; do llvm-nm -gUj "$lib"; done | sort -u)
    while read -r symbol; do
        [ -n "$symbol" ] || continue
        if ! grep -qxF -- "$symbol" <<<"$exported"; then
            echo "unresolved: $symbol"
            rc=1
        fi
    done < <(llvm-nm -u "$dylib" | awk '{print $NF}')
    return $rc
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
    if ! RV_BUILD_DIR=$out "$RV" --root "$root" build -t "$arch-ravynos" \
            Libc libplatform libpthread libmalloc libclosure libsyscall >"$out/$arch.log" 2>&1; then
        tail -n 20 "$out/$arch.log" >&2
        echo "libsystem_c: rv build -t $arch-ravynos failed" >&2
        failed=$((failed + 3))
        continue
    fi
    dylib=$out/$arch-ravynos/Libc/libsystem_c.dylib
    check "$arch: identity" identity "$dylib"
    check "$arch: imports only sibling exports" imports_only_siblings "$dylib" \
        "$out/$arch-ravynos/libsyscall/libsystem_kernel.dylib" \
        "$out/$arch-ravynos/libplatform/libsystem_platform.dylib" \
        "$out/$arch-ravynos/libpthread/libsystem_pthread.dylib" \
        "$out/$arch-ravynos/libmalloc/libsystem_malloc.dylib" \
        "$out/$arch-ravynos/libclosure/libsystem_blocks.dylib"
    check "$arch: string exports" exports "$dylib" \
        _memmem _rindex _stpcpy _stpncpy _strcat _strcspn _strdup \
        _strncat _strndup _strnstr _strpbrk _strsep _strspn _strtok _strtok_r \
        _swab _timingsafe_bcmp _wcscmp _wcslen _wmemcpy _wmemmove
done

echo "libsystem_c: $passed passed, $failed failed"
