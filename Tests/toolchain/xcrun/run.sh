#!/bin/bash
# SPDX-License-Identifier: BSD-2-Clause
# Copyright (c) 2026 The ravynOS Authors

# Contract test for Tools/toolchain/xcrun: the shim must answer every query
# XNU's makedefs makes, read out of the vendored MakeInc.cmd rather than from a
# list kept here, so a new query upstream fails this test instead of a build.
#
#   bash Tests/toolchain/xcrun/run.sh

set -euo pipefail

root=$(cd "$(dirname "${BASH_SOURCE[0]}")/../../.." && pwd)
shim="$root/Tools/toolchain/xcrun/xcrun"
makeinc="$root/Kernel/xnu/makedefs/MakeInc.cmd"
fail=0

t() {
	if ! "$@" > /dev/null 2>&1; then
		echo "FAIL: $*" >&2
		fail=1
	fi
}

sdk="$root/.scratch/xcrun-test/sdk"
mkdir -p "$sdk"
export RV_SDKROOT="$sdk"
export RV_SDK_VERSION=14.0
export PATH="/usr/bin:/bin"

# Every `-show-sdk-*` verb the tree asks for.
while read -r verb; do
	out=$("$shim" "$verb" 2>&1) || {
		echo "FAIL: xcrun $verb -> $out" >&2
		fail=1
		continue
	}
	[ -n "$out" ] || {
		echo "FAIL: xcrun $verb printed nothing" >&2
		fail=1
	}
done < <(grep -o '\-show-sdk-[a-z-]*' "$makeinc" | sort -u)

# `-show-sdk-path` must be the sysroot it was given, to the byte.
got=$("$shim" -sdk macosx -show-sdk-path)
[ "$got" = "$sdk" ] || {
	echo "FAIL: -show-sdk-path is '$got', want '$sdk'" >&2
	fail=1
}

# `-verbose` is passed in makedefs' verbose branch and must be tolerated.
t "$shim" -verbose -sdk macosx -show-sdk-path

# `-find`: a tool that exists resolves to its absolute path; one that does not
# exits non-zero and prints nothing (makedefs reads that as "absent").
got=$("$shim" -find sh)
[ "$got" = "$(command -v sh)" ] || {
	echo "FAIL: -find sh is '$got'" >&2
	fail=1
}
if "$shim" -find no-such-tool-anywhere > /dev/null 2>&1; then
	echo "FAIL: -find no-such-tool-anywhere succeeded" >&2
	fail=1
fi

# Every tool MakeInc.cmd wants must be answerable without an unknown-query
# error: exit 1 (absent) is fine, exit 2 (unsupported query) is not.
status=0
while read -r tool; do
	"$shim" -find "$tool" > /dev/null 2>&1 || status=$?
	[ "$status" -le 1 ] || {
		echo "FAIL: -find $tool is an unsupported query (exit $status)" >&2
		fail=1
	}
	status=0
done < <(grep -o '\-find [a-z+]*' "$makeinc" | awk '{print $2}' | sort -u)

# An unknown query is a mistake in the caller, not an absent tool.
if "$shim" -frobnicate > /dev/null 2>&1; then
	echo "FAIL: an unknown query was accepted" >&2
	fail=1
fi

[ "$fail" -eq 0 ] || {
	echo "xcrun contract: FAILED" >&2
	exit 1
}
echo "xcrun contract: every makedefs query is answered"
