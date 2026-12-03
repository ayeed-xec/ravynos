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
echo "iig: $count generated DriverKit headers compile"
