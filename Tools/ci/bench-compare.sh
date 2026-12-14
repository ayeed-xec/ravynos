#!/usr/bin/env bash
# SPDX-License-Identifier: BSD-2-Clause
# Copyright (c) 2026 The ravynOS Authors
#
# Compare two libcc_kext bench JSON files and fail when a primitive got more
# than BENCH_SLOWDOWN_MAX percent slower (default 5) than OpenSSL, measured in
# each file's own process. Raw MiB/s is not compared: on a shared host it
# moves by ±15% between runs, while the ratio does not, so the same two files
# from one CI job stay meaningful.
#
# A schema 1 file (written before the reference existed) has no ratio, so the
# first commit that records one cannot be judged against its parent; the gate
# says so once and starts judging at the next commit.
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

old_schema=$(jq -r '.schema // 1' "$old")
new_schema=$(jq -r '.schema // 1' "$new")
if [ "$new_schema" -lt 2 ]; then
	echo "error: $new is schema $new_schema; the ratio gate needs schema 2." >&2
	exit 1
fi
if [ "$old_schema" -lt 2 ]; then
	rows=$(jq '.results | length' "$new")
	echo "check-bench-slowdown: $old is schema $old_schema and records no OpenSSL ratio," >&2
	echo "check-bench-slowdown: so this commit is not judged; $rows primitives carry one" >&2
	echo "check-bench-slowdown: from here on." >&2
	exit 0
fi

# Both files are read once and reduced to name -> ratio, so a missing
# primitive and a slow one are found in the same pass.
issues=$(jq -n --slurpfile old "$old" --slurpfile new "$new" --argjson limit "$limit" '
	def by_name($doc): reduce $doc.results[] as $r ({}; .[$r.name] = $r);
	def issues($o; $n; $limit):
	  [ $o | keys[] | . as $k
	    | if ($n | has($k) | not) then {name: $k, kind: "missing"}
	      elif ($o[$k].ratio <= 0 or $n[$k].ratio <= 0) then {name: $k, kind: "noref"}
	      elif (($n[$k].ratio / $o[$k].ratio * 100) < (100 - $limit)) then
	        {name: $k, kind: "slow", before: $o[$k].ratio, after: $n[$k].ratio,
	         mib_before: $o[$k].mib_per_second, mib_after: $n[$k].mib_per_second}
	      else empty end ];
	issues(by_name($old[0]); by_name($new[0]); $limit)')

rows=$(jq '.results | length' "$old")

missing=$(printf '%s' "$issues" | jq -r '.[] | select(.kind == "missing") | .name')
if [ -n "$missing" ]; then
	echo "check-bench-slowdown: primitives in $old are missing from $new:" >&2
	for name in $missing; do echo "  $name" >&2; done
	exit 1
fi

noref=$(printf '%s' "$issues" | jq -r '.[] | select(.kind == "noref") | .name')
if [ -n "$noref" ]; then
	echo "check-bench-slowdown: these primitives have no OpenSSL ratio in both files:" >&2
	for name in $noref; do echo "  $name" >&2; done
	echo "check-bench-slowdown: the bench must be built and run with OpenSSL (libssl-dev)." >&2
	exit 1
fi

slow=$(printf '%s' "$issues" | jq -r --argjson limit "$limit" \
	'.[] | select(.kind == "slow")
	 | "check-bench-slowdown: \(.name) \(.before) -> \(.after) x OpenSSL (\(.mib_before) -> \(.mib_after) MiB/s, limit \($limit)%)"')
if [ -n "$slow" ]; then
	echo "$slow" >&2
	count=$(printf '%s\n' "$slow" | grep -c .)
	echo "check-bench-slowdown: $count of $rows primitives regressed by more than $limit%" >&2
	exit 1
fi

echo "check-bench-slowdown: $rows primitives, none more than $limit% slower than OpenSSL"
