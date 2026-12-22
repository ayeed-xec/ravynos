#!/usr/bin/env bash
# SPDX-License-Identifier: BSD-2-Clause
# Copyright (c) 2026 The ravynOS Authors
#
# design-arm64-board.md D-7: the RVVIRT board maps kernel and kext text with
# BTI enforced, so every global function, which C, C++ or a kext can reach
# through a pointer, must start with a landing pad: `bti c`, `bti jc`, or
# pacibsp/paciasp (which are landing pads for calls). This checks each
# external symbol defined in an executable section of the given arm64
# Mach-O files (a kernel, a kext binary, an object or an archive) and fails,
# listing them, when any starts with something else.
#
#   check-bti.sh [--exempt LIST] FILE...
#
# LIST names symbols that are not function entries (exception vectors, reset
# entry points, test labels), one per line with its reason
# (Tools/ci/bti-exempt.txt); '#' starts a comment.
#
# Needs llvm-nm and llvm-objdump on PATH.
set -euo pipefail

exempt=/dev/null
if [[ "${1:-}" == --exempt ]]; then
	exempt=$2
	shift 2
fi
[[ $# -gt 0 ]] || {
	echo "usage: check-bti.sh [--exempt LIST] FILE..." >&2
	exit 2
}
skip=$(awk '!/^#/ && NF > 0 { print $1 }' "$exempt")

status=0
for file in "$@"; do
	[[ -f "$file" ]] || {
		echo "check-bti: no file $file" >&2
		exit 2
	}
	# External symbols in executable sections, by name (-m prints the
	# section; __TEXT_EXEC,__text in a kernel, __TEXT,__text elsewhere).
	globals=$(llvm-nm -m --defined-only "$file" |
		awk '/\(__TEXT(_EXEC)?,__text\) external / { print $NF }' | sort -u)
	count=$(grep -c . <<<"$globals" || true)
	# The first instruction after each symbol's label in the disassembly.
	firsts=$(llvm-objdump -d --no-show-raw-insn --no-leading-addr "$file" | awk '
		/^<.*>:$/ { name = substr($0, 2, length($0) - 3); want = 1; next }
		/^_.*:$/ { name = substr($0, 1, length($0) - 1); want = 1; next }
		want && NF > 0 && $0 !~ /:$/ {
			sub(/^[ \t]+/, "")
			gsub(/\t/, " ")
			print name "\t" $0
			want = 0
		}')
	bad=$(awk -F '\t' '
		FILENAME == ARGV[1] { if ($0 != "") skip[$0] = 1; next }
		FILENAME == ARGV[2] { if ($0 != "" && !($0 in skip)) want[$0] = 1; next }
		($1 in want) && !seen[$1]++ {
			insn = $2
			if (insn !~ /^(bti[ \t]+(c|jc)|pacibsp|paciasp)([ \t]|$)/)
				print $1 ": " insn
		}' <(printf '%s\n' "$skip") <(printf '%s\n' "$globals") <(printf '%s\n' "$firsts"))
	if [[ -n "$bad" ]]; then
		n=$(grep -c . <<<"$bad")
		echo "check-bti: $file: $n of $count global functions start without a landing pad:" >&2
		printf '%s\n' "$bad" | sed 's/^/  /' >&2
		status=1
	else
		echo "check-bti: $file: $count global functions, all start with a landing pad"
	fi
done
exit "$status"
