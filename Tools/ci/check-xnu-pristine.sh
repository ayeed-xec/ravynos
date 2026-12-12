#!/bin/bash
# SPDX-License-Identifier: BSD-2-Clause
# Copyright (c) 2026 The ravynOS Authors
#
# Kernel/xnu is a pristine upstream tree: every local change is a patch in
# Kernel/patches, applied by rvpatch to the build copy (SYSTEM-DESIGN.md S01,
# ADR-10). `rv vendors check` compares HEAD's tree id with VENDORS, so an edit
# that is not committed is invisible to it. This check reads the working tree
# too, and holds the manifest and provenance to the same pin.

set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
cd "$ROOT"
. Tools/ci/vendors.sh

fail() {
	printf 'error: xnu pristine: %s\n' "$*" >&2
	exit 1
}

vendors_read "$ROOT/VENDORS"
i=$(vendor_index_of xnu) || i=''
[ -n "$i" ] || fail "VENDORS has no xnu entry"
path=${vendor_paths[i]}
tag=${vendor_tags[i]}
commit=${vendor_commits[i]}
tree=${vendor_trees[i]}

[ -n "$tree" ] || fail "the VENDORS xnu entry pins no tree id"
[ -d "$path" ] || fail "$path is missing"
git rev-parse --is-inside-work-tree >/dev/null 2>&1 ||
	fail "$path is not in a git work tree, so its pin cannot be checked"

# Read in bash, not awk or sed (SYSTEM-DESIGN.md 2.2): the first `tag = "…"`
# line of the [vendored] section, and the first `* Tag:` and `* Commit:` lines
# of _PROVENANCE.
manifest_tag=""
section=0
while IFS= read -r line; do
	case $line in
	"[vendored]"*) section=1 ;;
	"["*) section=0 ;;
	*)
		if [ "$section" -eq 1 ] && [[ $line =~ ^[[:space:]]*tag[[:space:]]*=[[:space:]]*\"([^\"]*)\" ]]; then
			manifest_tag=${BASH_REMATCH[1]}
			break
		fi
		;;
	esac
done <Kernel/manifest.toml
[ "$manifest_tag" = "$tag" ] ||
	fail "Kernel/manifest.toml [vendored] tag '$manifest_tag' is not the VENDORS tag '$tag'"

provenance_tag=""
provenance_commit=""
while IFS= read -r line; do
	if [ -z "$provenance_tag" ] && [[ $line =~ ^\*\ Tag:[[:space:]]*(.*)$ ]]; then
		provenance_tag=${BASH_REMATCH[1]}
	elif [ -z "$provenance_commit" ] && [[ $line =~ ^\*\ Commit:[[:space:]]*(.*)$ ]]; then
		provenance_commit=${BASH_REMATCH[1]}
	fi
done <Kernel/_PROVENANCE
[ "$provenance_tag" = "$tag" ] ||
	fail "Kernel/_PROVENANCE tag '$provenance_tag' is not the VENDORS tag '$tag'"
[ "$provenance_commit" = "$commit" ] ||
	fail "Kernel/_PROVENANCE commit '$provenance_commit' is not the VENDORS commit '$commit'"

head_tree=$(git rev-parse --verify "HEAD:$path" 2>/dev/null) ||
	fail "$path is not tracked at HEAD"
[ "$head_tree" = "$tree" ] ||
	fail "HEAD's $path tree is $head_tree, VENDORS pins $tree"

dirty=$(git status --porcelain --ignored=matching --untracked-files=all -- "$path")
if [ -n "$dirty" ]; then
	printf 'error: xnu pristine: %s has local changes; every change belongs in Kernel/patches:\n%s\n' \
		"$path" "$dirty" >&2
	exit 1
fi

printf 'xnu pristine: %s is clean and matches VENDORS tree %s (%s, %s)\n' \
	"$path" "$tree" "$tag" "$commit"
