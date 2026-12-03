#!/bin/bash
# SPDX-License-Identifier: BSD-2-Clause
# Copyright (c) 2026 The ravynOS Authors
#
# WP1.9: the DriverKit headers this host tool generates are what the kext build
# compiles, so a generator that runs is not enough — every header it writes for
# Kernel/xnu's .iig files has to compile as C++.
set -euo pipefail

ROOT=$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)
TOOL=$ROOT/Tools/iig
PARENT=${BOOT_BUILD_DIR:-$ROOT/build}
mkdir -p "$PARENT"
WORK=$(mktemp -d "$PARENT/iig.XXXXXX")
OUT=$WORK/include
mkdir -p "$OUT/DriverKit"

CARGO_TARGET_DIR=$WORK/target cargo build -q --manifest-path "$TOOL/Cargo.toml"
"$WORK/target/debug/iig" --out "$OUT/DriverKit" "$ROOT"/Kernel/xnu/iokit/DriverKit/*.iig

count=0
for header in "$OUT"/DriverKit/*.h; do
	# -fblocks: several interfaces take block parameters, as DriverKit does.
	clang++ -x c++-header -fblocks -std=gnu++20 -fsyntax-only \
		-DXNU_PLATFORM_DriverKit -D__IIG=1 \
		-I "$ROOT/Kernel/xnu/iokit" -I "$OUT" "$header"
	count=$((count + 1))
done
if [[ $count -lt 18 ]]; then
	echo "iig: only $count headers were generated" >&2
	exit 1
fi

# The description tables must be XNU's OSClassDescription, not a private copy:
# every field the kernel declares has to appear, in declaration order, in the
# table the emitter writes for OSObject.
struct_fields() {
	awk '/^struct OSClassDescription \{/{inside=1; next} inside && /^};/{exit} inside' "$1" |
		sed -nE 's/^[[:space:]]+[A-Za-z_][A-Za-z0-9_[:space:]]*[[:space:]*]+([A-Za-z_][A-Za-z0-9_]*)(\[[0-9]*\])?;.*/\1/p'
}
driverkit_fields=$(struct_fields "$ROOT/Kernel/xnu/iokit/DriverKit/IORPC.h")
kernel_fields=$(struct_fields "$ROOT/Kernel/xnu/iokit/IOKit/IORPC.h")
if [[ "$driverkit_fields" != "$kernel_fields" ]]; then
	echo "iig: the two IORPC.h OSClassDescription copies disagree" >&2
	exit 1
fi
table_fields=$(sed -n '/^const struct OSClassDescription_OSObject_t$/,/^};$/p' \
	"$OUT/DriverKit/OSObject.h" |
	sed -nE 's/^[[:space:]]*\.([A-Za-z_][A-Za-z0-9_]*) =.*/\1/p' |
	tr '\n' ' ')
# OSClassDescription names queueNamesSize/queueNamesOffset but, unlike its other
# trailing arrays, declares no queueNames member; the table wrapper supplies
# that storage, so queueNames is the one designed member without a sibling.
expected_fields="base $(printf '%s\n' "$driverkit_fields" | sed '/^dispatchNames$/i queueNames' | tr '\n' ' ')"
if [[ "$table_fields" != "$expected_fields" ]]; then
	echo "iig: OSObject table does not mirror OSClassDescription" >&2
	echo "expected: $expected_fields" >&2
	echo "got:      $table_fields" >&2
	exit 1
fi
echo "iig: OSObject table mirrors all $(printf '%s\n' "$driverkit_fields" | wc -l) OSClassDescription fields"
echo "iig: $count generated DriverKit headers compile"
