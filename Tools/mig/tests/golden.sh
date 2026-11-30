#!/bin/bash
# SPDX-License-Identifier: BSD-2-Clause
# Copyright (c) 2026 The ravynOS Authors
#
# Golden-output test: mig over each Tests/fixtures/mig/*.defs must reproduce
# the committed header, user and server sources byte for byte, and say
# nothing on stderr. keywords.defs and kernel.defs use the keywords of the
# hand-written scanner where they change a stub (keywords.defs names the few
# left out), so a keyword that maps to the wrong token, flag or IPC type fails
# here.
#
# usage: golden.sh [path/to/mig]   (default: the stage-1 mig)
set -euo pipefail

ROOT=$(cd "$(dirname "${BASH_SOURCE[0]}")/../../.." && pwd)
FIXTURES=$ROOT/Tests/fixtures/mig
GOLDEN=$FIXTURES/golden
MIG=${1:-$("$ROOT/Tools/toolchain/buildtools.sh" --print-bin)/mig}

[ -x "$MIG" ] || {
	echo "error: $MIG is not built; run 'rv bootstrap' or Tools/toolchain/buildtools.sh" >&2
	exit 1
}

# Left in place for inspection; nothing here deletes files (AGENTS.md).
WORK=$(mktemp -d)

failed=0
checked=0
for defs in "$FIXTURES"/*.defs; do
	name=$(basename "$defs" .defs)
	if ! "$MIG" \
		-I"$ROOT/Tools/mig/include" \
		-I"$ROOT/Kernel/xnu/osfmk" \
		-header "$WORK/$name.h" \
		-user "$WORK/${name}User.c" \
		-server "$WORK/${name}Server.c" \
		"$defs" 2>"$WORK/$name.stderr"; then
		cat "$WORK/$name.stderr" >&2
		echo "FAIL: mig exited non-zero on $defs" >&2
		failed=$((failed + 1))
		continue
	fi
	# A warning is a change in what mig reads, even when the stubs match.
	if [ -s "$WORK/$name.stderr" ]; then
		cat "$WORK/$name.stderr" >&2
		echo "FAIL: mig wrote to stderr on $defs" >&2
		failed=$((failed + 1))
	fi
	for f in "$name.h" "${name}User.c" "${name}Server.c"; do
		checked=$((checked + 1))
		if ! diff -u "$GOLDEN/$f" "$WORK/$f"; then
			echo "FAIL: $f differs from $GOLDEN/$f" >&2
			failed=$((failed + 1))
		fi
	done
done

[ "$checked" -gt 0 ] || {
	echo "error: no .defs file in $FIXTURES" >&2
	exit 1
}
if [ "$failed" -ne 0 ]; then
	echo "mig golden test: $failed failure(s); if the new output is correct," >&2
	echo "replace the golden with the file mig wrote in $WORK" >&2
	exit 1
fi

echo "mig golden test OK: $checked files match for $((checked / 3)) .defs files"
