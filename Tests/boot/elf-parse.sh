#!/bin/bash
# SPDX-License-Identifier: BSD-2-Clause
# Copyright (c) 2026 The ravynOS Authors
#
# rv_parse_elf() on the host: the loader copies segments where the image says,
# so an ELF whose ranges wrap, overlap or end above 4 GB is proven refused here
# with the regular C flags rather than only inside a QEMU smoke.
set -euo pipefail

ROOT=$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)
# Each run gets its own directory under the generated build/ tree (AGENTS.md).
mkdir -p "$ROOT/build"
WORK=$(mktemp -d "$ROOT/build/elf-parse.XXXXXX")

clang -O2 -std=gnu11 -Wall -Wextra -Wshadow -Wconversion -Werror -fuse-ld=lld \
    -I"$ROOT/Boot/loader" \
    -o "$WORK/elf-parse" \
    "$ROOT/Tests/boot/elf-parse.c" "$ROOT/Boot/loader/elf.c"

"$WORK/elf-parse"
