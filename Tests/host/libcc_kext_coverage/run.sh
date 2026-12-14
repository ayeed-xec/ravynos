#!/usr/bin/env bash
# SPDX-License-Identifier: BSD-2-Clause
# Copyright (c) 2026 The ravynOS Authors
#
# Branch coverage for the kernel crypto library (Kernel/libcc_kext).
#
# The library is compiled once with gcc's --coverage, every host suite's
# check.c is linked against those same objects and run, and then gcov is
# asked for branch coverage over the whole source tree. extra.c adds the
# calls no suite makes (ECB through the mode accessors and the ChaCha20
# nonce increment). The reported numbers are what gcov measured; nothing is
# rounded in the library's favour.
#
# Coverage is a regression floor, not a correctness proof. The run fails when
# branch coverage falls below COVERAGE_MIN (percent, default 98), so a change
# that stops exercising code is caught. Uncovered branches are always listed.
set -euo pipefail

root=$(cd "$(dirname "${BASH_SOURCE[0]}")/../../.." && pwd)
dir=${RV_BUILD_DIR:-$(mktemp -d "${TMPDIR:-/tmp}/libcc_kext_coverage.XXXXXX")}
obj="$dir/obj"
mkdir -p "$obj" "$dir/bin"
dir=$(cd "$dir" && pwd)
obj="$dir/obj"
library="$root/Kernel/libcc_kext"
floor=${COVERAGE_MIN:-98}
line_floor=${COVERAGE_MIN_LINES:-95}

# The pinned gates image carries no C compiler, so this suite can only run
# where gcc and gcov exist: the corecrypto CI matrix installs them and sets
# LIBCC_REQUIRE_TOOLCHAIN=1, which turns a missing tool there into a failure
# rather than a skip.
if ! command -v gcc >/dev/null 2>&1 || ! command -v gcov >/dev/null 2>&1; then
	if [ "${LIBCC_REQUIRE_TOOLCHAIN:-0}" = 1 ]; then
		echo "libcc_kext_coverage: gcc and gcov are required here" >&2
		exit 1
	fi
	echo "libcc_kext_coverage: SKIP: gcc/gcov unavailable in this image"
	exit 0
fi

# The gate compiles the library against the vendored XNU headers, which sit in
# front of the platform's own; on Darwin `gcc` is clang, and the two header sets
# collide in malloc/_malloc_type.h before the first unit is compiled.
if [ "$(uname -s)" = Darwin ]; then
	if [ "${LIBCC_REQUIRE_TOOLCHAIN:-0}" = 1 ]; then
		echo "libcc_kext_coverage: the gcov gate needs the Linux toolchain" >&2
		exit 1
	fi
	echo "libcc_kext_coverage: SKIP: the coverage gate needs the Linux toolchain"
	exit 0
fi

# The vendored headers are on the path after ours, the order the kernel uses:
# the registry suite's flip.c names Apple's ccsha1.h and ccsha2.h.
cc=(gcc -O0 -g --coverage -std=gnu11 -I"$library/include" -I"$library/src/modes"
	-I"$root/Kernel/xnu/EXTERNAL_HEADERS")

units=()
while IFS= read -r line; do units+=("$line"); done < <(find "$library/src" -name '*.c' | sort)
objs=()
for src in "${units[@]}"; do
	rel=${src#"$library/src/"}
	o="$obj/${rel%.c}.o"
	mkdir -p "$(dirname "$o")"
	"${cc[@]}" -c "$src" -o "$o"
	objs+=("$o")
done

suites=(
	libcc_kext libcc_kext_cc libcc_kext_ccm libcc_kext_chacha libcc_kext_cmac
	libcc_kext_cts3 libcc_kext_der libcc_kext_des libcc_kext_dispatch
	libcc_kext_drbg libcc_kext_ed25519 libcc_kext_errors libcc_kext_gcm
	libcc_kext_hkdf libcc_kext_ghash
	libcc_kext_dh libcc_kext_kdf libcc_kext_kmac libcc_kext_kw
	libcc_kext_pbkdf2
	libcc_kext_scrypt
	libcc_kext_ed448
	libcc_kext_p256
	libcc_kext_mlkem
	libcc_kext_mldsa
	libcc_kext_hpke libcc_kext_srp libcc_kext_xwing
	libcc_kext_fips libcc_kext_p384 libcc_kext_rsa_sign libcc_kext_ctrdrbg
	libcc_kext_zp
	libcc_kext_xof libcc_kext_kem libcc_kext_polyzp libcc_kext_ecies
	libcc_kext_vrf libcc_kext_cclr libcc_kext_h2c
	libcc_kext_spake libcc_kext_sae libcc_kext_ckg libcc_kext_sigma
	libcc_kext_he
	libcc_kext_registry libcc_kext_ripemd
	libcc_kext_rsa
	libcc_kext_sha3 libcc_kext_table libcc_kext_table2 libcc_kext_x25519
	libcc_kext_xts libcorecrypto_smoke
	libcc_kext_aes_kat libcc_kext_aes_ref libcc_kext_asn1 libcc_kext_blowfish
	libcc_kext_cast libcc_kext_ccn libcc_kext_ctr libcc_kext_des_cksum
	libcc_kext_md2 libcc_kext_md4 libcc_kext_modes
	libcc_kext_rc2 libcc_kext_rc4 libcc_kext_rsa_pub libcc_kext_glue
)
# The timing (`libcc_kext_ct`) and throughput (`libcc_kext_bench`) suites are
# deliberately absent: they run hundreds of thousands of timed calls and would
# multiply this harness's runtime without covering a line the others miss.
# libcc_kext_mem is absent too: it renames the four libc routines into its own
# object (mem/run.sh), so it adds no coverage of the library's copies.
# The shani unit exists only on x86_64, and its check.c calls it by name.
[ "$(uname -m)" != x86_64 ] || suites+=(libcc_kext_sha1_shani)
for s in "${suites[@]}"; do
	# a suite may hold more than its check.c (the registry's flip.c is one)
	ssrc=()
while IFS= read -r line; do ssrc+=("$line"); done < <(find "$root/Tests/host/$s" -maxdepth 1 -name '*.c' | sort)
	"${cc[@]}" -o "$dir/bin/$s" "${ssrc[@]}" "${objs[@]}" -lm
	if ! "$dir/bin/$s" >"$dir/bin/$s.log" 2>&1; then
		echo "libcc_kext_coverage: suite $s failed" >&2
		cat "$dir/bin/$s.log" >&2
		exit 1
	fi
done

# Functions no suite reaches, called here so their branches are measured.
"${cc[@]}" -o "$dir/bin/extra" "$root/Tests/host/libcc_kext_coverage/extra.c" "${objs[@]}" -lm
if ! "$dir/bin/extra" >"$dir/bin/extra.log" 2>&1; then
	echo "libcc_kext_coverage: suite extra failed" >&2
	cat "$dir/bin/extra.log" >&2
	exit 1
fi
# Same driver again with the accelerated backends disabled: the suites above
# run with them selected, so this is the only pass over the portable paths.
# The two runs merge in the .gcda files, which is what the gate counts.
if ! CC_NO_ACCEL=1 "$dir/bin/extra" >"$dir/bin/extra_scalar.log" 2>&1; then
	echo "libcc_kext_coverage: suite extra (scalar) failed" >&2
	cat "$dir/bin/extra_scalar.log" >&2
	exit 1
fi
for src in "${units[@]}"; do
	rel=${src#"$library/src/"}
	(cd "$dir" && gcov -b -c -o "$obj/${rel%/*}" "$src" >>"$dir/gcov.txt" 2>&1)
done

total=$(cat "$dir"/*.gcov | grep -c '^branch ' || true)
uncovered=$(cat "$dir"/*.gcov | grep -Ec '^branch .*(never executed|taken 0(\.0+)?%)' || true)
covered=$((total - uncovered))
percent=$((covered * 100 / (total ? total : 1)))

lines_run=$(cat "$dir"/*.gcov | grep -cE '^ *[0-9]+\*?:' || true)
lines_off=$(cat "$dir"/*.gcov | grep -cE '^ *#####:' || true)
lines_total=$((lines_run + lines_off))
lines_percent=$((lines_run * 100 / (lines_total ? lines_total : 1)))

echo "libcc_kext_coverage: per-file unexecuted lines"
for f in "$dir"/*.gcov; do
	n=$(grep -cE '^ *#####:' "$f" || true)
	[ "$n" -eq 0 ] || printf '  %4d  %s\n' "$n" "$(basename "$f" .gcov)"
done | sort -n || true

echo "libcc_kext_coverage: artifacts in $dir"

status=0
if [ "$percent" -lt "$floor" ]; then
	echo "libcc_kext_coverage: branch coverage ${percent}% is below the ${floor}% floor" >&2
	status=1
fi
if [ "$lines_percent" -lt "$line_floor" ]; then
	echo "libcc_kext_coverage: line coverage ${lines_percent}% is below the ${line_floor}% floor" >&2
	status=1
fi
echo "libcc_kext_coverage: $total branches, $uncovered uncovered (${percent}%); $lines_total lines, $lines_off unexecuted (${lines_percent}%)"
exit "$status"
