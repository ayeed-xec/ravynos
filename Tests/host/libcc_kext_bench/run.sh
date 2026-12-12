#!/usr/bin/env bash
# SPDX-License-Identifier: BSD-2-Clause
# Copyright (c) 2026 The ravynOS Authors
#
# The performance baseline for Kernel/libcc_kext (quality-bar item 7). It
# checks one known vector per primitive, then times the public entry points
# over 64 KiB and reports MiB/s and cycles/byte. This host is x86_64 Linux:
# the arm64 reference Apple's numbers are compared against needs its own run.
set -euo pipefail

root=$(cd "$(dirname "${BASH_SOURCE[0]}")/../../.." && pwd)
dir=${RV_BUILD_DIR:-$(mktemp -d "${TMPDIR:-/tmp}/libcc_kext_bench.XXXXXX")}
mkdir -p "$dir"

library="$root/Kernel/libcc_kext"
units=()
while IFS= read -r line; do units+=("$line"); done < <(find "$root/Kernel/libcc_kext/src" -name '*.c' | sort)
clang -std=gnu11 -Wall -Wextra -Werror -Wshadow -Wconversion \
	-I"$library/include" -O2 \
	-o "$dir/bench" \
	"${units[@]}" "$root/Tests/host/libcc_kext_bench/bench.c"
if [ -n "${BENCH_JSON:-}" ]; then
	export LIBCC_KEXT_BENCH_JSON=$BENCH_JSON
fi
"$dir/bench"
