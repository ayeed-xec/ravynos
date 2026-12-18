#!/usr/bin/env bash
# SPDX-License-Identifier: BSD-2-Clause
# Copyright (c) 2026 The ravynOS Authors
#
# WP1.10: a boot collection boots. The `kernelcache` builder (Tools/kernelcache,
# ADR-84) wraps the Mach-O test kernel and a kext made by `clang -bundle` in an
# MH_FILESET and image.sh puts that
# collection where the kernel goes, so this proves the writer, the loader's
# fileset walk (kernel and kext members) and the relocation of the member's
# segments all agree on the same bytes.
set -euo pipefail

ROOT=$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)
BOOT=$ROOT/Boot
# Each run builds into its own directory under the generated build/ tree
# (AGENTS.md); Boot's scripts follow BOOT_BUILD_DIR.
if [[ -n "${BOOT_BUILD_DIR:-}" ]]; then
	BUILD=$BOOT_BUILD_DIR
	mkdir -p "$BUILD"
else
	mkdir -p "$ROOT/build"
	BUILD=$(mktemp -d "$ROOT/build/boot-smoke-kernelcache.XXXXXX")
fi
export BOOT_BUILD_DIR=$BUILD

for tool in qemu-system-x86_64 ld64.lld cargo; do
	command -v "$tool" >/dev/null 2>&1 || {
		echo "smoke-kernelcache: $tool not installed" >&2
		exit 1
	}
done
[[ -d /usr/share/OVMF ]] || {
	echo "smoke-kernelcache: /usr/share/OVMF missing (ovmf package not installed yet)" >&2
	exit 1
}

paths=$(bash "$BOOT/build.sh")
KDIR=""
while IFS= read -r line; do
	if [[ $line == build=* ]]; then
		KDIR=${line#build=}
		break
	fi
done <<<"$paths"

KC_BIN=$BUILD/kernelcache
cargo build -q --manifest-path "$ROOT/Tools/kernelcache/Cargo.toml" --target-dir "$BUILD/cargo"
cp "$BUILD/cargo/debug/kernelcache" "$KC_BIN"

"$KC_BIN" -o "$BUILD/collection" "$KDIR/testkernel-macho" "$KDIR/testkext-macho"

bash "$BOOT/image.sh" \
	--loader "$KDIR/BOOTX64.EFI" \
	--kernel "$BUILD/collection" \
	--output "$BUILD/esp-kernelcache.img"

bash "$BOOT/run.sh" \
	--entry xnu \
	--image "$BUILD/esp-kernelcache.img" \
	--log "$BUILD/serial-kernelcache.log" \
	--mem 6G

placement=$(grep -a -o 'RVLOADER image=0x[0-9a-f]* handoff32=0x[0-9a-f]*' "$BUILD/serial-kernelcache.log") || {
	echo "smoke-kernelcache: the loader did not report where it ran" >&2
	exit 1
}
image=${placement#*image=0x}
image=${image%% *}
if ((16#$image < 0x100000000)); then
	echo "smoke-kernelcache: the loader ran below 4 GB ($placement)" >&2
	exit 1
fi

grep -aq 'RVLOADER fileset com.apple.kernel' "$BUILD/serial-kernelcache.log" || {
	echo "smoke-kernelcache: the loader did not report walking the collection's fileset" >&2
	exit 1
}
grep -aq 'RVLOADER fileset kexts=0x00000001' "$BUILD/serial-kernelcache.log" || {
	echo "smoke-kernelcache: the loader did not find the kext beside the kernel" >&2
	exit 1
}

bash "$BOOT/expect-probe.sh" "$BUILD/serial-kernelcache.log" smoke-kernelcache \
	"revision-version-efimode-mmap-kaddr-ksize-physmem-bootmem-pci" x86_64-xnu

echo "smoke-kernelcache: collection booted ($placement)"
