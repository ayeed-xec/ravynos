#!/usr/bin/env bash
# SPDX-License-Identifier: BSD-2-Clause
# Copyright (c) 2026 The ravynOS Authors
#
# libup depends on liblo, and liblo links libup upward. A build that succeeds
# must leave liblo with an LC_LOAD_UPWARD_DYLIB for libup's install name.
# ld64.lld accepts -upward_library but ignores it, so until rv links upward
# with Apple ld64 (stage 1, W1) the build must stop at E-NOT-BUILT S02 rather
# than write a liblo without that load command.
#
# rv test sets RV to the rv that runs this script.

set -euo pipefail

root=$(cd "$(dirname "${BASH_SOURCE[0]}")/../../.." && pwd -P)
mkdir -p "$root/build/rv-tests"
tree=$(mktemp -d "$root/build/rv-tests/upward-link.XXXXXX")
cp -R "$root/Tests/rv/upward-link/." "$tree"

outcomes=()
for arch in x86_64 arm64; do
    code=0
    out=$("$RV" --root "$tree" build -t "$arch-ravynos" libup 2>&1) || code=$?
    printf '%s\n' "$out"
    case $code in
    0)
        lib="$tree/build/$arch-ravynos/liblo/liblo.dylib"
        upward=$(llvm-objdump --macho --private-headers "$lib" | {
            cmd=""
            while read -r key value _; do
                case $key in
                cmd) cmd=$value ;;
                name) [ "$cmd" != LC_LOAD_UPWARD_DYLIB ] || printf '%s\n' "$value" ;;
                esac
            done
        })
        if [ "$upward" != /usr/lib/system/libup.dylib ]; then
            echo "upward-link: $arch-ravynos liblo has no LC_LOAD_UPWARD_DYLIB for libup (got: ${upward:-none})" >&2
            exit 1
        fi
        outcomes+=("$arch linked upward")
        ;;
    3)
        if ! grep -q '^error: E-NOT-BUILT S02: liblo links libup upward' <<<"$out"; then
            echo "upward-link: $arch-ravynos stopped at E-NOT-BUILT for another reason" >&2
            exit 1
        fi
        if [ -e "$tree/build/$arch-ravynos/liblo/liblo.dylib" ]; then
            echo "upward-link: $arch-ravynos wrote liblo before refusing its upward link" >&2
            exit 1
        fi
        outcomes+=("$arch E-NOT-BUILT S02")
        ;;
    *)
        echo "upward-link: rv build -t $arch-ravynos libup exited $code" >&2
        exit 1
        ;;
    esac
done
echo "upward-link: checked on 2 targets: ${outcomes[*]}"
