#!/usr/bin/env bash
# SPDX-License-Identifier: BSD-2-Clause
# Copyright (c) 2026 The ravynOS Authors
set -euo pipefail

ROOT=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
# Writes only into the directory build.sh made (AGENTS.md); noclobber (-C)
# makes any redirect onto an existing file fail instead of truncating it.
set -C
BUILD=${BOOT_BUILD_DIR:?set BOOT_BUILD_DIR to the directory build.sh printed}
IMAGE="$BUILD/esp.img"
LOG="$BUILD/serial.log"
TIMEOUT=90
OVMF_DIR=/usr/share/OVMF
MEM=512

while [[ $# -gt 0 ]]; do
	case "$1" in
	--image)
		IMAGE="$2"
		shift 2
		;;
	--log)
		LOG="$2"
		shift 2
		;;
	--timeout)
		TIMEOUT="$2"
		shift 2
		;;
	--ovmf-dir)
		OVMF_DIR="$2"
		shift 2
		;;
	--mem)
		MEM="$2"
		shift 2
		;;
	*)
		echo "run.sh: unknown option $1" >&2
		exit 2
		;;
	esac
done

[[ -f "$IMAGE" ]]

OVMF_CODE=""
OVMF_VARS=""
for code in "$OVMF_DIR"/OVMF_CODE_4M.fd "$OVMF_DIR"/OVMF_CODE.fd; do
	if [[ -f "$code" ]]; then
		OVMF_CODE="$code"
		OVMF_VARS="${code/OVMF_CODE/OVMF_VARS}"
		break
	fi
done
if [[ -z "$OVMF_CODE" || ! -f "$OVMF_VARS" ]]; then
	echo "run.sh: no OVMF code+vars pair found in $OVMF_DIR" >&2
	exit 1
fi
WORKDIR=$(dirname "$LOG")
mkdir -p "$WORKDIR"
# The firmware files are named after the log, so runs that share one
# BOOT_BUILD_DIR (one per smoke) do not collide.
VARS="${LOG%.log}-OVMF_VARS.fd"
[[ ! -e "$VARS" ]] || {
	echo "run.sh: $VARS exists; use a fresh BOOT_BUILD_DIR" >&2
	exit 1
}
cp "$OVMF_VARS" "$VARS"

: > "$LOG"
set +e
timeout --foreground "$TIMEOUT" qemu-system-x86_64 \
	-machine q35 \
	-cpu max \
	-m "$MEM" \
	-display none \
	-vga "${RV_QEMU_VGA:-none}" \
	-serial "file:$LOG" \
	-monitor none \
	-no-reboot \
	-no-shutdown \
	-drive "if=pflash,format=raw,readonly=on,file=$OVMF_CODE" \
	-drive "if=pflash,format=raw,file=$VARS" \
	-drive "format=raw,file=$IMAGE,if=ide"
STATUS=$?
set -e

if [[ $STATUS -ne 0 && $STATUS -ne 124 ]]; then
	echo "run.sh: qemu exited with status $STATUS" >&2
	echo "---- captured serial ----" >&2
	cat "$LOG" >&2
	exit "$STATUS"
fi

bash "$ROOT/expect-probe.sh" "$LOG" "run.sh (qemu status $STATUS)" \
	revision-version-efimode-mmap-kaddr-ksize-physmem-bootmem-pci
