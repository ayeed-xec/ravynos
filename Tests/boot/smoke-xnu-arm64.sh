#!/usr/bin/env bash
# SPDX-License-Identifier: BSD-2-Clause
# Copyright (c) 2026 The ravynOS Authors
#
# Wave 2 lane A: the arm64 kernel collection the gates job builds (ADR-168)
# carries the RVVIRT DEVELOPMENT kernel, RVVirtPlatform.kext, RavynImage4.kext,
# RavynPthread.kext and the pseudo kexts. Under QEMU virt and AAVMF it boots
# past the RVVIRT platform expert, mounts the T0 ramdisk as md0 through
# mockfs, starts T0 as /sbin/launchd, and xnu panics on the exit of init with
# the status T0 returned. The smoke checks these markers in order.
# XNU_ARM64_KERNELCACHE names the collection and XNU_ARM64_RAMDISK the T0
# image.
set -euo pipefail

ROOT=$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)
BOOT=$ROOT/Boot
if [[ -n "${BOOT_BUILD_DIR:-}" ]]; then
	BUILD=$BOOT_BUILD_DIR
	mkdir -p "$BUILD"
else
	mkdir -p "$ROOT/build"
	BUILD=$(mktemp -d "$ROOT/build/boot-smoke-xnu-arm64.XXXXXX")
fi
export BOOT_BUILD_DIR=$BUILD

COLLECTION=${XNU_ARM64_KERNELCACHE:-$ROOT/build/xnu-boot-arm64/boot.kc}
[[ -f "$COLLECTION" ]] || {
	echo "smoke-xnu-arm64: no kernel collection at $COLLECTION (set XNU_ARM64_KERNELCACHE)" >&2
	exit 1
}
RAMDISK=${XNU_ARM64_RAMDISK:-$ROOT/build/xnu-boot-arm64/t0/t0-arm64}
[[ -f "$RAMDISK" ]] || {
	echo "smoke-xnu-arm64: no T0 ramdisk at $RAMDISK (set XNU_ARM64_RAMDISK)" >&2
	exit 1
}
command -v qemu-system-aarch64 >/dev/null 2>&1 || {
	echo "smoke-xnu-arm64: qemu-system-aarch64 not installed" >&2
	exit 1
}
AAVMF_DIR=${AAVMF_DIR:-/usr/share/AAVMF}
[[ -f "$AAVMF_DIR/AAVMF_CODE.fd" ]] || {
	echo "smoke-xnu-arm64: no AAVMF firmware in $AAVMF_DIR (qemu-efi-aarch64 not installed)" >&2
	exit 1
}

OUT=$BUILD/boot-xnu-arm64
bash "$BOOT/run-xnu-arm64.sh" \
	--kernel "$COLLECTION" \
	--ramdisk "$RAMDISK" \
	--out "$OUT" \
	--aavmf-dir "$AAVMF_DIR" \
	--timeout 600 \
	--until 'exit status 42'

LOG=$OUT/serial.log
tr -d '\000' <"$LOG" >"$OUT/serial.txt"
prev=0
for want in 'Darwin Kernel Version 12377\.121\.6' \
	'RVVirtPlatform: RVVIRT board, 1 CPU node\(s\)' \
	'BSD root: md0' \
	'exit status 42'; do
	line=$(grep -anE "$want" "$OUT/serial.txt" | head -n 1 | cut -d: -f1 || true)
	if [ -z "$line" ] || [ "$line" -le "$prev" ]; then
		echo "smoke-xnu-arm64: the serial log lacks (or has out of order): $want" >&2
		exit 1
	fi
	prev=$line
done

echo "smoke-xnu-arm64: arm64 xnu booted to T0 as /sbin/launchd and it exited 42"
