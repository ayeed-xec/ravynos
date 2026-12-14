#!/usr/bin/env bash
# SPDX-License-Identifier: BSD-2-Clause
# Copyright (c) 2026 The ravynOS Authors
#
# The libcorecrypto dylib link gate. Libraries/libcorecrypto builds every unit
# of Kernel/libcc_kext with -DCCGLUE_FREESTANDING=1 for both Darwin targets, and
# the dylib has nothing behind it: no libSystem, no libkern, no libgcc. Every
# symbol the linker would leave undefined is a symbol the real link fails on,
# which is how an arm64 build found `undefined symbol: _bzero` while x86_64
# linked: on arm64 Darwin clang lowers a zero fill of unknown length to bzero
# rather than memset.
#
# So each unit is compiled for arm64 and for x86_64 with the dylib's own flags
# (no host header on the include path, -fno-builtin as the build passes it),
# the objects are linked with `ld -r`, and any undefined symbol outside
# Tools/ci/libcorecrypto-symbols.txt fails the gate. That file is empty on
# purpose: the dylib supplies every symbol it calls, from
# Kernel/libcc_kext/src/glue/mem_primitives.c and nowhere else. `ld -r` is used
# instead of a dylib link because it computes the same symbol closure and needs
# no platform, and CI's `rv build` links the real dylib for both targets after
# this gate has passed.
#
# Environment: CC (default clang), LD (default ld), RV_BUILD_DIR (a fresh
# directory; the run never writes outside it).
set -euo pipefail

root=$(cd "$(dirname "$0")/../.." && pwd)
cc=${CC:-clang}
ld=${LD:-ld}
library=$root/Kernel/libcc_kext
allow=$root/Tools/ci/libcorecrypto-symbols.txt
deployment=$(cat "$root/Tools/rv/deployment-version")

if ! command -v "$cc" >/dev/null 2>&1; then
	echo "error: $cc is required for the libcorecrypto link gate." >&2
	exit 1
fi
if ! command -v "$ld" >/dev/null 2>&1; then
	echo "error: $ld is required for the libcorecrypto link gate." >&2
	exit 1
fi

# The compiler's own headers (stdint.h, stddef.h, ...) are the only ones a
# freestanding build may see. GCC has no -print-resource-dir; ask each form in
# turn and keep the one that really holds stddef.h.
res=$("$cc" -print-resource-dir 2>/dev/null || true)
if [ -n "$res" ] && [ -f "$res/include/stddef.h" ]; then
	res=$res/include
else
	res=$("$cc" -print-file-name=include 2>/dev/null || true)
fi
if [ -z "$res" ] || [ ! -f "$res/stddef.h" ]; then
	echo "error: cannot find the compiler include directory for $cc" >&2
	exit 1
fi

dir=${RV_BUILD_DIR:-$(mktemp -d "${TMPDIR:-/tmp}/libcorecrypto_link.XXXXXX")}
units=$(find "$library/src" -name '*.c' | LC_ALL=C sort)

for arch in arm64 x86_64; do
	mkdir -p "$dir/$arch"
	count=0
	for unit in $units; do
		obj=$dir/$arch/$(printf '%s' "${unit#"$library/"}" | tr '/' '_').o
		if ! "$cc" -std=gnu11 -O2 -Wall -Wextra -Werror -Wshadow -Wconversion \
			-arch "$arch" -mmacosx-version-min="$deployment" -ffreestanding -fno-builtin \
			-fblocks -nostdinc -DCCGLUE_FREESTANDING=1 \
			-isystem "$res" -I "$library/include" \
			-c "$unit" -o "$obj"; then
			echo "error: $unit does not compile freestanding for $arch" >&2
			exit 1
		fi
		count=$((count + 1))
	done

	"$ld" -r -o "$dir/libcorecrypto_$arch.o" "$dir/$arch"/*.o

	# Neither form of nm's undefined report is assumed: the symbol is the last
	# field whether nm prints a bare name or a `U name` line, and an earlier
	# gate that matched only the second form saw nothing at all.
	actual=$dir/undefined_$arch.txt
	expected=$dir/allow_$arch.txt
	nm -u "$dir/libcorecrypto_$arch.o" | awk 'NF { print $NF }' | LC_ALL=C sort -u >"$actual"
	sed -e 's/#.*//' "$allow" | awk 'NF { print $1 }' | LC_ALL=C sort -u >"$expected"

	unexpected=$(LC_ALL=C comm -23 "$actual" "$expected")
	if [ -n "$unexpected" ]; then
		echo "check-libcorecrypto-link: $arch: undefined symbols not in $(basename "$allow"):" >&2
		for sym in $unexpected; do
			echo "  $sym" >&2
			for obj in "$dir/$arch"/*.o; do
				if nm -u "$obj" 2>/dev/null | awk 'NF { print $NF }' | grep -qx "$sym"; then
					echo "    from ${obj##*/}" >&2
				fi
			done
		done
		exit 1
	fi
	echo "check-libcorecrypto-link: $arch: $count units, ld -r ok, $(wc -l <"$actual" | tr -d ' ') undefined symbols"
done
