#!/usr/bin/env bash
# SPDX-License-Identifier: BSD-2-Clause
# Copyright (c) 2026 The ravynOS Authors
#
# libuser depends on libbase, both in the foundation layer. rv builds the pair
# from a fresh copy of this directory for both Darwin targets; its Mach-O
# assertion runs after each link. header-edit and unselected-target build the
# same two components.
#
# rv test sets RV to the rv that runs this script.
#
# Each run copies its tree to a new directory under rv-tests/ in RV_BUILD_DIR
# (default: the generated build/) and deletes nothing (AGENTS.md), so runs
# accumulate there.

set -euo pipefail

root=$(cd "$(dirname "${BASH_SOURCE[0]}")/../../.." && pwd -P)
tests="${RV_BUILD_DIR:-$root/build}/rv-tests"
mkdir -p "$tests"
tree=$(mktemp -d "$tests/same-layer-acyclic.XXXXXX")
cp -R "$root/Tests/rv/same-layer-acyclic/." "$tree"

count=0
for arch in x86_64 arm64; do
    out=$("$RV" --root "$tree" build -t "$arch-ravynos" libuser 2>&1) || {
        printf '%s\n' "$out" >&2
        echo "same-layer-acyclic: rv build -t $arch-ravynos libuser failed" >&2
        exit 1
    }
    for lib in libbase libuser; do
        if ! grep -q "^mach-o ok: $lib/$lib.dylib (MH_DYLIB, " <<<"$out"; then
            printf '%s\n' "$out" >&2
            echo "same-layer-acyclic: $lib was not linked as MH_DYLIB for $arch-ravynos" >&2
            exit 1
        fi
    done
    count=$((count + 1))
done
echo "same-layer-acyclic: libuser and libbase linked for $count targets"
