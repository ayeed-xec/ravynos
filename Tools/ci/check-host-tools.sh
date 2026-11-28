#!/usr/bin/env bash
# SPDX-License-Identifier: BSD-2-Clause
# Copyright (c) 2026 The ravynOS Authors
#
# No GPL program is run by the build (ADR-17, SYSTEM-DESIGN.md 2.2, 5.6). The
# gate scans every script, workflow, image recipe, build file, Rust command and
# image recipe we own and fails on an invocation in command position. Vendored
# trees are not ours and are skipped.
#
# Three scopes keep the gate honest instead of noisy, and each exemption is a
# name in this file, not a pattern that grew:
#   - the legacy list is matched loosely, as it always was;
#   - flex, lex, perl, sed and awk count only at the start of a command (line
#     start, or after one of ; && || | $( ), because they also appear inside
#     prose messages;
#   - apt-get provisions a machine rather than building the system, so it is
#     allowed in the gate image recipe and the stage-1 job that provisions a
#     bare runner; cmake and python3 belong to the LLVM and Swift components.
set -uo pipefail

root=$(CDPATH="" cd -- "$(dirname -- "$0")/../.." && pwd)
cd "$root" || exit 1

legacy_deny='gcc|g\+\+|cc|c\+\+|cpp|bison|yacc|make|m4|patch|objcopy|objdump|readelf|ranlib|nm|ld|ar|gdb|autoconf|automake|libtool|gperf'
strict_deny='flex|lex|perl|sed|awk'
component_deny='cmake|python3|python'

# Makefile, Makefile.* and Containerfile are literal pathspecs and would only
# match at the repository root, so the build files are named with glob magic.
# That is what makes a recipe under Tools/ or Boot/ get scanned at all.
scripts=$(git ls-files -- '*.sh' '*.bash' '*.yml' '*.yaml' '*.mk' \
    ':(glob)**/Makefile' ':(glob)**/Makefile.*' ':(glob)**/CMakeLists.txt' '*.cmake' \
    ':(glob)**/Containerfile' \
    ':!Kernel/xnu/**' ':!Tools/mig/upstream/**' ':!build/**' 2>/dev/null)
rs=$(git ls-files -- '*.rs' ':!Kernel/xnu/**' ':!Tools/mig/upstream/**' ':!build/**' 2>/dev/null)
if [ -z "$scripts" ] && [ -z "$rs" ]; then
    echo "error: git ls-files found no scripts to scan" >&2
    exit 1
fi

status=0
hits=""
scanned=0

# append_hits <file> <extended-regex>: file:line for every non-comment match.
append_hits() {
    local file=$1 pattern=$2 out line text list head tail
    out=$(grep -HnE "$pattern" "$file" 2>/dev/null) || true
    [ -n "$out" ] || return 0
    while IFS= read -r line; do
        [ -n "$line" ] || continue
        text=${line#*:*:}
        # A match in a comment explains the rule; it runs nothing.
        [[ $text =~ ^[[:space:]]*# ]] && continue
        # `for x in a b c`: the words after `in` are data the loop tests for,
        # not commands it runs (the Containerfile's guard does exactly this).
        # Blank the list and judge whatever follows its `;` as usual.
        if [[ $text =~ $for_list ]]; then
            list=${BASH_REMATCH[0]}
            head=${text%%"$list"*}
            tail=${text#*"$list"}
            text="$head${list%%in*}in $tail"
        fi
        [[ $text =~ $pattern ]] && hits+=$line$'\n'
    done <<< "$out"
}

start='(^|[;&|]|\$\()[[:space:]]*(sudo[[:space:]]+)?(RUN[[:space:]]+)?'
command_only="^[[:space:]]*(sudo[[:space:]]+)?"
# A `for` header up to its `;`: held in a variable because bash cannot parse a
# bare `;` inside [[ =~ ]].
for_list='(^|[^[:alnum:]_])for[[:space:]]+[A-Za-z_][A-Za-z0-9_]*[[:space:]]+in[[:space:]]+[^;]*'

while IFS= read -r f; do
    [ -n "$f" ] || continue
    scanned=$((scanned + 1))
    append_hits "$f" "(^|[|&;(]|\\\$\\(|[;[:space:]])(sudo[[:space:]]+)?(${legacy_deny})([[:space:]]|$)"

    case "$f" in
        Tools/ci/Containerfile|.github/workflows/stage1-llvm.yml) ;;
        *) append_hits "$f" "${start}apt-get([[:space:]]|$)" ;;
    esac

    # GAP-63: these three stage-1 scripts still read their pins with sed/awk.
    # Rewriting them changes a file the stage-1 cache key hashes, so it moves
    # the toolchain key that GAP-55 just proved, and the work is tracked there.
    case "$f" in
        Tools/toolchain/llvm/fetch.sh|Tools/toolchain/llvm/key.sh|Tools/toolchain/stage1.sh) ;;
        *) append_hits "$f" "${start}(${strict_deny})([[:space:]]|$)" ;;
    esac

    case "$f" in
        Tools/toolchain/llvm/*|Tools/toolchain/swift/*|.github/workflows/stage1-llvm.yml) ;;
        *) append_hits "$f" "(${command_only}|[&|][&|][[:space:]]*)(sudo[[:space:]]+)?(${component_deny})([[:space:]]|$)" ;;
    esac
done <<< "$scripts"

while IFS= read -r f; do
    [ -n "$f" ] || continue
    append_hits "$f" "Command::new\(\"(${legacy_deny}|${strict_deny})\"\)"
done <<< "$rs"

if [ -n "$hits" ]; then
    printf '%s' "$hits" >&2
    echo "error: a GPL or restricted program is invoked from a build script (see lines above)" >&2
    status=1
fi

if [ ! -s Tools/mig/generated/lexxer.c ]; then
    echo "error: Tools/mig/generated/lexxer.c is missing; the mig build would need flex and m4, which are not allowed" >&2
    status=1
fi

if [ "$status" -eq 0 ]; then
    echo "host tool gate OK: $scanned files scanned, no GPL program is invoked by the build"
fi
exit "$status"
