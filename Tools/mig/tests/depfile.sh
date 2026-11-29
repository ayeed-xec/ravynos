#!/bin/bash
# SPDX-License-Identifier: BSD-2-Clause
# Copyright (c) 2026 The ravynOS Authors
#
# `mig -MD` writes <output>.d beside each output: a make rule saying that the
# output depends on the .defs file and on everything that file includes. mig
# preprocesses a temporary copy, so the rule clang writes names that copy and a
# temporary object; the driver rewrites both, and the MIG_TRACE_HEADERS record
# the same way. It must do so without sed, which the build may not run
# (SYSTEM-DESIGN 2.2): a `sed` that fails and records its call is first on PATH.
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
# mig runs from the work directory below, so a relative path is made absolute.
MIG=$(cd "$(dirname "$MIG")" && pwd)/$(basename "$MIG")

# Left in place for inspection; nothing here deletes files (AGENTS.md).
WORK=$(mktemp -d)
mkdir -p "$WORK/shim" "$WORK/out" "$WORK/hdr dir" "$WORK/src"
cat >"$WORK/shim/sed" <<'SHIM'
#!/bin/sh
printf '%s\n' "$*" >>"${SED_LOG:?SED_LOG is not set}"
exit 1
SHIM
chmod 0755 "$WORK/shim/sed"
SED_LOG=$WORK/sed.log

mig() {
	(cd "$WORK" && SED_LOG=$SED_LOG PATH="$WORK/shim:$PATH" \
		"$MIG" -MD -I"$ROOT/Tools/mig/include" -I"$OSFMK" "$@")
}

# check_rule <output> <defs>: <output>.d is one rule, for <output>, whose first
# prerequisite is <defs> and whose others are files that exist, among them
# XNU's std_types.defs and mach_types.defs.
check_rule() {
	local out=$1 defs=$2 rule word words=()
	[ -s "$out.d" ] || fail "mig -MD wrote no $out.d; $(dirname "$out") holds $(ls -m "$(dirname "$out")")"
	rule=$(<"$out.d")
	# Join continuation lines, split on blanks that are not escaped, and undo
	# make's escapes: "\ " for a blank, "\#" for #, "$$" for $.
	rule=${rule//$'\\\n'/ }
	rule=${rule//\\ /$'\x1f'}
	# shellcheck disable=SC2086 # split the rule into its words
	for word in $rule; do
		word=${word//$'\x1f'/ }
		word=${word//\\#/#}
		words+=("${word//\$\$/\$}")
	done
	[ "${words[0]}" = "$out:" ] || fail "$out.d is not a rule for $out: $(<"$out.d")"
	[ "${words[1]}" = "$defs" ] || fail "the first prerequisite in $out.d is not $defs: $(<"$out.d")"
	for word in "${words[@]:1}"; do
		[ -f "$word" ] || fail "$out.d names $word, which does not exist: $(<"$out.d")"
	done
	for word in mach/std_types.defs mach/mach_types.defs; do
		printf '%s\n' "${words[@]}" | grep -qxF "$OSFMK/$word" ||
			fail "$out.d does not name $OSFMK/$word: $(<"$out.d")"
	done
}

# The .defs file is named twice: the rewrite used to reuse the name of the
# -target array, so a second file was preprocessed with the first one's stub
# as an extra input.
MIG_TRACE_HEADERS=$WORK/trace.json mig -header /dev/null -user "$WORK/out/trivialUser.c" \
	-server /dev/null "$DEFS" "$DEFS" || fail "mig -MD over two .defs files failed"
[ ! -e "$SED_LOG" ] || fail "mig ran sed: $(cat "$SED_LOG")"
check_rule "$WORK/out/trivialUser.c" "$DEFS"
sources=$(grep -cF "\"source\":\"$DEFS\"" "$WORK/trace.json") || true
[ "$sources" -eq 2 ] ||
	fail "MIG_TRACE_HEADERS names $DEFS as the source $sources times, not 2: $(cat "$WORK/trace.json")"

# clang wraps the rule at about 75 columns, so a long name pushes the
# temporary copy off the first line.
LONG=$WORK/src/a_rather_long_interface_definition_name.defs
cp "$DEFS" "$LONG"
mig -header /dev/null -user "$WORK/src/longUser.c" -server /dev/null "$LONG" ||
	fail "mig -MD over $LONG failed"
check_rule "$WORK/src/longUser.c" "$LONG"

# Outputs in two directories, one with a blank in its name, get a rule each.
mig -header "$WORK/hdr dir/trivial.h" -user "$WORK/src/trivialUser.c" -server /dev/null "$DEFS" ||
	fail "mig -MD with outputs in two directories failed"
check_rule "$WORK/hdr dir/trivial.h" "$DEFS"
check_rule "$WORK/src/trivialUser.c" "$DEFS"

# make needs $, # and blanks escaped in the output and the .defs file; clang
# writes a backslash in the temporary copy's path (from TMPDIR) as /.
ODD="$WORK/odd \$x#y"
mkdir -p "$ODD" "$WORK/tmp\\dir"
cp "$DEFS" "$ODD/trivial.defs"
TMPDIR="$WORK/tmp\\dir" mig -header /dev/null -user "$ODD/trivialUser.c" -server /dev/null \
	"$ODD/trivial.defs" || fail "mig -MD with \$, # and blanks in its paths failed"
check_rule "$ODD/trivialUser.c" "$ODD/trivial.defs"

# No output, no rule: nothing may land in the working directory.
mig -header /dev/null -user /dev/null -server /dev/null "$DEFS" 2>"$WORK/null.err" ||
	fail "mig -MD with every output on /dev/null failed"
for stray in "$WORK"/*.d "$WORK"/.d; do
	[ ! -e "$stray" ] || fail "mig -MD left $stray in the working directory"
done

# Without -header, mig.sh can only guess the header's name (migcom names it
# after the subsystem, mig_trivial.h); a stale file under the guessed name
# gets no rule, and mig says that it wrote none.
touch "$WORK/trivial.h"
mig "$DEFS" 2>"$WORK/default.err" || fail "mig -MD with default outputs failed"
[ ! -e "$WORK/trivial.h.d" ] || fail "mig -MD wrote a rule for $WORK/trivial.h, which this run did not write"
grep -qF "wrote no rule for $DEFS" "$WORK/default.err" ||
	fail "mig -MD wrote no rule and did not say so: $(cat "$WORK/default.err")"

# A rule that cannot be written is an error, not a silent success.
mkdir "$WORK/out/blocked.c.d"
if mig -header /dev/null -user "$WORK/out/blocked.c" -server /dev/null "$DEFS" 2>"$WORK/blocked.err"; then
	fail "mig -MD exited 0 although $WORK/out/blocked.c.d could not be written"
fi
grep -qF "cannot write $WORK/out/blocked.c.d" "$WORK/blocked.err" ||
	fail "mig -MD failed without naming $WORK/out/blocked.c.d: $(cat "$WORK/blocked.err")"

echo "mig depfile test OK: -MD writes a rule per output, for long names and any directory, without sed"
