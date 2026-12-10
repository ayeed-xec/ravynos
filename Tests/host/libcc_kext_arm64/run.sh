#!/usr/bin/env bash
# SPDX-License-Identifier: BSD-2-Clause
# Copyright (c) 2026 The ravynOS Authors
#
# The arm64 backends (Kernel/libcc_kext/src/arch/arm64) against the portable
# oracles in the same tree, cross-compiled and run under qemu. There is no arm64
# hardware here, so a pass is a pass on qemu's model of the crypto extensions.
set -euo pipefail

root=$(cd "$(dirname "${BASH_SOURCE[0]}")/../../.." && pwd)
dir=${RV_BUILD_DIR:-$(mktemp -d "${TMPDIR:-/tmp}/libcc_kext_arm64.XXXXXX")}
mkdir -p "$dir"

library="$root/Kernel/libcc_kext"
cc=${CC_AARCH64:-aarch64-linux-gnu-gcc}
qemu=${QEMU_AARCH64:-qemu-aarch64}

"$cc" -std=gnu11 -O2 -static -Wall -Wextra -Werror -Wshadow -Wconversion \
	-march=armv8-a+crypto+sha2 \
	-I"$library/include" -I"$library/src/modes" \
	-o "$dir/check" \
	"$library/src/arch/arm64/aes_armv8.c" \
	"$library/src/arch/arm64/ghash_pmull.c" \
	"$library/src/arch/arm64/sha1_ce.c" \
	"$library/src/arch/arm64/sha256_ce.c" \
	"$library/src/modes/aes_core.c" \
	"$library/src/modes/aes_dispatch.c" \
	"$library/src/modes/ghash.c" \
	"$library/src/cpu/probe.c" \
	"$library/src/digest/sha1.c" \
	"$library/src/digest/sha2.c" \
	"$library/src/digest/ccdigest.c" \
	"$library/src/misc/cc_misc.c" \
	"$root/Tests/host/libcc_kext_arm64/check.c"

"$qemu" -cpu max "$dir/check"
