#!/usr/bin/env bash
# SPDX-License-Identifier: BSD-2-Clause
# Copyright (c) 2026 The ravynOS Authors
#
# The riscv64 SHA-256 backend (Kernel/libcc_kext/src/arch/riscv64) against the
# portable oracle, cross-compiled and run under qemu. qemu's `max` CPU is the
# only one here that executes Zknh; there is no riscv64 hardware.
set -euo pipefail

root=$(cd "$(dirname "${BASH_SOURCE[0]}")/../../.." && pwd)
dir=${RV_BUILD_DIR:-$(mktemp -d "${TMPDIR:-/tmp}/libcc_kext_riscv64.XXXXXX")}
mkdir -p "$dir"

library="$root/Kernel/libcc_kext"
cc=${CC_RISCV64:-riscv64-linux-gnu-gcc}
qemu=${QEMU_RISCV64:-qemu-riscv64}

"$cc" -std=gnu11 -O2 -static -Wall -Wextra -Werror -Wshadow -Wconversion \
	-march=rv64gc_zknh \
	-I"$library/include" \
	-o "$dir/check" \
	"$library/src/arch/riscv64/sha256_zknh.c" \
	"$library/src/digest/sha2.c" \
	"$library/src/digest/ccdigest.c" \
	"$library/src/cpu/probe.c" \
	"$library/src/misc/cc_misc.c" \
	"$root/Tests/host/libcc_kext_riscv64/check.c"

"$qemu" -cpu max "$dir/check"
