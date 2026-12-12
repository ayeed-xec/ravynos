#!/usr/bin/env bash
# SPDX-License-Identifier: BSD-2-Clause
# Copyright (c) 2026 The ravynOS Authors
#
# The tree holds only the layout of SYSTEM-DESIGN.md 3.2 (ADR-30): a directory
# exists because a component, a tool or a test in it is built or run, never
# because someone may want it later. Tools/ci/layout.txt is that layout in the
# form this gate reads, and the two are checked against each other, so a
# directory can be added in one place and not the other.
#
# The gate refuses, each with the offending path named:
#   - a top-level or declared-child directory that layout.txt does not declare;
#   - a comp without manifest.toml, and a manifest.toml in a dir;
#   - a new directory that already exists;
#   - a Legacy path anywhere in the tree, which is never how the old tree is
#     named: it is read from history as old:<path> at commit 5112c72bc;
#   - a declared directory the prose of section 3.2 never names.
#
# Tests/gates/planted.sh plants each of those defects in a throwaway tree and
# requires this gate to fail on it.
set -uo pipefail

root=$(CDPATH="" cd -- "$(dirname -- "$0")/../.." && pwd)
cd "$root" || exit 1

if ! command -v git >/dev/null 2>&1; then
	echo "error: git is required for the layout gate but was not found." >&2
	exit 1
fi

table=Tools/ci/layout.txt
doc=Docs/design/SYSTEM-DESIGN.md
status=0

err() {
	echo "error: $*" >&2
	status=1
}

if [ ! -f "$table" ]; then
	echo "error: $table is missing; the layout gate has nothing to check against." >&2
	echo "layout gate: FAILED"
	exit 1
fi

# Read the declaration. A malformed line is an error rather than a skip: a
# typo in the kind would otherwise silently stop a directory being checked.
# Paths and kinds are parallel arrays searched by scan, so bash 3.2 can run the
# gate; the table holds a few hundred lines.
declared=()
declared_kind=()
n=0

# declared_find <path>: its number in declared, or failure.
declared_find() {
	local d=0
	while [ "$d" -lt "${#declared[@]}" ]; do
		if [ "${declared[$d]}" = "$1" ]; then
			printf '%s' "$d"
			return 0
		fi
		d=$((d + 1))
	done
	return 1
}

while IFS= read -r line || [ -n "$line" ]; do
	n=$((n + 1))
	case $line in
	'' | '#'*) continue ;;
	esac
	kind='' path='' extra=''
	read -r kind path extra <<<"$line"
	if [ -z "$path" ] || [ -n "$extra" ]; then
		err "$table:$n: expected '<kind> <path>' and nothing else: $line"
		continue
	fi
	case $kind in
	dir | group | comp | part | new) ;;
	*)
		err "$table:$n: unknown kind '$kind' (dir, group, comp, part or new)"
		continue
		;;
	esac
	case $path in
	/* | */ | *//* | *..* | *[[:space:]]*)
		err "$table:$n: not a clean tree-relative path: $path"
		continue
		;;
	esac
	if declared_find "$path" >/dev/null; then
		err "$table:$n: $path is declared twice"
		continue
	fi
	declared+=("$path")
	declared_kind+=("$kind")
done <"$table"

# Every directory that holds at least one tracked file, plus a Legacy check
# over the tracked paths themselves. Tracked files, not the working tree: a
# half-written directory the author has not added yet is not the tree.
have_dirs=()
parents=()
while IFS= read -r -d '' f; do
	case "/$f/" in
	*/Legacy/*)
		err "$f: a Legacy path; the old tree lives only in history at 5112c72bc, named old:<path>"
		;;
	esac
	p=$f
	while [[ $p == */* ]]; do
		p=${p%/*}
		parents+=("$p")
	done
done < <(git ls-files -z)
while IFS= read -r d; do
	have_dirs+=("$d")
done < <(printf '%s\n' "${parents[@]}" | LC_ALL=C sort -u)

# have_has <dir>: whether a tracked file lives under it.
have_has() {
	local h=0
	while [ "$h" -lt "${#have_dirs[@]}" ]; do
		if [ "${have_dirs[$h]}" = "$1" ]; then
			return 0
		fi
		h=$((h + 1))
	done
	return 1
}

# A top-level directory the layout does not declare. Dot directories and the
# generated build tree are repository infrastructure, not product layout.
for d in "${have_dirs[@]}"; do
	[[ $d == */* ]] && continue
	[[ $d == .* ]] && continue
	[[ $d == build ]] && continue
	if ! declared_find "$d" >/dev/null; then
		err "$d/ is a top-level directory $table does not declare; add it there and in SYSTEM-DESIGN 3.2, or put the work in a directory that exists"
	fi
done

for d in "${!declared[@]}"; do
	kind=${declared_kind[$d]}
	d=${declared[$d]}

	# Existence, and the manifest each kind requires or forbids.
		case $kind in
		new)
			if have_has "$d"; then
				err "$d/ is declared new but exists; declare it comp or dir now that it holds code"
			fi
			;;
	comp)
		if [ ! -f "$d/manifest.toml" ]; then
			err "$d/ is declared a component but has no manifest.toml"
		fi
		;;
	group)
		if [ ! -d "$d" ]; then
			err "$d/ is declared but absent; declare it new if no component has needed it yet"
		fi
		;;
	dir)
		if [ ! -d "$d" ]; then
			err "$d/ is declared but absent; declare it new if no component has needed it yet"
		elif [ -f "$d/manifest.toml" ]; then
			err "$d/ holds manifest.toml, so rv builds it: declare it comp, not dir"
		fi
		;;
	part)
		if [ -f "$d/manifest.toml" ]; then
			err "$d/ is declared a non-component subtree but holds manifest.toml: declare it comp"
		fi
		;;
	esac

	# Every direct child present in the tree is declared. A component holds the
	# free-form contents the contract allows (src/, include/, tests/, upstream/,
	# patches/), and a part subtree holds tests and build steps, named by the
	# globs of gates.sh rather than one line each here.
		case $kind in part | comp) continue ;; esac
		for c in "${have_dirs[@]}"; do
			[[ $c == "$d"/* ]] || continue
			rest=${c#"$d"/}
			[[ $rest == */* ]] && continue
			declared_find "$c" >/dev/null && continue
			err "$c/ is a directory $table does not declare (under $d/); declare it there and in SYSTEM-DESIGN 3.2"
		done
done

# The prose and the table are two copies of one layout, so check them against
# each other: a directory renamed in one place only is caught here.
section=''
in_section=0
while IFS= read -r line || [ -n "$line" ]; do
	case $line in
	'### 3.2 '*) in_section=1; continue ;;
	'### '*) in_section=0 ;;
	esac
	[ "$in_section" -eq 1 ] && section+="$line"$'\n'
done <"$doc"
if [ -z "$section" ]; then
	err "$doc: section 3.2 is missing, so the layout has no prose to agree with"
else
	for d in "${declared[@]}"; do
		name=${d##*/}
		case $section in
		*"$name"*) ;;
		*) err "$doc 3.2 never names '$name' ($d); the prose and $table disagree" ;;
		esac
	done
fi

if [ "$status" -ne 0 ]; then
	echo "layout gate: FAILED"
	exit 1
fi
echo "layout gate: OK"
