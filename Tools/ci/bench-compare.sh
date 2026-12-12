#!/usr/bin/env bash
# SPDX-License-Identifier: BSD-2-Clause
# Copyright (c) 2026 The ravynOS Authors
#
# Compare two libcc_kext bench JSON files and fail when a primitive got more
# than BENCH_SLOWDOWN_MAX percent slower (default 5). Both files must come from
# the same machine and the same build flags: CI builds the parent commit and
# the working tree in one job, then runs this on the two results.
#
# Usage: Tools/ci/bench-compare.sh OLD.json NEW.json
set -euo pipefail

old=${1:?usage: bench-compare.sh OLD.json NEW.json}
new=${2:?usage: bench-compare.sh OLD.json NEW.json}
limit=${BENCH_SLOWDOWN_MAX:-5}

if ! command -v jq >/dev/null 2>&1; then
	echo "error: jq is required for the benchmark comparison." >&2
	exit 1
fi

dir=$(mktemp -d "${TMPDIR:-/tmp}/bench-compare.XXXXXX")
jq -r '.results[] | [.name, .mib_per_second] | @tsv' "$old" | LC_ALL=C sort >"$dir/old.tsv"
jq -r '.results[] | [.name, .mib_per_second] | @tsv' "$new" | LC_ALL=C sort >"$dir/new.tsv"

missing=$(LC_ALL=C comm -23 <(cut -f1 "$dir/old.tsv") <(cut -f1 "$dir/new.tsv"))
if [ -n "$missing" ]; then
	echo "check-bench-slowdown: primitives in $old are missing from $new:" >&2
	for name in $missing; do echo "  $name" >&2; done
	exit 1
fi

regressed=0
rows=0
while IFS=$'\t' read -r name before; do
	after=$(awk -F'\t' -v n="$name" '$1 == n { print $2 }' "$dir/new.tsv")
	rows=$((rows + 1))
	awk -v n="$name" -v b="$before" -v a="$after" -v limit="$limit" '
		BEGIN {
			if (b <= 0) { exit 0 }
			ratio = a / b
			if (ratio * 100 < 100 - limit) {
				printf "check-bench-slowdown: %s %.2f -> %.2f MiB/s (%.3fx, limit %s%%)\n", n, b, a, ratio, limit
				exit 1
			}
			exit 0
		}' || regressed=$((regressed + 1))
done <"$dir/old.tsv"

if [ "$regressed" -ne 0 ]; then
	echo "check-bench-slowdown: $regressed of $rows primitives regressed by more than $limit%" >&2
	exit 1
fi

echo "check-bench-slowdown: $rows primitives, none more than $limit% slower"
