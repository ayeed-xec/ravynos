#!/usr/bin/env bash
# SPDX-License-Identifier: BSD-2-Clause
# Copyright (c) 2026 The ravynOS Authors
#
# The same-layer-acyclic pair plus `other`, whose only target is not in the
# S01 target table. Building libuser must not read other's targets; building
# other must still refuse its unknown target.
#
# rv test sets RV to the rv that runs this script.

set -euo pipefail

root=$(cd "$(dirname "${BASH_SOURCE[0]}")/../../.." && pwd -P)
mkdir -p "$root/build/rv-tests"
tree=$(mktemp -d "$root/build/rv-tests/unselected-target.XXXXXX")
cp -R "$root/Tests/rv/same-layer-acyclic/." "$root/Tests/rv/unselected-target/other" "$tree"

"$RV" --root "$tree" build -t x86_64-ravynos libuser

code=0
out=$("$RV" --root "$tree" build -t x86_64-ravynos other 2>&1) || code=$?
if [ "$code" -eq 0 ] || ! grep -q "E-SCHEMA: other: unknown target 'vax-ravynos'" <<<"$out"; then
    printf '%s\n' "$out" >&2
    echo "unselected-target: rv build other exited $code without E-SCHEMA for vax-ravynos" >&2
    exit 1
fi
echo "unselected-target: libuser built beside other's unknown target"
