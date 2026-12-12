#!/usr/bin/env bash
# SPDX-License-Identifier: BSD-2-Clause
# Copyright (c) 2026 The ravynOS Authors
#
# Every tracked file we own names an accepted licence with an SPDX identifier
# in its first two lines (SYSTEM-DESIGN.md 2.1, GAP-57). That is every tracked
# file outside the trees VENDORS pins, which keep their upstream headers and
# are fingerprinted by check-vendored-licenses.sh. Tools/ci/spdx-exempt.txt
# lists the files that may go without a header (ADR-37); one they have is
# judged all the same, and without one their first lines must not be a
# prohibited licence text. `rv audit license` reads the same files by the same
# rule (judge_owned in Tools/rv/src/license.rs).
set -uo pipefail

root=$(CDPATH="" cd -- "$(dirname -- "$0")/../.." && pwd)
cd "$root" || exit 1

if ! command -v git >/dev/null 2>&1; then
	echo "error: git is required for the SPDX gate but was not found." >&2
	exit 1
fi

# shellcheck source=Tools/ci/licence-policy.sh
. "$root/Tools/ci/licence-policy.sh"
# shellcheck source=Tools/ci/vendors.sh
. "$root/Tools/ci/vendors.sh"

exempt_txt=Tools/ci/spdx-exempt.txt
header_bytes=8192
header_lines=2
text_lines=40
status=0
missing=0

[ ! -f VENDORS ] || vendors_read VENDORS

# The list is read as audit.rs reads it; a line either reader would skip or
# take differently is an error here too. A scan of the list rather than a map,
# so bash 3.2 can run the gate; the list holds a few dozen paths.
exempt_order=()
exempt_seen=()
if [ -f "$exempt_txt" ]; then
	n=0
	while IFS= read -r line || [ -n "$line" ]; do
		n=$((n + 1))
		case $line in
		'' | '#'*) continue ;;
		esac
		p="/$line/"
		if [[ $line == *[[:space:]]* || $p == *//* || $p == */./* || $p == */../* ]]; then
			echo "error: $exempt_txt:$n: not a tree-relative path: $line" >&2
			exit 1
		fi
		exempt_order+=("$line")
		exempt_seen+=(0)
	done <"$exempt_txt"
fi

# exempt_find <path>: its number in exempt_order, or failure.
exempt_find() {
	local e=0
	while [ "$e" -lt "${#exempt_order[@]}" ]; do
		if [ "${exempt_order[$e]}" = "$1" ]; then
			printf '%s' "$e"
			return 0
		fi
		e=$((e + 1))
	done
	return 1
}


vendored() {
	local path
	for path in "${vendor_paths[@]}"; do
		[[ $1 == "$path" || $1 == "$path"/* ]] && return 0
	done
	return 1
}

# judge <file> <exempt 0|1>: the rule of judge_owned in license.rs. Both read
# the first $header_bytes bytes and refuse a NUL there; `read -d '' -n` stops
# at a NUL, so a short read that did not reach the end of the file found one.
judge() {
	local file=$1 is_exempt=$2 head='' rest l1 l2 nl text i longer=0
	local -a lines=()
	# Success means the read stopped before the end of the file: at a NUL or
	# after one byte more than the window.
	if IFS= read -r -d '' -n $((header_bytes + 1)) head <"$file"; then
		if [ "${#head}" -lt "$header_bytes" ]; then
			echo "error: $file: a NUL byte in the first $header_bytes bytes"
			return 1
		fi
		longer=1
	fi
	head=${head:0:header_bytes}
	# Two strips of the first line ends, never a global substitution over the
	# window: bash 3.2 answers those in quadratic time.
	nl=0
	rest=$head
	while [ "$nl" -lt "$header_lines" ]; do
		case $rest in
		*$'\n'*)
			rest=${rest#*$'\n'}
			nl=$((nl + 1))
			;;
		*) break ;;
		esac
	done
	if [ "$longer" -eq 1 ] && [ "$nl" -lt "$header_lines" ]; then
		echo "error: $file: the first $header_lines lines run past $header_bytes bytes"
		return 1
	fi
	l1=${head%%$'\n'*}
	l2=''
	if [[ $head == *$'\n'* ]]; then
		rest=${head#*$'\n'}
		l2=${rest%%$'\n'*}
	fi
	if spdx_value "$l1" || spdx_value "$l2"; then
		licence_verdict "$file: SPDX licence" "$spdx_expr"
		return
	fi
	if [ "$is_exempt" -eq 0 ]; then
		echo "error: no SPDX licence identifier: $file"
		missing=$((missing + 1))
		return 1
	fi
	rest=$head
	while [ "${#lines[@]}" -lt "$text_lines" ] && [ -n "$rest" ]; do
		lines+=("${rest%%$'\n'*}")
		case $rest in
		*$'\n'*) rest=${rest#*$'\n'} ;;
		*) rest='' ;;
		esac
	done
	text=''
	for ((i = 0; i < ${#lines[@]}; i++)); do
		text+=${lines[i]}$'\n'
	done
	if licence_text "$text"; then
		echo "error: $file: licence text names $licence_text_family"
		return 1
	fi
	return 0
}

# A new directory per run that is kept, not a temporary file removed on exit
# (AGENTS.md).
run_dir=${RV_BUILD_DIR:-$root/build}/spdx
mkdir -p "$run_dir" && run_dir=$(mktemp -d "$run_dir/run.XXXXXX") || exit 1
list=$run_dir/ls-files
if ! git ls-files -z >"$list"; then
	echo "error: git ls-files failed; the SPDX gate cannot see the tracked files." >&2
	echo "SPDX gate: FAILED"
	exit 1
fi

while IFS= read -r -d '' file; do
	vendored "$file" && continue
	is_exempt=0
	if e=$(exempt_find "$file"); then
		exempt_seen[$e]=1
		is_exempt=1
	fi
	judge "$file" "$is_exempt" || status=1
done <"$list"

e=0
for entry in "${exempt_order[@]}"; do
	if [ "${exempt_seen[$e]}" -eq 0 ]; then
		echo "error: $exempt_txt exempts $entry, which is not a tracked file" >&2
		status=1
	fi
	e=$((e + 1))
done

if [ "$missing" -ne 0 ]; then
	echo "error: $missing file(s) we own lack an SPDX header." >&2
	echo "       add an 'SPDX-License-Identifier: BSD-2-Clause' line in the file's comment" >&2
	echo "       syntax (patches take the licence of the file they change) in the first" >&2
	echo "       two lines, or exempt the file in $exempt_txt with an ADR." >&2
fi

if [ "$status" -ne 0 ]; then
	echo "SPDX gate: FAILED"
	exit 1
fi
echo "SPDX gate: OK"
