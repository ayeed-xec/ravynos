#!/usr/bin/env bash
# SPDX-License-Identifier: BSD-2-Clause
# Copyright (c) 2026 The ravynOS Authors
#
# The riscv64 GHASH backend (Kernel/libcc_kext/src/arch/riscv64, Zvbc) against
# the specification's bit-at-a-time fold in src/modes/ghash.c, cross-compiled
# and run under qemu. qemu's `max` CPU is the model that executes Zvbc here;
# there is no riscv64 hardware.
set -euo pipefail

root=$(cd "$(dirname "${BASH_SOURCE[0]}")/../../.." && pwd)
dir=${RV_BUILD_DIR:-$(mktemp -d "${TMPDIR:-/tmp}/libcc_kext_riscv64_ghash.XXXXXX")}
mkdir -p "$dir"

library="$root/Kernel/libcc_kext"
cc=${CC_RISCV64:-riscv64-linux-gnu-gcc}
qemu=${QEMU_RISCV64:-qemu-riscv64}

"$cc" -std=gnu11 -O2 -static -Wall -Wextra -Werror -Wshadow -Wconversion \
	-march=rv64gcv_zvbc -mabi=lp64d \
	-I"$library/include" -I"$library/src/modes" \
	-o "$dir/check" \
	"$library/src/arch/riscv64/ghash_zvbc.c" \
	"$library/src/modes/ghash.c" \
	"$library/src/cpu/probe.c" \
	"$root/Tests/host/libcc_kext_riscv64_ghash/check.c"

"$qemu" -cpu max "$dir/check"
