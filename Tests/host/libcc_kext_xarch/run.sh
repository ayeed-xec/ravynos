#!/usr/bin/env bash
# SPDX-License-Identifier: BSD-2-Clause
# Copyright (c) 2026 The ravynOS Authors
#
# The cross-architecture differential corpus: the same binary runs once on the
# host's chosen backend and once with CC_NO_ACCEL=1, and both runs must print
# the digests committed in expected.txt. A build for another architecture is
# compared the same way, which is what makes "bit-identical across backends" a
# check and not a claim.
#
#   run.sh            check both runs against expected.txt
#   run.sh --record   rewrite expected.txt from this machine (review the diff)
set -euo pipefail

root=$(cd "$(dirname "${BASH_SOURCE[0]}")/../../.." && pwd)
dir=${RV_BUILD_DIR:-$(mktemp -d "${TMPDIR:-/tmp}/libcc_kext_xarch.XXXXXX")}
mkdir -p "$dir"

library="$root/Kernel/libcc_kext"
cc=${CC:-clang}

# The digests are recorded on one architecture and only mean something on a
# host that runs the same backend. Say so out loud rather than skipping mute:
# a corpus that passes on a host it never recorded is worse than no corpus.
recorded=arm64
if [ "$(uname -m)" != "$recorded" ]; then
	echo "libcc_kext_xarch: SKIP - the digests are recorded on $recorded, this host is" \
		"$(uname -m); run this corpus on $recorded" >&2
	exit 0
fi

units=()
while IFS= read -r line; do
	units+=("$line")
done < <(find "$library/src/cpu" "$library/src/misc" "$library/src/modes" "$library/src/digest" \
	"$library/src/mac" "$library/src/rand" -name '*.c' | sort)
. "$root/Tests/host/libcc_kext_units.sh"
while IFS= read -r line; do
	units+=("$line")
done < <(cc_accel_units "$library")
while IFS= read -r line; do
	units+=("$line")
done < <(cc_accel_modes_units "$library")

"$cc" -std=gnu11 -O2 -Wall -Wextra -Werror -Wshadow -Wconversion \
	-I"$library/include" -I"$library/src/modes" \
	-o "$dir/check" "${units[@]}" "$root/Tests/host/libcc_kext_xarch/check.c"

"$dir/check" >"$dir/plain.txt"
CC_NO_ACCEL=1 "$dir/check" >"$dir/noaccel.txt"

if [ "${1:-}" = "--record" ]; then
	{
		echo '# SPDX-License-Identifier: BSD-2-Clause'
		echo '# Copyright (c) 2026 The ravynOS Authors'
		cat "$dir/plain.txt"
	} >"$root/Tests/host/libcc_kext_xarch/expected-plain.txt"
	{
		echo '# SPDX-License-Identifier: BSD-2-Clause'
		echo '# Copyright (c) 2026 The ravynOS Authors'
		cat "$dir/noaccel.txt"
	} >"$root/Tests/host/libcc_kext_xarch/expected-noaccel.txt"
	echo "libcc_kext_xarch: recorded $(wc -l <"$dir/plain.txt") digests"
	exit 0
fi

fail=0
if ! diff -u <(grep -v '^#' "$root/Tests/host/libcc_kext_xarch/expected-plain.txt") "$dir/plain.txt"; then
	echo "libcc_kext_xarch: the accelerated backend does not match the committed digests" >&2
	fail=1
fi
if ! diff -u <(grep -v '^#' "$root/Tests/host/libcc_kext_xarch/expected-noaccel.txt") "$dir/noaccel.txt"; then
	echo "libcc_kext_xarch: the portable backend does not match the committed digests" >&2
	fail=1
fi
if ! diff -q "$dir/plain.txt" "$dir/noaccel.txt" >/dev/null; then
	echo "libcc_kext_xarch: accelerated and portable outputs differ" >&2
	fail=1
fi
if [ "$fail" -ne 0 ]; then
	exit 1
fi
echo "libcc_kext_xarch: $(wc -l <"$dir/plain.txt") digests match in both backends"
