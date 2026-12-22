#!/usr/bin/env bash
# SPDX-License-Identifier: BSD-2-Clause
# Copyright (c) 2026 The ravynOS Authors
#
# S12 / WP1.11: rv codesign writes an ad-hoc signature a reader can check.
# mkmacho writes a thin x86_64 Mach-O with headroom after its load commands; the
# cases sign it, verify it, tamper with it and feed it things that are not an
# unsigned Mach-O. rv test sets RV to the rv that runs this script.
#
# Every run works in a new directory under rv-tests/ in RV_BUILD_DIR (default:
# the generated build/) and deletes nothing (AGENTS.md), so runs accumulate.

set -uo pipefail

root=$(cd "$(dirname "${BASH_SOURCE[0]}")/../../.." && pwd -P)
work=${RV_BUILD_DIR:-$root/build}/rv-tests
mkdir -p "$work"
dir=$(mktemp -d "$work/codesign.XXXXXX")
mkmacho=$dir/mkmacho

passed=0
failed=0

ok() {
	passed=$((passed + 1))
}

bad() {
	echo "FAIL: $1" >&2
	failed=$((failed + 1))
}

out=''
expect_ok() {
	local name=$1
	shift
	if out=$("$@" 2>&1); then ok; else bad "$name: exited non-zero: $out"; fi
}

expect_fail() {
	local name=$1
	shift
	if out=$("$@" 2>&1); then bad "$name: accepted the input"; else ok; fi
}

expect_contains() {
	local name=$1
	local needle=$2
	case $out in
	*"$needle"*) ok ;;
	*) bad "$name: expected \"$needle\", got \"$out\"" ;;
	esac
}

# The fixture generator has to build before any case means anything.
if ! clang -O2 -std=gnu11 -Wall -Wextra -Werror -o "$mkmacho" \
	"$root/Tests/rv/codesign/mkmacho.c" >"$dir/clang.log" 2>&1; then
	echo "FAIL: mkmacho did not build: $(cat "$dir/clang.log")" >&2
	echo "codesign: 0 passed, 1 failed"
	exit 1
fi

expect_ok "fixture" "$mkmacho" "$dir/small" 0x1000
if [ "$(stat -c %s "$dir/small")" -eq 4096 ]; then
	ok
else
	bad "fixture is not 4096 bytes"
fi

expect_ok "sign" "$RV" codesign "$dir/small"
expect_contains "sign reports one page" "1 code page(s)"
expect_contains "an x86_64 image is hashed in 4 KiB pages" "of 4096 bytes"
expect_ok "verify" "$RV" codesign --verify "$dir/small"
expect_contains "verify names the identifier" 'identifier "small"'

expect_fail "sign --verify together is refused" "$RV" codesign --identifier com.ravyn.hello --verify "$dir/small"

expect_ok "fixture 2" "$mkmacho" "$dir/big" 0x9000
expect_ok "sign multi-page" "$RV" codesign --identifier com.ravyn.big "$dir/big"
expect_contains "sign reports nine pages" "9 code page(s)"
expect_ok "verify multi-page" "$RV" codesign --verify "$dir/big"
expect_contains "verify reports nine pages" "9 code page(s)"
expect_ok "cdhash" "$RV" codesign --cdhash "$dir/big"
cdhash=$out
if [[ $cdhash =~ ^[0-9a-f]{40}$ ]]; then ok; else bad "cdhash is not 40 hex digits: $cdhash"; fi
expect_ok "verify" "$RV" codesign --verify "$dir/big"
expect_contains "verify names the same cdhash" "cdhash $cdhash"
expect_fail "--cdhash with --verify is refused" "$RV" codesign --cdhash --verify "$dir/big"

expect_ok "tamper" "$mkmacho" tamper "$dir/big" 64
expect_fail "verify refuses a tampered page" "$RV" codesign --verify "$dir/big"
expect_contains "verify says the page does not match" "the file is tampered"
expect_fail "cdhash refuses a tampered file" "$RV" codesign --cdhash "$dir/big"

expect_fail "an ELF is refused" "$RV" codesign "$mkmacho"
expect_contains "the refusal names the format" "not a 64-bit Mach-O"
expect_fail "double signing is refused" "$RV" codesign "$dir/small"
expect_contains "the refusal names the existing signature" "already carries"
expect_fail "a missing file is refused" "$RV" codesign "$dir/absent"

echo "codesign: $passed passed, $failed failed"
echo "codesign: work left in $dir"
[ "$failed" -eq 0 ]
