#!/usr/bin/env bash
# SPDX-License-Identifier: BSD-2-Clause
# Copyright (c) 2026 The ravynOS Authors
#
# No GPL program is run by the build (ADR-17, SYSTEM-DESIGN.md 2.2, 5.6). The
# gate scans every script, workflow, image recipe, build file and Rust command
# we own and fails on an invocation in command position. Vendored trees are not
# ours and are skipped.
#
# A command position is the start of a line, of a Makefile recipe or a YAML
# `run:`, or what follows ; & | && || ( { $( or a backtick, and the command a
# wrapper runs: sudo, exec, env, xargs, time, command, nohup, nice, timeout,
# the shell keywords that take a command, find's -exec, and the string of
# `sh -c`. A program is matched by its basename, so /usr/bin/sed is sed.
#
# Three scopes keep the gate honest instead of noisy, and each exemption is a
# name in this file, not a pattern that grew:
#   - the legacy list is also matched after any blank, as it always was;
#   - apt-get provisions a machine rather than building the system, so it is
#     allowed in the gate image recipe and the stage-1 job that provisions a
#     bare runner; cmake and python3 belong to the LLVM and Swift components.
set -uo pipefail

root=$(CDPATH="" cd -- "$(dirname -- "$0")/../.." && pwd)
cd "$root" || exit 1

legacy_deny='gcc|g\+\+|cc|c\+\+|cpp|bison|yacc|make|m4|patch|objcopy|objdump|readelf|ranlib|nm|ld|ar|gdb|autoconf|automake|libtool|gperf'
# GNU binutils, make, sed, awk and patch under their GNU names, GRUB, and the
# generators that run m4 or are GPL themselves.
strict_deny='flex|lex|perl|sed|gsed|awk|gawk|gmake|gpatch|as|strip|size|strings|addr2line|c\+\+filt|elfedit|gprof|ld\.bfd|ld\.gold|gold|grub2?-[[:alnum:]-]+'
component_deny='cmake|python3?'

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
        # A match in a comment explains the rule; it runs nothing. A #! line
        # names the interpreter that runs the file, so it is not a comment.
        [[ $text =~ ^[[:space:]]*# && ! $line =~ ^[^:]*:1:#! ]] && continue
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

q="[\"']"
word='[^[:space:]]+'
assign='[A-Za-z_][A-Za-z0-9_]*=[^[:space:]]*'
wrapper='sudo|exec|env|xargs|time|command|builtin|nohup|nice|ionice|stdbuf|timeout|shell|if|then|elif|else|while|until|do|!|RUN'
# The words a wrapper takes before its command: options, counts, `{}` and
# assignments, as in `xargs -n 1 sed` or `env LC_ALL=C awk`.
wrapper_arg="(-$word|[0-9][^[:space:]]*|\\{\\}|$assign)"
sh_c="([^[:space:]]*/)?(ba|da|k|z)?sh[[:space:]]+(-[[:alnum:]]+[[:space:]]+)*-[[:alpha:]]*c[[:space:]]+"
# A subshell or group opens a command only where a command could start, so a
# parenthesis inside a message is not one.
wrapped="(([^[:space:]]*/)?($wrapper)[[:space:]]+($wrapper_arg[[:space:]]+)*|$assign[[:space:]]+|$sh_c|[({][[:space:]]*)*"
# find runs what follows -exec, wherever on the line it stands.
lead="(^|[;&|\`]|\\\$\\(|run:|[[:space:]]-(exec|execdir|ok|okdir)[[:space:]])[[:space:]]*$wrapped"
path="[^[:space:]\"'\`;|&()]*/"
# command_at <names> [<recipe prefix>]: one of <names>, by basename, in command
# position. A quoted name must close its quote, which keeps an alternation
# such as 'make|gperf' in a string from reading as a pipe into gperf.
command_at() {
    printf '%s' "$lead${2:-}($q?($path)?($1)([[:space:];&)\`]|\$)|$q($path)?($1)$q)"
}
# A `for` header up to its `;`: held in a variable because bash cannot parse a
# bare `;` inside [[ =~ ]].
for_list='(^|[^[:alnum:]_])for[[:space:]]+[A-Za-z_][A-Za-z0-9_]*[[:space:]]+in[[:space:]]+[^;]*'

while IFS= read -r f; do
    [ -n "$f" ] || continue
    scanned=$((scanned + 1))
    append_hits "$f" "(^|[|&;(]|\\\$\\(|[;[:space:]])(sudo[[:space:]]+)?(${legacy_deny})([[:space:]]|$)"
    # A Makefile recipe line may start with @, + or -.
    case "$f" in
        *Makefile|*Makefile.*|*.mk) recipe='[-@+]*' ;;
        *) recipe='' ;;
    esac
    append_hits "$f" "$(command_at "${legacy_deny}|${strict_deny}" "$recipe")"
    # `#!/usr/bin/env perl` names a program as much as a command line does.
    append_hits "$f" "^#!.*[/[:space:]](${legacy_deny}|${strict_deny})([[:space:]]|$)"

    case "$f" in
        Tools/ci/Containerfile|.github/workflows/stage1-llvm.yml) ;;
        *) append_hits "$f" "$(command_at apt-get)" ;;
    esac

    case "$f" in
        Tools/toolchain/llvm/*|Tools/toolchain/swift/*|.github/workflows/stage1-llvm.yml) ;;
        *) append_hits "$f" "$(command_at "${component_deny}")" ;;
    esac
done <<< "$scripts"

# Rust runs a program through Command::new and writes ninja rules whose
# `command =` is a shell command line.
rs_deny="${legacy_deny}|${strict_deny}"
while IFS= read -r f; do
    [ -n "$f" ] || continue
    scanned=$((scanned + 1))
    append_hits "$f" "Command::new\\([[:space:]]*\"([^\"]*/)?(${rs_deny})\""
    append_hits "$f" "command[[:space:]]*=[[:space:]]*$wrapped([^\"\\\\]*([;&|]|\\\$\\()[[:space:]]*$wrapped)?$q?([^[:space:]\"'\`;|&()]*/)?(${rs_deny})([[:space:]\"'\`;|&)\\\\]|\$)"
done <<< "$rs"

if [ -n "$hits" ]; then
    # A line can match more than one rule; it is reported once.
    printf '%s' "$hits" | sort -t: -k1,1 -k2,2n -u >&2
    echo "error: a GPL or restricted program is invoked from a build script (see lines above)" >&2
    status=1
fi

if [ ! -s Tools/mig/scanner/lexxer.c ]; then
    echo "error: Tools/mig/scanner/lexxer.c is missing; the mig build would need flex and m4, which are not allowed" >&2
    status=1
fi

if [ "$status" -eq 0 ]; then
    echo "host tool gate OK: $scanned files scanned, no GPL program is invoked by the build"
fi
exit "$status"
