#!/bin/bash
# SPDX-License-Identifier: BSD-2-Clause
# Copyright (c) 2026 The ravynOS Authors

# Fetch one `fetch = true` tree from VENDORS into build/vendor/<name> at its
# pinned commit, then drop the paths its `prune` list names: copyleft files the
# build never uses, which the tree must not hold (ADR-17, ADR-37). The tree is
# never committed; a checkout that is at another commit, has local edits or
# holds a pruned path again is refetched or refused.
#
# usage: fetch.sh <name> [--refetch]
#
# Nothing here deletes files (AGENTS.md). A fetch goes into a new
# build/vendor-runs/<name>.* directory and moves into build/vendor/<name> when
# it is complete; a checkout it replaces (another commit, or any with
# --refetch) is moved to that run directory's replaced/. The run directories
# stay under the generated build/ tree until the user removes them.

set -euo pipefail

if [ "$#" -lt 1 ] || [ "$#" -gt 2 ] || { [ "$#" -eq 2 ] && [ "$2" != "--refetch" ]; }; then
    echo "usage: $0 <name> [--refetch]" >&2
    exit 2
fi

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="$(cd "$SCRIPT_DIR/../../.." && pwd)"
NAME=$1
DEST="$ROOT/build/vendor/$NAME"
RUNS="$ROOT/build/vendor-runs"

mapfile -t pin < <(bash "$SCRIPT_DIR/vendor-pin.sh" "$NAME")
[ "${#pin[@]}" -eq 3 ] || exit 1
URL=${pin[0]} TAG=${pin[1]} COMMIT=${pin[2]}

at_pin() {
    [ -d "$DEST/.git" ] && [ "$(git -C "$DEST" rev-parse HEAD)" = "$COMMIT" ]
}

# shellcheck source=Tools/ci/vendors.sh
. "$ROOT/Tools/ci/vendors.sh"
vendors_read "$ROOT/VENDORS"
mapfile -t prune < <(printf '%s' "${vendor_prunes[${vendor_index[$NAME]}]}")

# prune_tree <dir>: remove the pruned paths from the index and the work tree, then
# require the checkout to differ from the pinned commit by exactly those
# deletions. Untracked and ignored files count too: a header dropped into the
# tree would change the build without changing the commit, and a pruned path
# that came back shows up as untracked. A prune path upstream does not have
# leaves no deletion and fails the same comparison.
prune_tree() {
    local dir=$1 p want
    for p in "${prune[@]}"; do
        git -C "$dir" rm -q --ignore-unmatch -- "$p"
    done
    want=$(for p in "${prune[@]}"; do printf 'D  %s\n' "$p"; done | LC_ALL=C sort)
    if [ "$(git -C "$dir" status --porcelain --ignored)" != "$want" ]; then
        echo "error: ${dir#"$ROOT"/} differs from $COMMIT by more than its pruned paths; refusing to build from it (--refetch):" >&2
        git -C "$dir" status --porcelain --ignored >&2
        exit 1
    fi
}

# A checkout already at the pin is pruned again in place, so the same check
# holds for it as for a new fetch: git rm takes out a pruned path that is
# tracked again (say, after `git checkout .`), and the comparison refuses one
# that came back untracked.
if [ "${2:-}" != "--refetch" ] && at_pin; then
    prune_tree "$DEST"
    echo "fetch $NAME: already at ${COMMIT:0:12}"
    exit 0
fi

# The tag must still name the pinned commit upstream, so the pin cannot claim a
# release it is not. Annotated tags are peeled; lightweight tags are not.
peeled=$(git ls-remote "$URL" "refs/tags/$TAG^{}" "refs/tags/$TAG" |
    while read -r sha ref; do
        if [ "$ref" = "refs/tags/$TAG^{}" ]; then echo "$sha"; fi
    done)
if [ -z "$peeled" ]; then
    peeled=$(git ls-remote "$URL" "refs/tags/$TAG" | cut -f1)
fi
if [ "$peeled" != "$COMMIT" ]; then
    echo "error: $NAME tag $TAG is ${peeled:-<missing>} upstream, VENDORS pins $COMMIT" >&2
    exit 1
fi

mkdir -p "$RUNS"
run=$(mktemp -d "$RUNS/$NAME.XXXXXX")
tree=$run/tree
git init -q "$tree"
git -C "$tree" fetch -q --depth 1 "$URL" "$COMMIT"
git -C "$tree" checkout -q --detach FETCH_HEAD
[ "$(git -C "$tree" rev-parse HEAD)" = "$COMMIT" ] || {
    echo "error: fetched $NAME in $tree is not at $COMMIT" >&2
    exit 1
}
prune_tree "$tree"
# Between the two moves build/vendor/<name> does not exist; a crash there
# leaves both trees in $run, and the next run simply fetches again.
if [ -e "$DEST" ]; then
    mv -T "$DEST" "$run/replaced"
    echo "fetch $NAME: moved the previous ${DEST#"$ROOT"/} to ${run#"$ROOT"/}/replaced"
fi
mkdir -p "$(dirname "$DEST")"
mv -T "$tree" "$DEST"
echo "fetch $NAME: $TAG at ${COMMIT:0:12}"
