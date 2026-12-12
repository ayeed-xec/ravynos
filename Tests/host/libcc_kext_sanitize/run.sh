#!/usr/bin/env bash
# SPDX-License-Identifier: BSD-2-Clause
# Copyright (c) 2026 The ravynOS Authors
#
# ASan/UBSan randomized-invariant lane for Kernel/libcc_kext.
#
# gcc is used for the instrumented build: this host has no clang compiler-rt
# (libclang_rt.asan), while gcc's AddressSanitizer and UndefinedBehaviorSanitizer
# runtimes are installed. clang is still asked to compile the library with the
# project's strict warning set afterwards, so a fix cannot regress that.
set -euo pipefail

root=$(cd "$(dirname "${BASH_SOURCE[0]}")/../../.." && pwd)
dir=${RV_BUILD_DIR:-"$root/.scratch/libcc_kext_sanitize/run.$$"}
mkdir -p "$dir"

library="$root/Kernel/libcc_kext"
units=()
while IFS= read -r line; do units+=("$line"); done < <(find "$library/src" -name '*.c' | sort)

gcc -std=gnu11 -O1 -g -Wall -Wextra \
	-fsanitize=address,undefined -fno-sanitize-recover=all \
	-fno-omit-frame-pointer \
	-I"$library/include" \
	-o "$dir/fuzz" \
	"${units[@]}" "$root/Tests/host/libcc_kext_sanitize/fuzz.c"

ASAN_OPTIONS=detect_leaks=1:abort_on_error=1 \
UBSAN_OPTIONS=print_stacktrace=1:halt_on_error=1 \
	"$dir/fuzz"

# The library must keep compiling with the project's clang warning bar.
if command -v clang >/dev/null 2>&1; then
	clang -std=gnu11 -Wall -Wextra -Werror -Wshadow -Wconversion \
		-I"$library/include" -fsyntax-only "${units[@]}"
fi
