#!/usr/bin/env bash
# SPDX-License-Identifier: BSD-2-Clause
# Copyright (c) 2026 The ravynOS Authors
#
# S12 / WP1.11: the kernel build gets <TrustCache/API.h> from a patch in
# Kernel/patches, because Kernel/xnu is vendored and stays pristine (ADR-10).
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
patch_file=$root/Kernel/patches/trustcache-api/0001-add-trustcache-api-header.patch

grep -qx trustcache-api "$root/Kernel/patches/series" ||
	{ echo "error: Kernel/patches/series does not list trustcache-api" >&2; exit 1; }

# The kernel build applies the series with rvpatch (Tools/rv/src/patch.rs does
# the same), so the test uses it too: a patch that stops applying fails here.
rvpatch=$(command -v rvpatch) ||
	{ echo "error: rvpatch is not on PATH (stage-1 build tools: rv bootstrap buildtools)" >&2; exit 1; }
(cd "$dir" && "$rvpatch" -p1 "$patch_file")
clang -std=gnu11 -Wall -Wextra -Werror -Wshadow -Wconversion \
	-I"$dir/EXTERNAL_HEADERS" \
	-o "$dir/check" "$root/Tests/host/trustcache-api/check.c"
"$dir/check"
