#!/usr/bin/env bash
# SPDX-License-Identifier: BSD-2-Clause
# Copyright (c) 2026 The ravynOS Authors
#
# Builds the libpthread component for x86_64 and arm64 and, for each, checks
# that libsystem_pthread.dylib:
#
#   1. has Apple's identity: LC_ID_DYLIB /usr/lib/system/libsystem_pthread.dylib,
#      current version 539.100.4 (the vendor pin's), compatibility version
#      1.0.0, and LC_SUB_FRAMEWORK naming its umbrella, System;
#   2. links libsystem_kernel and libsystem_platform (ADR-101: the upward edges
#      became ordinary dependencies, GAP-66);
#   3. exports the pthread entry points, the mutex/cond/rwlock API and the
#      clean-room thread-self-restrict pair (ADR-102).
#
# rv test sets RV to the rv that runs this script. Each run builds into a new
# directory under tests/ in RV_BUILD_DIR and deletes nothing (AGENTS.md).

set -euo pipefail

here=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd -P)
root=$(cd "$here/../../.." && pwd -P)
tests="${RV_BUILD_DIR:-$root/build}/tests"
mkdir -p "$tests"
out=$(mktemp -d "$tests/libpthread.XXXXXX")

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
    grep -A5 'cmd LC_ID_DYLIB' <<<"$headers" | grep -q 'name /usr/lib/system/libsystem_pthread.dylib ' &&
        grep -A5 'cmd LC_ID_DYLIB' <<<"$headers" | grep -q 'current version 539.100.4' &&
        grep -A5 'cmd LC_ID_DYLIB' <<<"$headers" | grep -q 'compatibility version 1.0.0' &&
        grep -A3 'cmd LC_SUB_FRAMEWORK' <<<"$headers" | grep -q 'umbrella System '
}

links_lower() {
    local headers
    headers=$(llvm-objdump --macho --private-headers "$1")
    grep -A3 'cmd LC_LOAD_DYLIB' <<<"$headers" |
        grep -q 'name /usr/lib/system/libsystem_kernel.dylib ' &&
        grep -A3 'cmd LC_LOAD_DYLIB' <<<"$headers" |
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
    if ! RV_BUILD_DIR=$out "$RV" --root "$root" build -t "$arch-ravynos" libpthread >"$out/$arch.log" 2>&1; then
        tail -n 20 "$out/$arch.log" >&2
        echo "libpthread: rv build -t $arch-ravynos failed" >&2
        failed=$((failed + 3))
        continue
    fi
    dylib=$out/$arch-ravynos/libpthread/libsystem_pthread.dylib
    check "$arch: identity" identity "$dylib"
    check "$arch: links libsystem_kernel and libsystem_platform" links_lower "$dylib"
    check "$arch: pthread exports" exports "$dylib" \
        _pthread_create _pthread_join _pthread_mutex_lock _pthread_mutex_unlock \
        _pthread_cond_wait _pthread_rwlock_rdlock _pthread_key_create \
        _os_thread_self_restrict_rwx_is_supported \
        _os_thread_self_restrict_rwx_to_rx _os_thread_self_restrict_rwx_to_rw
done

echo "libpthread: $passed passed, $failed failed"
