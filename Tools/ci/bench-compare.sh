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

# Both files are read once and reduced to name -> MiB/s, so a missing primitive
# and a slow one are found in the same pass.
issues=$(jq -n --slurpfile old "$old" --slurpfile new "$new" --argjson limit "$limit" '
	def by_name($doc): reduce $doc.results[] as $r ({}; .[$r.name] = $r.mib_per_second);
	def issues($o; $n; $limit):
	  [ $o | keys[] | . as $k
	    | if ($n | has($k) | not) then {name: $k, kind: "missing"}
	      elif ($o[$k] > 0 and ($n[$k] / $o[$k] * 100) < (100 - $limit)) then
	        {name: $k, kind: "slow", before: $o[$k], after: $n[$k], ratio: ($n[$k] / $o[$k])}
	      else empty end ];
	issues(by_name($old[0]); by_name($new[0]); $limit)')

rows=$(jq '.results | length' "$old")

missing=$(printf '%s' "$issues" | jq -r '.[] | select(.kind == "missing") | .name')
if [ -n "$missing" ]; then
	echo "check-bench-slowdown: primitives in $old are missing from $new:" >&2
	for name in $missing; do echo "  $name" >&2; done
	exit 1
fi

slow=$(printf '%s' "$issues" | jq -r --argjson limit "$limit" \
	'.[] | select(.kind == "slow")
	 | "check-bench-slowdown: \(.name) \(.before) -> \(.after) MiB/s (\(.ratio) x, limit \($limit)%)"')
if [ -n "$slow" ]; then
	echo "$slow" >&2
	count=$(printf '%s\n' "$slow" | grep -c .)
	echo "check-bench-slowdown: $count of $rows primitives regressed by more than $limit%" >&2
	exit 1
fi

echo "check-bench-slowdown: $rows primitives, none more than $limit% slower"
