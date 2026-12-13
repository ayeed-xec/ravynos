#!/usr/bin/env bash
# SPDX-License-Identifier: BSD-2-Clause
# Copyright (c) 2026 The ravynOS Authors
#
# Runs the xnu hook plan for each Darwin target through rv and checks that its
# byacc steps and the grammars' post-steps wrote the two libkern parsers, that
# byacc wrote them and that they are current with their grammars.
#
# It plans the kernel and builds the parser edges alone, not the whole compile
# plan (S05, W1): a translation unit that does not compile yet (GAP-15) says
# nothing about byacc. The whole-tree build and its E-NOT-BUILT S05 contract
# stay with Tools/ci/gates.sh (ADR-59). SETUP/config's parser.c waits for
# Tools/config.
#
# rv test sets RV to the rv that runs this script.

set -euo pipefail

# rv names its ninja targets from the tree's canonical path.
root=$(cd "$(dirname "${BASH_SOURCE[0]}")/../../.." && pwd -P)
cd "$root"

# Where rv puts its outputs: RV_BUILD_DIR when it is set (the way AGENTS.md asks
# a run to work in a fresh directory), build/ otherwise. rv takes a relative
# value from the tree root, which is where this script already is.
build_dir=${RV_BUILD_DIR:-build}

count=0
for arch in x86_64 arm64; do
    # --ninja-only runs the hook, writes build.ninja and stops before ninja, so
    # the parser edges below are the only ones this gate asks for.
    "$RV" build xnu -t "$arch-ravynos" --ninja-only
    for f in libkern/c++/OSUnserialize.cpp libkern/libkern/c++/OSUnserializeXMLSharedImplementation.h; do
        out="$build_dir/$arch-ravynos/xnu/parsers/$f"
        ninja -C "$build_dir/$arch-ravynos" "$root/$out"
        if ! grep -q '^#define YYBYACC 1' "$out" 2>/dev/null; then
            echo "byacc-grammars: $out is missing or was not written by byacc" >&2
            exit 1
        fi
        # A parser left over from an earlier run must not pass for this one:
        # ninja has nothing left to do only if it is current with its grammar.
        plan=$(ninja -C "$build_dir/$arch-ravynos" -n "$root/$out")
        if [[ $plan != *"no work to do"* ]]; then
            echo "byacc-grammars: $out is out of date with its grammar:" >&2
            printf '%s\n' "$plan" >&2
            exit 1
        fi
        count=$((count + 1))
    done
done
echo "byacc-grammars: $count parsers regenerated"
