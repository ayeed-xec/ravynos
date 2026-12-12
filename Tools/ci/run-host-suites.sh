#!/usr/bin/env bash
# SPDX-License-Identifier: BSD-2-Clause
# Copyright (c) 2026 The ravynOS Authors
#
# Run every Tests/host/libcc_kext*/run.sh suite, each in its own build
# directory, and fail if any suite fails. Used by the corecrypto CI matrix.
#
# Environment:
#   SUITE_SKIP   space-separated exact suite names to leave out (the suites a
#                target cannot build: x86 asm on arm64, cross builds without a
#                cross compiler, ...). Every skipped name is printed.
#   SUITE_ONLY   space-separated exact suite names to run instead of all.
#   LIBCC_REQUIRE_TOOLCHAIN  passed to the suites; 1 turns a missing gcc/gcov
#                or sanitizer runtime into a failure instead of a skip.
#
# Bash 3.2 compatible: macOS runs this with /bin/bash.
set -uo pipefail

root=$(cd "$(dirname "$0")/../.." && pwd)
skip=" ${SUITE_SKIP:-} "
only=" ${SUITE_ONLY:-} "
out=${SUITE_OUT:-"$root/.scratch/ci-suites"}
mkdir -p "$out"

failed=0
ran=0
skipped=0
failed_names=""

for suite in "$root"/Tests/host/libcc_kext*/; do
	name=$(basename "$suite")
	[ -f "$suite/run.sh" ] || continue
	if [ "$only" != "  " ]; then
		case "$only" in
		*" $name "*) ;;
		*) continue ;;
		esac
	fi
	case "$skip" in
	*" $name "*)
		echo "run-host-suites: skip $name (not buildable on this target)"
		skipped=$((skipped + 1))
		continue
		;;
	esac
	ran=$((ran + 1))
	echo "run-host-suites: $name"
	if command -v timeout >/dev/null 2>&1; then
		RV_BUILD_DIR="$out/$name" timeout 2400 bash "$suite/run.sh" >"$out/$name.log" 2>&1
	else
		RV_BUILD_DIR="$out/$name" bash "$suite/run.sh" >"$out/$name.log" 2>&1
	fi
	status=$?
	if [ "$status" -ne 0 ]; then
		echo "run-host-suites: $name FAILED (exit $status), tail of $out/$name.log:" >&2
		tail -20 "$out/$name.log" >&2
		failed=$((failed + 1))
		failed_names="$failed_names $name"
	fi
done

if [ "$failed" -ne 0 ]; then
	echo "run-host-suites: $failed of $ran suites failed:$failed_names" >&2
	exit 1
fi
echo "run-host-suites: $ran suites passed, $skipped skipped"
