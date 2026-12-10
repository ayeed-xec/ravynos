#!/usr/bin/env bash
# SPDX-License-Identifier: BSD-2-Clause
# Copyright (c) 2026 The ravynOS Authors
#
# The arm64 NEON ChaCha20 and Poly1305 units against the portable oracles in
# the same tree, cross-compiled and run under qemu. There is no arm64 hardware
# here, so a pass is a pass on qemu's model of the Advanced SIMD unit.
set -euo pipefail

root=$(cd "$(dirname "${BASH_SOURCE[0]}")/../../.." && pwd)
dir=${RV_BUILD_DIR:-$(mktemp -d "${TMPDIR:-/tmp}/libcc_kext_arm64_chacha.XXXXXX")}
mkdir -p "$dir"

library="$root/Kernel/libcc_kext"
cc=${CC_AARCH64:-aarch64-linux-gnu-gcc}
qemu=${QEMU_AARCH64:-qemu-aarch64}

"$cc" -std=gnu11 -O2 -static -Wall -Wextra -Werror -Wshadow -Wconversion \
	-march=armv8-a+crypto \
	-I"$library/include" -I"$library/src/modes" \
	-o "$dir/check" \
	"$library/src/arch/arm64/chacha20_neon.c" \
	"$library/src/arch/arm64/poly1305_neon.c" \
	"$library/src/modes/chacha20.c" \
	"$library/src/modes/poly1305.c" \
	"$library/src/cpu/probe.c" \
	"$library/src/misc/cc_misc.c" \
	"$root/Tests/host/libcc_kext_arm64_chacha/check.c"

"$qemu" -cpu max "$dir/check"
