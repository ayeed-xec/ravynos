#!/usr/bin/env bash
# SPDX-License-Identifier: BSD-2-Clause
# Copyright (c) 2026 The ravynOS Authors
#
# The kernel library compiles for every architecture the kernel is built for.
# Each translation unit is compiled with -c for x86_64, arm64 and riscv64, so
# an unguarded intrinsic or a header that only exists on one architecture
# fails here instead of in the cross build of the whole tree. Linking is not
# the subject; every unit has to produce an object for all three.
set -euo pipefail

root=$(cd "$(dirname "${BASH_SOURCE[0]}")/../../.." && pwd)
dir=${RV_BUILD_DIR:-$(mktemp -d "${TMPDIR:-/tmp}/libcc_kext_arch.XXXXXX")}
mkdir -p "$dir"

library="$root/Kernel/libcc_kext"
mapfile -t units < <(find "$library/src" -name '*.c' | sort)

archs=(x86_64 arm64 riscv64)
declare -A compilers=(
	[x86_64]=clang
	[arm64]=aarch64-linux-gnu-gcc
	[riscv64]=riscv64-linux-gnu-gcc
)

for arch in "${archs[@]}"; do
	if ! command -v "${compilers[$arch]}" >/dev/null 2>&1; then
		echo "libcc_kext_arch: $arch: ${compilers[$arch]} not found" >&2
		exit 1
	fi
done

failed=0
for arch in "${archs[@]}"; do
	cc=${compilers[$arch]}
	mkdir -p "$dir/$arch"
	for unit in "${units[@]}"; do
		rel=${unit#"$library"/}
		obj="$dir/$arch/${rel//\//_}.o"
		err="$dir/$arch/${rel//\//_}.err"
		if ! "$cc" -std=gnu11 -Wall -Wextra -Werror -Wshadow -Wconversion \
			-I"$library/include" -c "$unit" -o "$obj" 2>"$err"; then
			first=$(grep -m1 -E 'error:|fatal error:' "$err" || head -n 1 "$err")
			echo "libcc_kext_arch: $arch: $rel: $first" >&2
			failed=$((failed + 1))
		fi
	done
done

total=$((${#archs[@]} * ${#units[@]}))
if [ "$failed" -ne 0 ]; then
	echo "libcc_kext_arch: failed to compile $failed of $total units" >&2
	exit 1
fi
echo "libcc_kext_arch: ${#archs[@]} archs x ${#units[@]} units compiled, 0 failed"
