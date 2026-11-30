#!/bin/bash
# SPDX-License-Identifier: BSD-2-Clause
# Copyright (c) 2026 The ravynOS Authors
#
# rv_exit_boot_services() on the host against a scripted firmware: OVMF never
# refuses ExitBootServices in a smoke, so the retry path is proven here (BUG-04).
set -euo pipefail

ROOT=$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)
# Each run gets its own directory under the generated build/ tree (AGENTS.md).
mkdir -p "$ROOT/build"
WORK=$(mktemp -d "$ROOT/build/exit-boot.XXXXXX")

clang -O2 -std=gnu11 -Wall -Wextra -Wshadow -Wconversion -Werror -fuse-ld=lld \
    -I"$ROOT/Boot/loader" \
    -o "$WORK/exit-boot" \
    "$ROOT/Tests/boot/exit-boot.c" "$ROOT/Boot/loader/memmap.c"

"$WORK/exit-boot"
