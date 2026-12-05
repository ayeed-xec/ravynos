#!/usr/bin/env bash
# SPDX-License-Identifier: BSD-2-Clause
# Copyright (c) 2026 The ravynOS Authors
#
# S12 / WP1.11: compile TrustCache/API.h the way a kernel translation unit
# does and run the checks in check.c. Nothing here links a kernel: the point is
# that the header gives amfi.h, pmap_cs.h, trust_caches.h and kern_trustcache.c
# the names and signatures they read, with the values their checks assume.
#
# The run works in a new directory under rv-tests/ in RV_BUILD_DIR (default:
# the generated build/) and deletes nothing (AGENTS.md).

set -euo pipefail

root=$(cd "$(dirname "${BASH_SOURCE[0]}")/../../.." && pwd -P)
work=${RV_BUILD_DIR:-$root/build}/rv-tests
mkdir -p "$work"
dir=$(mktemp -d "$work/trustcache-api.XXXXXX")

clang -std=gnu11 -Wall -Wextra -Werror -Wshadow -Wconversion \
	-I"$root/Kernel/xnu" \
	-o "$dir/check" "$root/Tests/host/trustcache-api/check.c"
"$dir/check"
