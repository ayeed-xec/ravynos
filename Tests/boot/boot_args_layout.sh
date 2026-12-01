#!/bin/bash
# SPDX-License-Identifier: BSD-2-Clause
# Copyright (c) 2026 The ravynOS Authors
#
# S04's boot_args layout check: boot_args_layout.c holds only _Static_asserts,
# so compiling it is the test, and it writes no output file.
set -euo pipefail

ROOT=$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)
clang -std=gnu11 -fsyntax-only -Wall -Wextra -Werror \
    -I"$ROOT/Boot/include" -I"$ROOT/Kernel/xnu/pexpert" \
    "$ROOT/Tests/boot/boot_args_layout.c"
echo "boot_args layout matches pexpert/i386/boot.h"
