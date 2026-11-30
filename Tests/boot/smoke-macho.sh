#!/usr/bin/env bash
# SPDX-License-Identifier: BSD-2-Clause
# Copyright (c) 2026 The ravynOS Authors
set -euo pipefail

ROOT=$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)
BOOT=$ROOT/Boot
# Each run builds into its own directory under the generated build/ tree
# (AGENTS.md); Boot's scripts follow BOOT_BUILD_DIR.
mkdir -p "$ROOT/build"
BUILD=${BOOT_BUILD_DIR:-$(mktemp -d "$ROOT/build/boot-smoke-macho.XXXXXX")}
export BOOT_BUILD_DIR=$BUILD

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

# With RAM above 4 GB, OVMF loads the loader at its preferred base,
# 0x140000000, so the 64-to-32-bit hand-off is proven from above 4 GB (BUG-13).
bash "$BOOT/run.sh" \
	--image "$BUILD/esp-macho.img" \
	--log "$BUILD/serial-macho.log" \
	--mem 6G

placement=$(grep -a -o 'RVLOADER image=0x[0-9a-f]* handoff32=0x[0-9a-f]*' "$BUILD/serial-macho.log") || {
	echo "smoke-macho: the loader did not report where it ran" >&2
	exit 1
}
image=${placement#*image=0x}
image=${image%% *}
handoff32=${placement#*handoff32=0x}
if (( 16#$image < 0x100000000 )); then
	echo "smoke-macho: the loader ran below 4 GB ($placement); the hand-off was not tested from above" >&2
	exit 1
fi
if (( 16#$handoff32 >= 0x100000000 )); then
	echo "smoke-macho: the 32-bit hand-off ran above 4 GB ($placement)" >&2
	exit 1
fi

echo "smoke-macho: high-half LC_UNIXTHREAD kernel booted ($placement)"
