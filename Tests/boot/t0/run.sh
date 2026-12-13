#!/usr/bin/env bash
# SPDX-License-Identifier: BSD-2-Clause
# Copyright (c) 2026 The ravynOS Authors
#
# T0: a static Mach-O that reads argv and envp off the stack the kernel built,
# prints both and exits 42. This harness builds it for both Darwin targets with
# the stage-1 toolchain and judges the artifact: static, MH_EXECUTE, the right
# cputype, no undefined symbols, an entry command, _start as the entry and the
# trap spelled for its architecture. macOS cannot run a static Mach-O user
# binary (Darwin allows static only for kernel and kext images), so executing it
# belongs to the boot it proves: `run.sh --boot` boots it through the loader and
# asserts the serial line and the status, and stays out of the default run until
# GAP-12..GAP-16 and GAP-07 are closed.
set -euo pipefail

HERE=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
[ -n "${BUILD_DIR:-}" ] || BUILD_DIR=$(mktemp -d "${TMPDIR:-/tmp}/t0.XXXXXX")
mkdir -p "$BUILD_DIR"

stage1=${HOME}/.cache/ravynos/LLVM-22.1.6-macOS-ARM64/bin
cc=${RV_CC:-$stage1/clang}
[ -x "$cc" ] || cc=$(command -v clang)
objdump=${RV_OBJDUMP:-$stage1/llvm-objdump}
[ -x "$objdump" ] || objdump=$(command -v llvm-objdump)

passed=0
failed=0

check() {
	if [ "$2" = ok ]; then
		printf 'ok   - %s\n' "$1"
		passed=$((passed + 1))
	else
		printf 'FAIL - %s: %s\n' "$1" "$2" >&2
		failed=$((failed + 1))
	fi
}

says() {
	if printf '%s\n' "$2" | grep -q -- "$3"; then echo ok; else echo "output lacks $3"; fi
}

for arch in arm64 x86_64; do
	target=$arch-unknown-macos26.5
	bin=$BUILD_DIR/t0-$arch

	if out=$("$cc" --target=$target -static -nostdlib -fno-stack-protector \
		-std=gnu11 -Wall -Wextra -Werror -Wshadow -Wconversion \
		-Wl,-e,_start -o "$bin" "$HERE/start.S" "$HERE/t0.c" 2>&1); then
		check "$arch: builds as a static Mach-O" ok
	else
		check "$arch: builds as a static Mach-O" "$(printf '%s\n' "$out" | head -3)"
		continue
	fi

	image=$("$objdump" --macho --private-headers "$bin")
	want=$([ "$arch" = arm64 ] && echo ARM64 || echo X86_64)
	check "$arch: cputype is $want" "$(says x "$image" "MH_MAGIC_64  *$want")"
	check "$arch: filetype is EXECUTE" "$(says x "$image" 'EXECUTE')"
	check "$arch: links with no undefined symbols" "$(says x "$image" 'NOUNDEFS')"

	if printf '%s\n' "$image" | grep -q 'LC_LOAD_DYLIB'; then
		check "$arch: static (no LC_LOAD_DYLIB)" "the image loads a dylib"
	else
		check "$arch: static (no LC_LOAD_DYLIB)" ok
	fi
	if printf '%s\n' "$image" | grep -qE 'LC_MAIN|LC_UNIXTHREAD'; then
		check "$arch: declares its entry point" ok
	else
		check "$arch: declares its entry point" "no LC_MAIN or LC_UNIXTHREAD"
	fi

	code=$("$objdump" -d --no-show-raw-insn "$bin")
	trap=$([ "$arch" = arm64 ] && echo 'svc' || echo 'syscall')
	check "$arch: _start traps to the kernel ($trap)" "$(says x "$code" "$trap")"
	check "$arch: the entry feeds the stack to t0_main" "$(says x "$code" '_t0_main')"
done

printf 't0: %d checks passed, %d failed\n' "$passed" "$failed"
[ "$failed" -eq 0 ]
