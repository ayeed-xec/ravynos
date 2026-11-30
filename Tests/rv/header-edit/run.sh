#!/usr/bin/env bash
# SPDX-License-Identifier: BSD-2-Clause
# Copyright (c) 2026 The ravynOS Authors
#
# Builds the same-layer-acyclic pair, touches libbase's exported base.h and
# asks ninja what it would do next. Only the two sources that include base.h
# may recompile (rv's depfiles name the header; libbase/src/extra.c and
# libuser/plain.c include extra.h instead), followed by the two dylib links
# those objects feed.
#
# rv test sets RV to the rv that runs this script.

set -euo pipefail

root=$(cd "$(dirname "${BASH_SOURCE[0]}")/../../.." && pwd -P)
mkdir -p "$root/build/rv-tests"
tree=$(mktemp -d "$root/build/rv-tests/header-edit.XXXXXX")
cp -R "$root/Tests/rv/same-layer-acyclic/." "$tree"

"$RV" --root "$tree" build -t x86_64-ravynos libuser
touch "$tree/libbase/include/base.h"
plan=$(ninja -C "$tree/build/x86_64-ravynos" -n -d explain 2>&1)

# Each line ninja would run ends in "-o <output>".
rebuilt=$(while read -r line; do
    if [[ $line == '['*'] '* ]]; then
        printf '%s\n' "${line##* -o }"
    fi
done <<<"$plan" | sort)
expected=$(printf '%s\n' \
    libbase/libbase.dylib \
    libbase/src_base.c.o \
    libuser/libuser.dylib \
    libuser/user.c.o | sort)
if [ "$rebuilt" != "$expected" ]; then
    printf '%s\n' "$plan" >&2
    printf 'header-edit: ninja would build:\n%s\nexpected exactly:\n%s\n' \
        "${rebuilt:-nothing}" "$expected" >&2
    exit 1
fi
echo "header-edit: base.h rebuilds its 2 includers and 2 links only"
