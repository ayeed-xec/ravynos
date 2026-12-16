#!/usr/bin/env bash
# SPDX-License-Identifier: BSD-2-Clause
# Copyright (c) 2026 The ravynOS Authors
#
# S12 / WP1.11: the kernel build gets <TrustCache/API.h> from a patch in
# Manifests/xnu/patches, because Kernel/xnu is vendored and stays pristine (ADR-10).
# This applies that patch to a scratch tree and compiles check.c against it, so
# a patch that stops applying or a header whose types drift both fail here.
#
# The run works in a new directory under rv-tests/ in RV_BUILD_DIR (default:
# the generated build/) and deletes nothing (AGENTS.md).

set -euo pipefail

root=$(cd "$(dirname "${BASH_SOURCE[0]}")/../../.." && pwd -P)
work=${RV_BUILD_DIR:-$root/build}/rv-tests
mkdir -p "$work"
dir=$(mktemp -d "$work/trustcache-api.XXXXXX")
patch_file=$root/Manifests/xnu/patches/trustcache-api/0001-add-trustcache-api-header.patch

grep -qx trustcache-api "$root/Manifests/xnu/patches/series" ||
	{ echo "error: Manifests/xnu/patches/series does not list trustcache-api" >&2; exit 1; }

# The kernel build applies the series with rvpatch (Tools/rv/src/patch.rs does
# the same), so the test uses it too: a patch that stops applying fails here.
# The stage-1 tools are not on PATH unless the shell was opened through `rv
# shell`, so resolve them as the build does: explicit override, then PATH, then
# the newest staged buildtools (`rv bootstrap buildtools`).
rvpatch=${RVPATCH:-}
if [ -z "$rvpatch" ]; then
	rvpatch=$(command -v rvpatch || true)
fi
if [ -z "$rvpatch" ]; then
	for candidate in "$root"/build/toolchain/buildtools-*/bin/rvpatch; do
		[ -x "$candidate" ] && rvpatch=$candidate
	done
fi
[ -n "$rvpatch" ] ||
	{ echo "error: rvpatch is neither on PATH nor under build/toolchain/buildtools-*/bin (stage-1 build tools: rv bootstrap buildtools)" >&2; exit 1; }
(cd "$dir" && "$rvpatch" -p1 "$patch_file")
clang -std=gnu11 -Wall -Wextra -Werror -Wshadow -Wconversion \
	-I"$dir/EXTERNAL_HEADERS" \
	-o "$dir/check" "$root/Tests/host/trustcache-api/check.c"
"$dir/check"
