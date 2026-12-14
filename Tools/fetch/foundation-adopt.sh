#!/bin/bash
# SPDX-License-Identifier: BSD-2-Clause
# Copyright (c) 2026 The ravynOS Authors
#
# Stages the three trees lane B adopts -- Foundation (MIT), CoreFoundation
# (APSL-2.0) and objc4 (APSL-2.0) -- out of this repository's own history, where
# they already exist on the `darwin` branch, and audits what it staged.
#
#   Tools/fetch/foundation-adopt.sh --dry-run
#   Tools/fetch/foundation-adopt.sh
#   Tools/fetch/foundation-adopt.sh --ref origin/darwin --dest build/vendor/adopt
#
# Nothing is written outside --dest (build/vendor/adopt by default, inside the
# git-ignored build area), and the index and working tree are never touched.
# A copyleft licence anywhere in the staged files fails the run: ADR-17 and
# ADR-39 admit MIT, BSD and APSL only. Nothing is deleted on failure; the run
# names the offending files so the prune can be written deliberately.
#
# Docs/design/15-foundation.md section 2 records what is being staged and why.

set -uo pipefail

root=$(CDPATH="" cd -- "$(dirname -- "$0")/../.." && pwd) || exit 1
ref=origin/darwin
dest=$root/build/vendor/adopt
dry_run=0

usage() {
    cat <<'EOF'
usage: foundation-adopt.sh [--ref <ref>] [--dest <dir>] [--dry-run]

  --ref <ref>    git ref to stage from (default: origin/darwin)
  --dest <dir>   where to stage (default: build/vendor/adopt)
  --dry-run      print the plan and the ref's commit, stage nothing
  --help         this text
EOF
}

while [ "$#" -gt 0 ]; do
    case "$1" in
        --ref) ref=$2; shift ;;
        --dest) dest=$2; shift ;;
        --dry-run) dry_run=1 ;;
        --help | -h) usage; exit 0 ;;
        *)
            echo "error: unknown argument: $1" >&2
            usage >&2
            exit 2
            ;;
    esac
    shift
done

# The trees, and the licence each is expected to carry, for the summary.
trees=(Frameworks/Foundation Frameworks/CoreFoundation Libraries/objc4)

if ! commit=$(git -C "$root" rev-parse --verify --quiet "$ref"); then
    echo "error: ref '$ref' does not exist in this repository." >&2
    echo "       fetch it first (git fetch origin darwin:refs/remotes/origin/darwin)" >&2
    exit 1
fi

if [ "$dry_run" -eq 1 ]; then
    printf 'dry run\n'
    printf '  ref:    %s (%s)\n' "$ref" "$commit"
    printf '  dest:   %s\n' "$dest"
    printf '  trees:\n'
    for t in "${trees[@]}"; do
        n=$(git -C "$root" ls-tree -r --name-only "$ref" -- "$t" | wc -l | tr -d ' ')
        printf '    %s (%s files)\n' "$t" "$n"
    done
    printf 'nothing staged\n'
    exit 0
fi

mkdir -p "$dest" || exit 1

printf 'staging %s (%s) into %s\n' "$ref" "$commit" "$dest"
if ! git -C "$root" archive --format=tar "$ref" -- "${trees[@]}" | tar -x -C "$dest"; then
    echo "error: staging from '$ref' failed; the dest may be incomplete." >&2
    exit 1
fi

# Licence classification of one staged file, from its own header. Files without
# a header are counted separately: Foundation's MIT text lives in its
# LICENSE.txt, and CF/objc4 carry APPLE_LICENSE at the tree root.
classify() {
    local f=$1 head_text
    head_text=$(head -40 -- "$f" 2>/dev/null) || return 1
    # Whole phrases, not bare acronyms: 'MPL' alone matches "example" and 'GPL'
    # matches "GPL" inside ordinary prose, which made the first run report 1026
    # copyleft files in an MIT/APSL tree.
    if printf '%s\n' "$head_text" |
        grep -qiE 'GNU (General|Lesser General|Affero) Public License|Mozilla Public License|SPDX-License-Identifier: *(A|L)?GPL|(^|[^A-Za-z])(A|L)?GPL-[23]'; then
        printf 'copyleft\n'
    elif printf '%s\n' "$head_text" | grep -qiE 'APPLE_LICENSE_HEADER_START|Apple Public Source License|SPDX-License-Identifier: *APSL'; then
        printf 'APSL-2.0\n'
    elif printf '%s\n' "$head_text" | grep -qiE 'Permission is hereby granted, free of charge'; then
        printf 'MIT\n'
    elif printf '%s\n' "$head_text" | grep -qiE 'SPDX-License-Identifier: BSD-2-Clause'; then
        printf 'BSD-2-Clause\n'
    elif printf '%s\n' "$head_text" | grep -qiE 'SPDX-License-Identifier: Apache-2.0'; then
        printf 'Apache-2.0\n'
    else
        printf 'none\n'
    fi
}

mit=0 apsl=0 bsd=0 apache=0 noheader=0 copyleft=0 other=0 lines=0 files=0
copyleft_list=()

while IFS= read -r f; do
    files=$((files + 1))
    lines=$((lines + $(wc -l <"$f" | tr -d ' ')))
    case "$(classify "$f")" in
        MIT) mit=$((mit + 1)) ;;
        APSL-2.0) apsl=$((apsl + 1)) ;;
        BSD-2-Clause) bsd=$((bsd + 1)) ;;
        Apache-2.0) apache=$((apache + 1)) ;;
        copyleft) copyleft=$((copyleft + 1)); copyleft_list+=("$f") ;;
        none) noheader=$((noheader + 1)) ;;
        *) other=$((other + 1)) ;;
    esac
done < <(find "$dest" -type f \( -name '*.c' -o -name '*.h' -o -name '*.m' -o -name '*.mm' \
    -o -name '*.s' -o -name '*.S' -o -name '*.cpp' -o -name 'LICENSE*' \) | sort)

printf '\nlicence            files\n'
printf -- '------------------ -----\n'
printf 'MIT                %5d\n' "$mit"
printf 'APSL-2.0           %5d\n' "$apsl"
printf 'BSD-2-Clause       %5d\n' "$bsd"
printf 'Apache-2.0         %5d\n' "$apache"
printf 'no header          %5d\n' "$noheader"
printf 'copyleft           %5d\n' "$copyleft"
printf 'other              %5d\n' "$other"
printf 'total              %5d files, %d lines\n' "$files" "$lines"

printf '\nper tree\n'
for t in "${trees[@]}"; do
    base=$dest/$t
    [ -d "$base" ] || { printf '  %-28s (absent)\n' "$t"; continue; }
    n=$(find "$base" -type f | wc -l | tr -d ' ')
    l=$(find "$base" -type f -exec cat {} + 2>/dev/null | wc -l | tr -d ' ')
    printf '  %-28s %5s files, %s lines\n' "$t" "$n" "$l"
done

if [ "$copyleft" -ne 0 ]; then
    printf '\nerror: %d staged file(s) carry a copyleft licence; this staging is not\n' "$copyleft" >&2
    echo '       admissible under ADR-17/ADR-39. Nothing was deleted:' >&2
    printf '       %s\n' "${copyleft_list[@]}" >&2
    exit 1
fi

printf '\nstaged %d files; no copyleft found; safe to adopt file by file.\n' "$files"
