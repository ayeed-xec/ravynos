#!/bin/bash
# SPDX-License-Identifier: BSD-2-Clause
# Copyright (c) 2026 The ravynOS Authors
#
# Golden-output test: mig over tests/trivial.defs must reproduce the committed
# header, user and server sources byte for byte. The smoke in build.sh only
# proves the files are non-empty, so a change in the generated stubs — a lost
# reply descriptor, a renamed argument, a different type — went unnoticed.
#
# usage: golden.sh [path/to/mig]
set -euo pipefail

ROOT=$(cd "$(dirname "${BASH_SOURCE[0]}")/../../.." && pwd)
TESTS=$ROOT/Tools/mig/tests
MIG=${1:-$ROOT/Tools/mig/bin/mig}
GOLDEN=$TESTS/golden

[ -x "$MIG" ] || {
	echo "error: $MIG is not built; run Tools/mig/build.sh first" >&2
	exit 1
}

# Left in place for inspection; nothing here deletes files (AGENTS.md).
WORK=$(mktemp -d)

# The same invocation build.sh --smoke makes, so the two cannot drift apart.
"$MIG" \
	-I"$ROOT/Tools/mig/include" \
	-I"$ROOT/Kernel/xnu/osfmk" \
	-header "$WORK/trivial.h" \
	-user "$WORK/trivialUser.c" \
	-server "$WORK/trivialServer.c" \
	"$TESTS/trivial.defs" 2>"$WORK/stderr"

failed=0
for f in trivial.h trivialUser.c trivialServer.c; do
	if ! diff -u "$GOLDEN/$f" "$WORK/$f"; then
		echo "FAIL: $f differs from $GOLDEN/$f" >&2
		failed=$((failed + 1))
	fi
done

if [ "$failed" -ne 0 ]; then
	echo "mig golden test: $failed of 3 files changed; if the new output is" >&2
	echo "correct, replace the golden with the file mig just wrote" >&2
	exit 1
fi

echo "mig golden test OK: trivial.defs reproduces 3 files"
