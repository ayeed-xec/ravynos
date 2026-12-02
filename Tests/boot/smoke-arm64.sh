#!/usr/bin/env bash
# SPDX-License-Identifier: BSD-2-Clause
# Copyright (c) 2026 The ravynOS Authors
set -euo pipefail

ROOT=$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)
BOOT=$ROOT/Boot
# Each run builds into its own directory under the generated build/ tree
# (AGENTS.md); Boot's scripts follow BOOT_BUILD_DIR. build.sh builds into a
# fresh directory inside it each run, so smokes can share one BOOT_BUILD_DIR.
if [[ -n "${BOOT_BUILD_DIR:-}" ]]; then
	BUILD=$BOOT_BUILD_DIR
	mkdir -p "$BUILD"
else
	mkdir -p "$ROOT/build"
	BUILD=$(mktemp -d "$ROOT/build/boot-smoke-arm64.XXXXXX")
fi
export BOOT_BUILD_DIR=$BUILD

command -v qemu-system-aarch64 >/dev/null || {
	echo "smoke: qemu-system-aarch64 not installed (apt-get install qemu-system-arm qemu-efi-aarch64)" >&2
	exit 1
}
command -v clang >/dev/null || {
	echo "smoke: clang not installed" >&2
	exit 1
}

paths=$(bash "$BOOT/build.sh")
printf '%s\n' "$paths"
# The first build= line names the run directory (read in bash, no sed: 2.2).
KDIR=""
while IFS= read -r line; do
	if [[ $line == build=* ]]; then
		KDIR=${line#build=}
		break
	fi
done <<<"$paths"
bash "$BOOT/image.sh" \
	--loader "$KDIR/BOOTAA64.EFI" \
	--test-kernel "$KDIR/testkernel-a64.elf" \
	--boot-name BOOTAA64.EFI \
	--output "$BUILD/esp-a64.img"
bash "$BOOT/run-arm64.sh" \
	--image "$BUILD/esp-a64.img" \
	--log "$BUILD/serial-a64.log"
bash "$BOOT/run-arm64.sh" \
	--image "$BUILD/esp-a64.img" \
	--log "$BUILD/serial-a64-el2.log" \
	--el2
bash "$BOOT/symbolicate.sh" \
	--log "$BUILD/serial-a64.log" \
	--elf "$KDIR/testkernel-a64.elf" \
	--out "$BUILD/symbolicated-a64.txt" \
	--expect-frames "kmain probe_layer1 probe_layer2 probe_layer3"

echo "==== smoke: symbolicated panic backtrace ===="
cat "$BUILD/symbolicated-a64.txt"
echo "==== smoke: end ===="
