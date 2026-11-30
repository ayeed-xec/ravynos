#!/usr/bin/env bash
# SPDX-License-Identifier: BSD-2-Clause
# Copyright (c) 2026 The ravynOS Authors
#
# Runs the xnu hook plan for each Darwin target through rv and checks that its
# byacc steps and the grammars' post-steps wrote the two libkern parsers, that
# byacc wrote them and that they are current with their grammars. The plan
# links nothing yet, so rv ends with E-NOT-BUILT S05 (exit 3) once those steps
# have run. Compiling the parsers is part of the kernel compile plan (S05, W1);
# SETUP/config's parser.c waits for Tools/config.
#
# rv test sets RV to the rv that runs this script.

set -euo pipefail

# rv names its ninja targets from the tree's canonical path.
root=$(cd "$(dirname "${BASH_SOURCE[0]}")/../../.." && pwd -P)
cd "$root"

count=0
for arch in x86_64 arm64; do
    code=0
    "$RV" build xnu -t "$arch-ravynos" || code=$?
    if [ "$code" -ne 3 ]; then
        echo "byacc-grammars: rv build xnu -t $arch-ravynos exited $code, expected 3 (E-NOT-BUILT S05)" >&2
        exit 1
    fi
    for f in libkern/c++/OSUnserialize.cpp libkern/libkern/c++/OSUnserializeXMLSharedImplementation.h; do
        out="build/$arch-ravynos/xnu/parsers/$f"
        if ! grep -q '^#define YYBYACC 1' "$out" 2>/dev/null; then
            echo "byacc-grammars: $out is missing or was not written by byacc" >&2
            exit 1
        fi
        # A parser left over from an earlier run must not pass for this one:
        # ninja has nothing left to do only if it is current with its grammar.
        plan=$(ninja -C "build/$arch-ravynos" -n "$root/$out")
        if [[ $plan != *"no work to do"* ]]; then
            echo "byacc-grammars: $out is out of date with its grammar:" >&2
            printf '%s\n' "$plan" >&2
            exit 1
        fi
        count=$((count + 1))
    done
done
echo "byacc-grammars: $count parsers regenerated"
