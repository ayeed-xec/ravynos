#!/bin/bash
# SPDX-License-Identifier: BSD-2-Clause
# Copyright (c) 2026 The ravynOS Authors
#
# `mig -MD` writes a make rule: each stub it generates depends on the .defs
# file and on everything that file includes. mig preprocesses a temporary copy,
# so the rule clang writes names that copy and a temporary object; the driver
# rewrites both, and the MIG_TRACE_HEADERS record the same way. It must do so
# without sed, which the build may not run (SYSTEM-DESIGN 2.2): a `sed` that
# fails and records its call is first on PATH.
#
# usage: depfile.sh [path/to/mig]
set -euo pipefail

ROOT=$(cd "$(dirname "${BASH_SOURCE[0]}")/../../.." && pwd)
MIG=${1:-$ROOT/Tools/mig/bin/mig}
DEFS=$ROOT/Tools/mig/tests/trivial.defs
OSFMK=$ROOT/Kernel/xnu/osfmk

fail() {
	echo "error: $1" >&2
	exit 1
}

[ -x "$MIG" ] || fail "$MIG is not built; run Tools/mig/build.sh first"

WORK=$(mktemp -d)
trap 'rm -rf "$WORK"' EXIT
mkdir -p "$WORK/shim" "$WORK/out"
cat >"$WORK/shim/sed" <<'SHIM'
#!/bin/sh
printf '%s\n' "$*" >>"${SED_LOG:?SED_LOG is not set}"
exit 1
SHIM
chmod 0755 "$WORK/shim/sed"

# The .defs file is named twice: the rewrite used to reuse the name of the
# -target array, so a second file was preprocessed with the first one's stub
# as an extra input.
STUB=$WORK/out/trivialUser.c
SED_LOG=$WORK/sed.log
(cd "$WORK" && SED_LOG=$SED_LOG PATH="$WORK/shim:$PATH" MIG_TRACE_HEADERS=$WORK/trace.json \
	"$MIG" -MD -I"$ROOT/Tools/mig/include" -I"$OSFMK" \
	-header /dev/null -user "$STUB" -server /dev/null "$DEFS" "$DEFS") ||
	fail "mig -MD over two .defs files failed"

[ ! -e "$SED_LOG" ] || fail "mig ran sed: $(cat "$SED_LOG")"
[ -s "$STUB.d" ] || fail "mig -MD wrote no $STUB.d; $WORK holds $(ls -m "$WORK")"
for stray in "$WORK"/*.d; do
	[ ! -e "$stray" ] || fail "mig -MD left $stray in the working directory"
done

rule=$(cat "$STUB.d")
[ "${rule%%:*}" = "$STUB" ] || fail "the rule's target is not $STUB: $rule"
prereqs=()
# shellcheck disable=SC2086 # split the rule into its words
for word in ${rule#*:}; do
	[ "$word" = "\\" ] || prereqs+=("$word")
done
[ "${prereqs[0]}" = "$DEFS" ] || fail "the first prerequisite is not $DEFS: $rule"
for prereq in "${prereqs[@]}"; do
	[ -f "$prereq" ] || fail "the rule names $prereq, which does not exist: $rule"
done
for inc in mach/std_types.defs mach/mach_types.defs; do
	printf '%s\n' "${prereqs[@]}" | grep -qxF "$OSFMK/$inc" ||
		fail "the rule does not name $OSFMK/$inc: $rule"
done

sources=$(grep -cF "\"source\":\"$DEFS\"" "$WORK/trace.json") || true
[ "$sources" -eq 2 ] ||
	fail "MIG_TRACE_HEADERS names $DEFS as the source $sources times, not 2: $(cat "$WORK/trace.json")"

echo "mig depfile test OK: -MD names $DEFS and its includes, without sed"
