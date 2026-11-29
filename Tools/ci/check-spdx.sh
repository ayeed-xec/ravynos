#!/usr/bin/env bash
# SPDX-License-Identifier: BSD-2-Clause
# Copyright (c) 2026 The ravynOS Authors
#
# Every tracked file we own names an accepted licence with an SPDX identifier
# in its first two lines (SYSTEM-DESIGN.md 2.1, GAP-57). That is every tracked
# file outside the trees VENDORS pins, which keep their upstream headers and
# are fingerprinted by check-vendored-licenses.sh, and outside the exemptions
# in Tools/ci/spdx-exempt.txt (ADR-37). `rv audit license` reads the same two
# files and applies the same rule.
set -uo pipefail

root=$(CDPATH="" cd -- "$(dirname -- "$0")/../.." && pwd)
cd "$root" || exit 1

if ! command -v git >/dev/null 2>&1; then
	echo "error: git is required for the SPDX gate but was not found." >&2
	exit 1
fi

# shellcheck source=Tools/ci/licence-policy.sh
. "$root/Tools/ci/licence-policy.sh"

exempt_txt=Tools/ci/spdx-exempt.txt
status=0
missing=0

vendored=()
if [ -f VENDORS ]; then
	while IFS= read -r line || [ -n "$line" ]; do
		if [[ $line =~ ^path[[:space:]]*=[[:space:]]*\"([^\"]+)\"[[:space:]]*$ ]]; then
			vendored+=("${BASH_REMATCH[1]}")
		fi
	done <VENDORS
fi

# The list is read as audit.rs reads it; a line either reader would skip or
# take differently is an error here too.
exempt=()
if [ -f "$exempt_txt" ]; then
	n=0
	while IFS= read -r line || [ -n "$line" ]; do
		n=$((n + 1))
		case $line in
		'' | '#'*) continue ;;
		esac
		p="/${line%/}/"
		if [[ $line == *[[:space:]]* || $p == *//* || $p == */./* || $p == */../* ]]; then
			echo "error: $exempt_txt:$n: not a tree-relative path: $line" >&2
			exit 1
		fi
		exempt+=("$line")
	done <"$exempt_txt"
fi
declare -A used

# covered <file>: whether a VENDORS tree or an exemption holds the file.
covered() {
	local entry
	for entry in "${vendored[@]}"; do
		case $1 in
		"$entry"/*) return 0 ;;
		esac
	done
	for entry in "${exempt[@]}"; do
		case $entry in
		*/) [[ $1 == "$entry"* ]] || continue ;;
		*) [ "$1" = "$entry" ] || continue ;;
		esac
		used[$entry]=1
		return 0
	done
	return 1
}

while IFS= read -r -d '' file; do
	covered "$file" && continue
	l1='' l2=''
	{ IFS= read -r l1 || true; IFS= read -r l2 || true; } <"$file"
	if spdx_value "$l1" || spdx_value "$l2"; then
		licence_verdict "$file: SPDX licence" "$spdx_expr" || status=1
	else
		echo "error: no SPDX licence identifier: $file"
		missing=$((missing + 1))
	fi
done < <(git ls-files -z)

for entry in "${exempt[@]}"; do
	if [ -z "${used[$entry]:-}" ]; then
		echo "error: $exempt_txt exempts $entry, which is not a tracked file" >&2
		status=1
	fi
done

if [ "$missing" -ne 0 ]; then
	echo "error: $missing file(s) we own lack an SPDX header." >&2
	echo "       add an 'SPDX-License-Identifier: BSD-2-Clause' line in the file's comment" >&2
	echo "       syntax (patches take the licence of the file they change) in the first" >&2
	echo "       two lines, or exempt the file in $exempt_txt with an ADR." >&2
	status=1
fi

if [ "$status" -ne 0 ]; then
	echo "SPDX gate: FAILED"
	exit 1
fi
echo "SPDX gate: OK"
