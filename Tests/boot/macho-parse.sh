#!/bin/bash
# SPDX-License-Identifier: BSD-2-Clause
# Copyright (c) 2026 The ravynOS Authors
#
# rv_parse_macho() on the host: the boot loader runs before there is a kernel
# to report a bad image, so the malformed Mach-O cases are proven here (BUG-02,
# BUG-24) with the regular C flags rather than only inside a QEMU smoke.
set -euo pipefail

ROOT=$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)
# Each run gets its own directory under the generated build/ tree (AGENTS.md).
mkdir -p "$ROOT/build"
WORK=$(mktemp -d "$ROOT/build/macho-parse.XXXXXX")

clang -O2 -std=gnu11 -Wall -Wextra -Wshadow -Wconversion -Werror -fuse-ld=lld \
    -I"$ROOT/Boot/loader" \
    -o "$WORK/macho-parse" \
    "$ROOT/Tests/boot/macho-parse.c" "$ROOT/Boot/loader/macho.c"

"$WORK/macho-parse"
