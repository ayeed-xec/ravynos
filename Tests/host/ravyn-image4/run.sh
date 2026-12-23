#!/usr/bin/env bash
# SPDX-License-Identifier: BSD-2-Clause
# Copyright (c) 2026 The ravynOS Authors
#
# Host checks for the ravynOS trust cache format and its Ed25519 verification:
# valid signed images, RFC 8032 vectors, and every refusal path.
set -euo pipefail

root=$(cd "$(dirname "${BASH_SOURCE[0]}")/../../.." && pwd)
dir=${RV_BUILD_DIR:-$(mktemp -d "${TMPDIR:-/tmp}/ravyn-image4.XXXXXX")}
mkdir -p "$dir"

kext="$root/Kernel/Extensions/RavynImage4"
clang -std=gnu11 -Wall -Wextra -Werror -Wshadow -Wconversion -Wmissing-prototypes \
	-DRV_ED25519_ENABLE_SIGN \
	-fsanitize=address,undefined -fno-omit-frame-pointer \
	-I"$kext/include" \
	-o "$dir/check" \
	"$kext/src/sha512.c" "$kext/src/ed25519.c" "$kext/src/trustcache.c" \
	"$root/Tests/host/ravyn-image4/check.c"
"$dir/check"
