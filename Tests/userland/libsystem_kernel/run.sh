#!/usr/bin/env bash
# SPDX-License-Identifier: BSD-2-Clause
# Copyright (c) 2026 The ravynOS Authors
#
# Builds the libsyscall component for x86_64 and arm64 and, for each, checks
# that libsystem_kernel.dylib:
#
#   1. has Apple's identity: LC_ID_DYLIB /usr/lib/system/libsystem_kernel.dylib,
#      current version 12377.121.6 (xnu's), compatibility version 1.0.0, and
#      LC_SUB_FRAMEWORK naming its umbrella, System;
#   2. loads no other library, as Apple's does not;
#   3. has no undefined symbol: every stub, wrapper and mig client is in it;
#   4. exports the calls libSystem's other members make into it: the system
#      calls (open, write and their $NOCANCEL forms), Mach messaging and task
#      calls, and mach_task_self_;
#   5. defines _mach_errors, the table mach_error_string() reads, which needs
#      the USB and FireWire error codes of IOUSBFamily's and
#      IOFireWireFamily's headers (ADR-89).
#
# rv test sets RV to the rv that runs this script. Each run builds into a new
# directory under tests/ in RV_BUILD_DIR (default: the generated build/) and
# deletes nothing (AGENTS.md).

set -euo pipefail

here=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd -P)
root=$(cd "$here/../../.." && pwd -P)
tests="${RV_BUILD_DIR:-$root/build}/tests"
mkdir -p "$tests"
out=$(mktemp -d "$tests/libsystem_kernel.XXXXXX")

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
    grep -A5 'cmd LC_ID_DYLIB' <<<"$headers" | grep -q 'name /usr/lib/system/libsystem_kernel.dylib ' &&
        grep -A5 'cmd LC_ID_DYLIB' <<<"$headers" | grep -q 'current version 12377.121.6' &&
        grep -A5 'cmd LC_ID_DYLIB' <<<"$headers" | grep -q 'compatibility version 1.0.0' &&
        grep -A3 'cmd LC_SUB_FRAMEWORK' <<<"$headers" | grep -q 'umbrella System '
}

# loads_nothing <dylib>
loads_nothing() {
    ! llvm-objdump --macho --private-headers "$1" | grep -E 'cmd LC_(LOAD|REEXPORT|LOAD_WEAK)_DYLIB'
}

# nothing_undefined <dylib>
nothing_undefined() {
    [ -z "$(llvm-nm -u "$1")" ]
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
    if ! RV_BUILD_DIR=$out "$RV" --root "$root" build -t "$arch-ravynos" libsyscall >"$out/$arch.log" 2>&1; then
        tail -n 20 "$out/$arch.log" >&2
        echo "libsystem_kernel: rv build -t $arch-ravynos failed" >&2
        failed=$((failed + 5))
        continue
    fi
    dylib=$out/$arch-ravynos/libsyscall/libsystem_kernel.dylib
    check "$arch: identity" identity "$dylib"
    check "$arch: loads no library" loads_nothing "$dylib"
    check "$arch: no undefined symbol" nothing_undefined "$dylib"
    check "$arch: system call and Mach exports" exports "$dylib" \
        _open "_open\$NOCANCEL" _write "_write\$NOCANCEL" _mach_msg _task_info \
        _mach_task_self_ _mach_error_string _mach_error_type
    check "$arch: _mach_errors" exports "$dylib" __mach_errors
done

echo "libsystem_kernel: $passed passed, $failed failed"
