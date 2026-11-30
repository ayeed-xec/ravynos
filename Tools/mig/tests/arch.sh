#!/bin/bash
# SPDX-License-Identifier: BSD-2-Clause
# Copyright (c) 2026 The ravynOS Authors
#
# `mig -arch arm64` on an x86_64 host must preprocess for arm64 (BUG-32): the
# driver turns -arch into a target triple, and never passes Apple clang's -arch
# flags, which Linux clang rejects. A clang that records its arguments replaces
# the real one, so the check reads exactly what mig would have run. With the
# real clang, a preprocessor error must fail mig even though clang still writes
# output that migcom accepts.
#
# usage: arch.sh [--work <dir>] [path/to/mig]
#
#   --work <dir>  a new or empty directory for the test's files (default: a new
#                 build/mig-arch.* in the tree); it is left for inspection,
#                 since nothing here deletes files (AGENTS.md)
#   path/to/mig   default: the stage-1 mig
set -euo pipefail

ROOT=$(cd "$(dirname "${BASH_SOURCE[0]}")/../../.." && pwd)
WORK=""
if [ "${1-}" = --work ]; then
	[ "$#" -ge 2 ] || {
		echo "error: --work needs a directory" >&2
		exit 2
	}
	WORK=$2
	shift 2
fi
MIG=${1:-$("$ROOT/Tools/toolchain/buildtools.sh" --print-bin)/mig}
DEFS=$ROOT/Tests/fixtures/mig/trivial.defs
DEPLOYMENT=""
read -r DEPLOYMENT <"$ROOT/Tools/rv/deployment-version" || true
[ -n "$DEPLOYMENT" ] || {
	echo "error: Tools/rv/deployment-version holds no version" >&2
	exit 1
}

[ -x "$MIG" ] || {
	echo "error: $MIG is not built; run 'rv bootstrap' or Tools/toolchain/buildtools.sh" >&2
	exit 1
}
# mig runs from the work directory below, so a relative path is made absolute.
MIG=$(cd "$(dirname "$MIG")" && pwd)/$(basename "$MIG")

if [ -z "$WORK" ]; then
	mkdir -p "$ROOT/build"
	WORK=$(mktemp -d "$ROOT/build/mig-arch.XXXXXX")
elif [ -n "$(ls -A "$WORK" 2>/dev/null)" ]; then
	echo "error: $WORK is not empty; give --work a new directory" >&2
	exit 1
fi
mkdir -p "$WORK"
WORK=$(cd "$WORK" && pwd)
mkdir -p "$WORK/shim"
cat >"$WORK/shim/clang" <<'SHIM'
#!/bin/sh
printf '%s\n' "$*" >>"${CLANG_LOG:?CLANG_LOG is not set}"
exit 1
SHIM
chmod 0755 "$WORK/shim/clang"

# The shim fails, so mig stops at the preprocessor; that is the call we judge.
CLANG_LOG=$WORK/clang.log
if (cd "$WORK" && CLANG_LOG=$CLANG_LOG PATH="$WORK/shim:$PATH" "$MIG" -arch arm64 "$DEFS" \
	>"$WORK/out" 2>"$WORK/err"); then
	echo "error: mig succeeded with a failing preprocessor" >&2
	exit 1
fi

[ -s "$CLANG_LOG" ] || {
	echo "error: mig never ran clang; cannot judge the target" >&2
	cat "$WORK/err" >&2
	exit 1
}

args=$(cat "$CLANG_LOG")
case $args in
*"--target=arm64-apple-macosx$DEPLOYMENT "*) ;;
*)
	echo "error: mig did not preprocess for arm64-apple-macosx$DEPLOYMENT: $args" >&2
	exit 1
	;;
esac
case $args in
*" -arch "*)
	echo "error: mig passed -arch to clang, which Linux clang rejects: $args" >&2
	exit 1
	;;
esac
case $args in
*x86_64*)
	echo "error: mig used the host arch instead of -arch arm64: $args" >&2
	exit 1
	;;
esac

{
	cat "$DEFS"
	printf '#error planted\n'
} >"$WORK/error.defs"
if (cd "$WORK" && "$MIG" -I"$ROOT/Tools/mig/include" -I"$ROOT/Kernel/xnu/osfmk" \
	-header /dev/null -user /dev/null -server /dev/null error.defs >"$WORK/error.out" 2>&1); then
	echo "error: mig exited 0 although the preprocessor failed: $(cat "$WORK/error.out")" >&2
	exit 1
fi

echo "mig arch test OK: -arch arm64 became --target=arm64-apple-macosx$DEPLOYMENT; a preprocessor error fails mig"
