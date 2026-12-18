#!/bin/sh
# SPDX-License-Identifier: BSD-2-Clause
# Copyright (c) 2026 The ravynOS Authors
#
# Runs Libc's own xcodescripts/generate_features.pl for the target the staged
# source belongs to and leaves its header in the component's gen directory.
set -eu

src=$1
out=$2
# ninja runs from the target's build directory, named for the target.
target=${PWD##*/}
arch=${target%-ravynos}
if [ "$arch" = "$target" ]; then
	echo "generate_features.sh: cannot tell the target from $PWD" >&2
	exit 1
fi

gen=$(dirname "$out")
ARCHS="$arch" VARIANT_PLATFORM_NAME=macosx SRCROOT="$src" DERIVED_FILES_DIR="$gen" \
	perl "$src/xcodescripts/generate_features.pl" >/dev/null
mv "$gen/$arch/libc-features.h" "$out"
rmdir "$gen/$arch"
