#!/bin/bash
# SPDX-License-Identifier: BSD-2-Clause
# Copyright (c) 2026 The ravynOS Authors

# Fetch upstream llvm/llvm-project at the commit pinned in
# Tools/toolchain/llvm/_PROVENANCE into build/vendor/llvm-project, then drop
# the paths the llvm-project `prune` list in VENDORS names: files that carry
# GNU-family licence text, none of which the stage-1 build reads (ADR-17).
# The source is fetched at build time and never committed (SYSTEM-DESIGN.md
# S02: fetched tools live outside git).
#
# usage: fetch.sh [--refetch]
#
# A checkout must differ from the pinned commit by exactly the pruned paths and
# hold no GNU-family licence text (Tools/ci/licence-policy.sh); one at another
# commit is replaced, and any other difference is refused.
#
# Nothing here deletes files (AGENTS.md). A fetch goes into a new
# build/vendor-runs/llvm-project.* directory and moves into
# build/vendor/llvm-project when it is complete; a checkout it replaces
# (another commit, or any with --refetch) is moved to that run directory's
# replaced/. The run directories stay under the generated build/ tree until the
# user removes them.

set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
TREE="$(cd "$SCRIPT_DIR/../../.." && pwd)"
PIN="$SCRIPT_DIR/_PROVENANCE"
DEST="$TREE/build/vendor/llvm-project"
RUNS="$TREE/build/vendor-runs"

if [ "${1:-}" != "" ] && [ "$1" != "--refetch" ]; then
    echo "usage: $0 [--refetch]" >&2
    exit 2
fi

pin_line() {
    # pin_line <label>: read the value of a "* <label>: ..." line from _PROVENANCE
    local label=$1 line
    local prefix="* $label: "
    while IFS= read -r line; do
        case $line in
            "$prefix"*)
                printf '%s\n' "${line#"$prefix"}"
                return 0
                ;;
        esac
    done <"$PIN"
    return 0
}

URL="$(pin_line 'Upstream URL')"
TAG="$(pin_line 'Tag')"
COMMIT="$(pin_line 'Commit')"
for v in "$URL" "$TAG" "$COMMIT"; do
    if [ -z "$v" ]; then
        echo "error: Tools/toolchain/llvm/_PROVENANCE is missing a required line (Upstream URL/Tag/Commit)" >&2
        exit 1
    fi
done

# shellcheck source=Tools/ci/vendors.sh
. "$TREE/Tools/ci/vendors.sh"
vendors_read "$TREE/VENDORS"
mapfile -t prune < <(printf '%s' "${vendor_prunes[${vendor_index[llvm-project]}]}")
# shellcheck disable=SC2034 # licence-policy.sh reads `root`
root=$TREE
# shellcheck source=Tools/ci/licence-policy.sh
. "$TREE/Tools/ci/licence-policy.sh"

verify_tag_against_commit() {
    # The peeled tag object must resolve to the pinned commit, so the tag in the
    # provenance file cannot silently drift from the commit it claims to name.
    local peeled="" line sha ref
    # The peeled tag line is "<sha>\t<ref>^{}"; match the suffix as data rather
    # than running a text-processing host tool.
    while IFS= read -r line; do
        [ -n "$line" ] || continue
        read -r sha ref <<<"$line" || true
        case $ref in
            *"^{}")
                peeled=$sha
                break
                ;;
        esac
    done <<<"$(git ls-remote "$URL" "refs/tags/${TAG}^{}")"
    if [ -z "$peeled" ]; then
        while IFS= read -r line; do
            [ -n "$line" ] || continue
            read -r sha ref <<<"$line" || true
            peeled=$sha
            break
        done <<<"$(git ls-remote --tags --refs "$URL" "refs/tags/${TAG}")"
    fi
    if [ "$peeled" != "$COMMIT" ]; then
        echo "error: tag ${TAG} resolves to ${peeled:-<nothing>} upstream, not the pinned commit ${COMMIT}" >&2
        exit 1
    fi
}

at_pin() {
    [ -d "$DEST/.git" ] && [ "$(git -C "$DEST" rev-parse HEAD)" = "$COMMIT" ]
}

# prune_tree <dir>: remove the pruned paths from the index and the work tree,
# then require the checkout to differ from the pinned commit by exactly those
# deletions, as Tools/toolchain/buildtools/fetch.sh does. Untracked and ignored
# files count too: a header dropped into the tree would change the build
# without changing the commit, and a pruned path that came back shows up as
# untracked. A prune path upstream does not have leaves no deletion and fails
# the same comparison. Last, no file left may hold GNU-family licence text, so
# a new pin that brings some fails here rather than in a review.
prune_tree() {
    local dir=$1 p want
    for p in "${prune[@]}"; do
        git -C "$dir" rm -q --ignore-unmatch -- "$p"
    done
    want=$(for p in "${prune[@]}"; do printf 'D  %s\n' "$p"; done | LC_ALL=C sort)
    if [ "$(git -C "$dir" status --porcelain --ignored)" != "$want" ]; then
        echo "error: ${dir#"$TREE"/} differs from $COMMIT by more than its pruned paths; refusing to build from it (--refetch):" >&2
        git -C "$dir" status --porcelain --ignored >&2
        exit 1
    fi
    licence_scan_tree "$dir" || {
        echo "error: ${dir#"$TREE"/} holds GNU-family licence text; prune it in VENDORS or stop (ADR-17)" >&2
        exit 1
    }
}

# A checkout already at the pin is pruned again in place, so the same check
# holds for it as for a new fetch.
if [ "${1:-}" != "--refetch" ] && at_pin; then
    prune_tree "$DEST"
    echo "llvm fetch: already at pinned commit ${COMMIT:0:12} in ${DEST#"$TREE"/}"
    exit 0
fi

echo "llvm fetch: verifying tag ${TAG} against pinned commit"
verify_tag_against_commit

mkdir -p "$RUNS"
run=$(mktemp -d "$RUNS/llvm-project.XXXXXX")
fresh=$run/tree
echo "llvm fetch: shallow-cloning ${URL} at ${COMMIT:0:12} into ${fresh#"$TREE"/}"
git init -q "$fresh"
git -C "$fresh" fetch -q --depth 1 "$URL" "$COMMIT"
git -C "$fresh" checkout -q --detach FETCH_HEAD
[ "$(git -C "$fresh" rev-parse HEAD)" = "$COMMIT" ] || {
    echo "error: fetched tree in $fresh is not at the pinned commit ${COMMIT}" >&2
    exit 1
}
prune_tree "$fresh"
# Between the two moves build/vendor/llvm-project does not exist; a crash there
# leaves both trees in $run, and the next run simply fetches again.
if [ -e "$DEST" ]; then
    mv -T "$DEST" "$run/replaced"
    echo "llvm fetch: moved the previous ${DEST#"$TREE"/} to ${run#"$TREE"/}/replaced"
fi
mkdir -p "$(dirname "$DEST")"
mv -T "$fresh" "$DEST"
echo "llvm fetch: fetched ${COMMIT} (tag ${TAG}), pruned ${#prune[@]} paths"
