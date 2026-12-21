#!/usr/bin/env bash
# SPDX-License-Identifier: BSD-2-Clause
# Copyright (c) 2026 The ravynOS Authors
#
# Wave 2 lane A: the real x86_64 XNU, linked by Kernel/make.sh with the real
# libcc_kext, boots far enough under QEMU and OVMF to print its version banner
# and then stops at the platform probe, which has no driver yet
# ("Unable to find driver for this platform"). The gates job checks the image
# (MH_EXECUTE, LC_UNIXTHREAD, __HIB/__TEXT addresses, no undefined symbols,
# version string) and uploads it; XNU_KERNEL names the linked kernel here.
set -euo pipefail

ROOT=$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)
BOOT=$ROOT/Boot
if [[ -n "${BOOT_BUILD_DIR:-}" ]]; then
	BUILD=$BOOT_BUILD_DIR
	mkdir -p "$BUILD"
else
	mkdir -p "$ROOT/build"
	BUILD=$(mktemp -d "$ROOT/build/boot-smoke-xnu.XXXXXX")
fi
export BOOT_BUILD_DIR=$BUILD

KERNEL=${XNU_KERNEL:-$ROOT/build/xnu-boot/kernel}
[[ -f "$KERNEL" ]] || {
	echo "smoke-xnu: no linked kernel at $KERNEL (set XNU_KERNEL)" >&2
	exit 1
}
command -v qemu-system-x86_64 >/dev/null 2>&1 || {
	echo "smoke-xnu: qemu-system-x86_64 not installed" >&2
	exit 1
}
OVMF_DIR=${OVMF_DIR:-/usr/share/OVMF}
[[ -f "$OVMF_DIR/OVMF_CODE.fd" || -f "$OVMF_DIR/OVMF_CODE_4M.fd" ]] || {
	echo "smoke-xnu: no OVMF firmware in $OVMF_DIR (ovmf package not installed yet)" >&2
	exit 1
}

OUT=$BUILD/boot-xnu
bash "$BOOT/run-xnu.sh" \
	--kernel "$KERNEL" \
	--out "$OUT" \
	--ovmf-dir "$OVMF_DIR" \
	--timeout 300 \
	--until 'Unable to find driver for this platform'

LOG=$OUT/serial.log
grep -aqE 'Darwin Kernel Version 12377\.121\.6' "$LOG" || {
	echo "smoke-xnu: the serial log has no xnu 12377.121.6 version banner" >&2
	exit 1
}
grep -aq 'Unable to find driver for this platform' "$LOG" || {
	echo "smoke-xnu: the serial log has no platform probe stop" >&2
	exit 1
}

echo "smoke-xnu: xnu printed its version banner and stopped at the platform probe"
