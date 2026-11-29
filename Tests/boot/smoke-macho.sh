#!/usr/bin/env bash
# SPDX-License-Identifier: BSD-2-Clause
# Copyright (c) 2026 The ravynOS Authors
set -euo pipefail

BOOT=$(cd "$(dirname "${BASH_SOURCE[0]}")/../../Boot" && pwd)
BUILD=${BOOT_BUILD_DIR:-$BOOT/build}

command -v qemu-system-x86_64 >/dev/null 2>&1 || {
	echo "smoke-macho: qemu-system-x86_64 not installed" >&2
	exit 1
}
command -v ld64.lld >/dev/null 2>&1 || {
	echo "smoke-macho: ld64.lld not installed" >&2
	exit 1
}
if [[ ! -d /usr/share/OVMF ]]; then
	echo "smoke-macho: /usr/share/OVMF missing (ovmf package not installed yet)" >&2
	exit 1
fi

bash "$BOOT/build.sh" >/dev/null

bash "$BOOT/image.sh" \
	--loader "$BUILD/BOOTX64.EFI" \
	--test-kernel "$BUILD/testkernel-macho" \
	--output "$BUILD/esp-macho.img"

bash "$BOOT/run.sh" \
	--image "$BUILD/esp-macho.img" \
	--log "$BUILD/serial-macho.log"

echo "smoke-macho: high-half LC_UNIXTHREAD test kernel booted through the loader"
