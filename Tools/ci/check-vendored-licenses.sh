#!/usr/bin/env bash
# SPDX-License-Identifier: BSD-2-Clause
# Copyright (c) 2026 The ravynOS Authors
#
# Fingerprint the licence-bearing files of every vendored tree pinned by
# VENDORS (GAP-65). The audit walks the code we own; before this gate nothing
# looked inside Kernel/xnu or Tools/mig/upstream for copyleft material, so a
# GPL/LGPL/AGPL file could arrive there and no gate would say so.
#
# The fingerprint covers the licence texts at the tree root and one level below
# (LICENCE/LICENSE*/COPYING* under any case) and every file in the tree that
# carries an SPDX-License-Identifier header. Tools/ci/vendored-licenses.txt is
# the committed expectation: one tab-separated line per file and licence, in
# the order kind, tree, licence id, sha256, repository path. The gate fails on
# a new licence file or header, a changed sha256, a vanished licence, a path or
# id that escapes the tree, and any id ADR-22/ADR-24 does not accept.
#
# The `fetch = true` trees are not in the repository, so they cannot be
# fingerprinted without the network; `rv vendors check` pins their commits.
# `--write` regenerates the expectation from the working tree and refuses to
# record an id outside the list, so a planted GPL header cannot be blessed.
#
# usage: check-vendored-licenses.sh [--write]
set -uo pipefail

root=$(CDPATH="" cd -- "$(dirname -- "$0")/../.." && pwd)
root_real=$(CDPATH="" cd -- "$root" && pwd -P)
cd "$root" || exit 1

expect=Tools/ci/vendored-licenses.txt
mode=check
if [ "$#" -gt 0 ]; then
	if [ "$#" -ne 1 ] || [ "$1" != --write ]; then
		echo "usage: $0 [--write]" >&2
		exit 2
	fi
	mode='write'
fi

if ! command -v sha256sum >/dev/null 2>&1; then
	echo "error: sha256sum is required for the vendored licence gate." >&2
	exit 1
fi

status=0
notice() { echo "notice: $*"; }
die() {
	echo "error: $*" >&2
	exit 1
}

# ADR-24 with the list SYSTEM-DESIGN.md 2.1 spells out, plus APSL-1.x, which
# ADR-22 accepts alongside APSL-2.0 for Apple's own releases. This is the same
# set check-crate-licenses.sh applies; a vendored tree is held to it too.
allow='0BSD APSL-1.0 APSL-1.1 APSL-1.2 APSL-2.0 BSD-2-Clause BSD-3-Clause BSD-4-Clause MIT Apache-2.0 Zlib ISC CC0-1.0 Unlicense LicenseRef-PublicDomain BSL-1.0 FTL libpng-2.0 X11 bzip2-1.0.6 IJG libtiff ZSH curl Less SCOWL OpenSSL Unicode-3.0'

allowed() {
	case " $allow " in
	*" $1 "*) return 0 ;;
	esac
	return 1
}

# SPDX expression evaluation, as in check-crate-licenses.sh: OR passes on any
# branch, AND needs every branch, WITH is judged by its base licence, and
# parentheses bind. The cursor and tokens are global because the grammar levels
# recurse; `tval` carries the answer and `bad` names the first rejected token.
toks=()
ti=0
tval=0
bad=''

eval_atom() {
	local tok=${toks[ti]:-}
	if [ "$tok" = '(' ]; then
		ti=$((ti + 1))
		eval_or
		[ "${toks[ti]:-}" = ')' ] && ti=$((ti + 1))
		return 0
	fi
	ti=$((ti + 1))
	[ "${toks[ti]:-}" = WITH ] && ti=$((ti + 2))
	if allowed "$tok"; then
		tval=1
	else
		tval=0
		[ -n "$bad" ] || bad=$tok
	fi
}

eval_and() {
	local all=1
	eval_atom
	[ "$tval" -eq 1 ] || all=0
	while [ "$ti" -lt "${#toks[@]}" ] && [ "${toks[ti]}" = AND ]; do
		ti=$((ti + 1))
		eval_atom
		[ "$tval" -eq 1 ] || all=0
	done
	tval=$all
}

eval_or() {
	local any=0
	eval_and
	[ "$tval" -eq 0 ] || any=1
	while [ "$ti" -lt "${#toks[@]}" ] && [ "${toks[ti]}" = OR ]; do
		ti=$((ti + 1))
		eval_and
		[ "$tval" -eq 0 ] || any=1
	done
	tval=$any
}

# verdict <context> <licence expression>
verdict() {
	local ctx=$1 expr=$2
	expr=${expr//\// OR }
	expr=${expr//\(/ ( }
	expr=${expr//\)/ ) }
	builtin read -r -a toks <<<"$expr"
	[ "${#toks[@]}" -gt 0 ] || return 0
	ti=0
	tval=0
	bad=''
	eval_or
	if [ "$tval" -eq 0 ]; then
		echo "error: $ctx: licence '$2'; '$bad' is not on the ADR-24 list" >&2
		return 1
	fi
	return 0
}

declare -A reported_lic
check_licence() {
	local ctx=$1 expr=$2 key=$1$'\t'$2
	[ -n "${reported_lic[$key]:-}" ] && return 0
	reported_lic[$key]=1
	verdict "$ctx" "$expr" || status=1
}

# A VENDORS path is untrusted input: it must stay inside the repository, name
# no dot or empty component, and fit the bounds a path needs to be usable.
validate_rel() {
	local p=$1 what=$2
	[ -n "$p" ] || die "$what is empty"
	[ "${#p}" -le 4096 ] || die "$what is longer than 4096 bytes"
	case $p in
	/*) die "$what '$p' is absolute" ;;
	*/) die "$what '$p' ends with a slash" ;;
	esac
	[[ $p == *[[:cntrl:]]* ]] && die "$what contains a control character"
	case "/$p/" in
	*//* | */./* | */../*) die "$what '$p' has an empty or dot component" ;;
	esac
	return 0
}

# Relative paths from VENDORS, checked and resolved to a canonical directory
# under the repository root. A symlink that leaves the tree fails here.
canon_dir() {
	local p=$1 what=$2 dir
	validate_rel "$p" "$what"
	dir=$(CDPATH="" cd -- "$p" 2>/dev/null && pwd -P) ||
		die "$what '$p' is not a directory"
	case $dir in
	"$root_real"/*) ;;
	*) die "$what '$p' resolves outside the repository" ;;
	esac
	printf '%s\n' "$dir"
}

# --- VENDORS -------------------------------------------------------------

tree_names=()
tree_paths=()
tree_lics=()
tree_fetches=()
tree_prunes=()
declare -A tree_path_of name_seen

cur_name="" cur_path="" cur_lic="" cur_fetch="" cur_prunes=""
in_entry=0
seen=""
lineno=0

finish_entry() {
	[ "$in_entry" -eq 1 ] || return 0
	[ -n "$cur_name" ] || die "VENDORS:$lineno: a vendor entry has no name"
	[ -n "$cur_path" ] || die "VENDORS:$lineno: vendor $cur_name has no path"
	[ -n "$cur_lic" ] || die "VENDORS:$lineno: vendor $cur_name has no license"
	[[ $cur_name =~ ^[A-Za-z0-9._-]+$ ]] ||
		die "VENDORS:$lineno: vendor name '$cur_name' is not a plain name"
	[ -z "${name_seen[$cur_name]:-}" ] ||
		die "VENDORS:$lineno: two entries are named $cur_name"
	name_seen[$cur_name]=1
	validate_rel "$cur_path" "VENDORS:$lineno: path"
	tree_names+=("$cur_name")
	tree_paths+=("$cur_path")
	tree_lics+=("$cur_lic")
	tree_fetches+=("$cur_fetch")
	tree_prunes+=("$cur_prunes")
	tree_path_of[$cur_name]=$cur_path
}

pair_re='^([a-z_]+)[[:space:]]*=[[:space:]]*("([^"]*)"|true|false|\[[^]]*\])[[:space:]]*$'
in_entry=0
while IFS= read -r line || [ -n "$line" ]; do
	lineno=$((lineno + 1))
	case "$line" in
	"" | "#"*) continue ;;
	"[[vendor]]")
		finish_entry
		cur_name="" cur_path="" cur_lic="" cur_fetch="" cur_prunes=""
		seen=""
		in_entry=1
		continue
		;;
	esac
	[ "$in_entry" -eq 1 ] ||
		die "VENDORS:$lineno: unexpected line before the first [[vendor]]: $line"
	[[ $line =~ $pair_re ]] || die "VENDORS:$lineno: cannot read: $line"
	key=${BASH_REMATCH[1]}
	value=${BASH_REMATCH[3]:-${BASH_REMATCH[2]}}
	case " $seen " in
	*" $key "*) die "VENDORS:$lineno: $key is set twice in one entry" ;;
	esac
	seen="$seen $key"
	case $key in
	name) cur_name=$value ;;
	path) cur_path=$value ;;
	license) cur_lic=$value ;;
	fetch) cur_fetch=$value ;;
	prune)
		list=${value#[}
		list=${list%]}
		IFS=',' read -r -a items <<<"$list"
		for item in "${items[@]}"; do
			item=${item#"${item%%[![:space:]]*}"}
			item=${item%"${item##*[![:space:]]}"}
			case $item in
			\"*\") item=${item#\"} item=${item%\"} ;;
			esac
			[ -n "$item" ] || die "VENDORS:$lineno: empty prune path"
			validate_rel "$item" "VENDORS:$lineno: prune path"
			cur_prunes+="$item"$'\n'
		done
		;;
	upstream | tag | commit | tree | patches | subdirs) ;;
	*) die "VENDORS:$lineno: unknown key $key" ;;
	esac
done <VENDORS
lineno=$((lineno + 1))
finish_entry

[ "${#tree_names[@]}" -gt 0 ] || die "VENDORS names no vendored tree"

# `VENDORS.prune`, when the repository has one, names whole trees to leave
# alone. The per-entry `prune` lists above remove single generated files.
declare -A skip_tree
if [ -f VENDORS.prune ]; then
	while IFS= read -r line || [ -n "$line" ]; do
		case "$line" in
		"" | "#"*) continue ;;
		esac
		skip_tree[$line]=1
	done <VENDORS.prune
fi

# --- fingerprint every committed tree ------------------------------------

declare -A seen_cand seen_path disc_path disc_id
disc_lines=()
trees_seen=0
files_seen=0

add_cand() {
	local f=$1 parent
	[ -f "$f" ] || return 0
	[ -L "$f" ] && die "$name: licence file is a symlink: $f"
	[[ $f == *[[:cntrl:]]* ]] && die "$name: licence path has a control character"
	parent=${f%/*}
	parent=$(CDPATH="" cd -- "$parent" 2>/dev/null && pwd -P) ||
		die "$name: cannot resolve $f"
	case $parent in
	"$root_real"/*) ;;
	*) die "$name: $f resolves outside the repository" ;;
	esac
	[ -n "${seen_cand[$f]:-}" ] && return 0
	seen_cand[$f]=1
	cands+=("$f")
}

# add_line <kind> <path> <sha> <id>
add_line() {
	local kind=$1 path=$2 sha=$3 id=$4 repo_rel
	repo_rel=$path
	check_licence "$name: $repo_rel" "$id"
	disc_lines+=("$kind"$'\t'"$name"$'\t'"$id"$'\t'"$sha"$'\t'"$repo_rel")
	seen_path["$name"$'\t'"$repo_rel"]=1
	disc_path["$name"$'\t'"$repo_rel"]=1
	disc_id["$name"$'\t'"$repo_rel"$'\t'"$id"]=1
}

shopt -s nullglob nocaseglob dotglob

declare -A pruned

for i in "${!tree_names[@]}"; do
	name=${tree_names[i]}
	path=${tree_paths[i]}
	lic=${tree_lics[i]}
	fetch=${tree_fetches[i]}
	prunes=${tree_prunes[i]}

	if [ -n "${skip_tree[$name]:-}${skip_tree[$path]:-}" ]; then
		notice "skipping $name: named by VENDORS.prune"
		continue
	fi
	if [ "$fetch" = true ]; then
		notice "skipping $name: fetch tree, not in this checkout"
		continue
	fi
	[ -d "$path" ] || die "vendored tree $name is missing: $path"
	canon_dir "$path" "vendored tree $name" >/dev/null

	trees_seen=$((trees_seen + 1))

	pruned=()
	if [ -n "$prunes" ]; then
		list=${prunes#[}
		list=${list%]}
		while IFS= read -r item; do
			item=${item#"${item%%[![:space:]]*}"}
			item=${item%"${item##*[![:space:]]}"}
			item=${item#\"}
			item=${item%\"}
			[ -n "$item" ] || continue
			validate_rel "$item" "$name: prune entry"
			pruned["$item"]=1
		done < <(printf '%s\n' "$list" | tr ',' '\n')
	fi
	cands=()
	for f in "$path"/*licen[cs]e* "$path"/*copying* \
		"$path"/*/*licen[cs]e* "$path"/*/*copying*; do
		add_cand "$f"
	done

	files=()
	[ "${#cands[@]}" -eq 0 ] ||
		mapfile -t files < <(printf '%s\n' "${cands[@]}" | LC_ALL=C sort)
	for f in "${files[@]}"; do
		rel=${f#"$path"/}
		[ -z "${pruned[$rel]:-}" ] || continue
		sha=$(sha256sum -- "$f") || die "$name: cannot hash $f"
		sha=${sha%% *}
		sha=${sha#\\}
		add_line licence-file "$f" "$sha" "$lic"
	done

	hdr_list=$(grep -rIl --exclude-dir=.git -- 'SPDX-License-Identifier:' "$path")
	grep_status=$?
	[ "$grep_status" -le 1 ] || die "$name: cannot scan $path for SPDX headers"
	hdrs=()
	if [ -n "$hdr_list" ]; then
		mapfile -t hdrs < <(printf '%s\n' "$hdr_list" | LC_ALL=C sort)
	fi
	for f in "${hdrs[@]}"; do
		rel=${f#"$path"/}
		if [ -n "${pruned[$rel]:-}" ]; then continue; fi
		[[ $f == *[[:cntrl:]]* ]] && die "$name: header path has a control character"
		parent=${f%/*}
		parent=$(CDPATH="" cd -- "$parent" 2>/dev/null && pwd -P) ||
			die "$name: cannot resolve $f"
		case $parent in
		"$root_real"/*) ;;
		*) die "$name: $f resolves outside the repository" ;;
		esac
		hits=$(grep -o -- 'SPDX-License-Identifier:[[:space:]]*[A-Za-z0-9.+:_() -]*' "$f") ||
			die "$name: cannot read an SPDX header from $f"
		[ -n "$hits" ] || die "$name: no readable SPDX id in $f"
		declare -A got=()
		while IFS= read -r hit; do
			id=${hit#*SPDX-License-Identifier:}
			id=${id#"${id%%[![:space:]]*}"}
			id=${id%"${id##*[![:space:]]}"}
			[ -n "$id" ] || die "$name: empty SPDX id in $f"
			got[$id]=1
		done <<<"$hits"
		sha=$(sha256sum -- "$f") || die "$name: cannot hash $f"
		sha=${sha%% *}
		sha=${sha#\\}
		ids=()
		mapfile -t ids < <(printf '%s\n' "${!got[@]}" | LC_ALL=C sort)
		for id in "${ids[@]}"; do
			add_line header "$f" "$sha" "$id"
		done
		unset got
	done
done

shopt -u nullglob nocaseglob dotglob

[ "$trees_seen" -gt 0 ] || die "no committed vendored tree was found to fingerprint"
[ "${#disc_lines[@]}" -gt 0 ] || die "no licence-bearing file was found in any vendored tree"
files_seen=${#seen_path[@]}

# --- write or compare the expectation ------------------------------------

if [ "$mode" = write ]; then
	[ "$status" -eq 0 ] || die "refusing to write $expect: a licence id is not accepted"
	tmp=$(mktemp) || die "cannot create a temporary file"
	trap 'rm -f "$tmp"' EXIT
	{
		printf '%s\n' '# SPDX-License-Identifier: BSD-2-Clause'
		printf '%s\n' '# Copyright (c) 2026 The ravynOS Authors'
		printf '%s\n' '#'
		printf '%s\n' '# Licence fingerprints of the vendored trees pinned by VENDORS (GAP-65).'
		printf '%s\n' '# One tab-separated line per file and licence: kind, tree, licence id,'
		printf '%s\n' '# sha256, path. Regenerate with: Tools/ci/check-vendored-licenses.sh --write'
		printf '%s\n' "${disc_lines[@]}" | LC_ALL=C sort
	} >"$tmp" || die "cannot write $tmp"
	mv -- "$tmp" "$expect" || die "cannot replace $expect"
	trap - EXIT
	echo "vendored licence gate: wrote $expect: $trees_seen trees, $files_seen files"
	exit 0
fi

[ -f "$expect" ] || die "$expect is missing; run $0 --write"

declare -A exp_key exp_by_path disc_key
exp_lines=()
exp_line=0
exp_entries=0
while IFS=$'\t' read -r kind name id sha path rest; do
	exp_line=$((exp_line + 1))
	case "$kind" in
	"" | "#"*) continue ;;
	esac
	exp_entries=$((exp_entries + 1))
	[ -z "${rest:-}" ] ||
		die "$expect:$exp_line: more than five fields"
	case $kind in
	licence-file | header) ;;
	*) die "$expect:$exp_line: unknown kind '$kind'" ;;
	esac
	[ -n "${tree_path_of[$name]:-}" ] ||
		die "$expect:$exp_line: unknown tree '$name'"
	[ -n "$id" ] || die "$expect:$exp_line: empty licence id"
	[[ $id == *[[:cntrl:]]* ]] && die "$expect:$exp_line: control character in id"
	[[ $sha =~ ^[0-9a-f]{64}$ ]] ||
		die "$expect:$exp_line: '$sha' is not a sha256"
	validate_rel "$path" "$expect:$exp_line: path"
	case $path in
	"${tree_path_of[$name]}"/*) ;;
	*) die "$expect:$exp_line: '$path' is not inside ${tree_path_of[$name]}" ;;
	esac
	key=$kind$'\t'$name$'\t'$id$'\t'$sha$'\t'$path
	exp_key[$key]=1
	exp_lines+=("$key")
	exp_by_path["$name"$'\t'"$path"]+="$id"$'\t'"$sha"$'\n'
	check_licence "$name: $path" "$id"
done <"$expect"

[ "$exp_entries" -gt 0 ] || die "$expect has no entries"

for line in "${disc_lines[@]}"; do
	disc_key[$line]=1
done

report_changed() {
	local kind=$1 name=$2 path=$3 id=$4 sha=$5 old=$6
	local old_id old_sha
	old_id=${old%%$'\t'*}
	old=${old#*$'\t'}
	old_sha=${old%%$'\n'*}
	if [ "$old_id" = "$id" ]; then
		echo "error: $name: $path: sha256 changed from $old_sha to $sha" >&2
	elif [ "$kind" = licence-file ]; then
		echo "error: $name: $path: licence id changed from '$old_id' to '$id'" >&2
	else
		echo "error: $name: $path: licence header id changed from '$old_id' to '$id'" >&2
	fi
	status=1
}

for line in "${disc_lines[@]}"; do
	[ -n "${exp_key[$line]:-}" ] && continue
	IFS=$'\t' read -r kind name id sha path <<<"$line"
	old=${exp_by_path["$name"$'\t'"$path"]:-}
	if [ -n "$old" ]; then
		report_changed "$kind" "$name" "$path" "$id" "$sha" "$old"
	elif [ "$kind" = licence-file ]; then
		echo "error: $name: $path: new licence file has no expectation entry" >&2
		status=1
	else
		echo "error: $name: $path: new SPDX licence header has no expectation entry" >&2
		status=1
	fi
done

for line in "${exp_lines[@]}"; do
	[ -n "${disc_key[$line]:-}" ] && continue
	IFS=$'\t' read -r kind name id sha path <<<"$line"
	# A file still present with the same id but another hash is a change, and
	# the loop above already names the discovered side; only a file that is
	# gone, or an id that has vanished from it, is reported here.
	if [ -n "${disc_path["$name"$'\t'"$path"]:-}" ]; then
		[ -n "${disc_id["$name"$'\t'"$path"$'\t'"$id"]:-}" ] && continue
		echo "error: $name: $path: expected licence id '$id' is no longer present" >&2
		status=1
		continue
	fi
	if [ "$kind" = licence-file ]; then
		echo "error: $name: $path: expected licence file is missing" >&2
	else
		echo "error: $name: $path: expected SPDX licence header is gone" >&2
	fi
	status=1
done

if [ "$status" -ne 0 ]; then
	echo "vendored licence gate: FAILED" >&2
	exit 1
fi
echo "vendored licence gate OK: $trees_seen trees, $files_seen files, all under an ADR-24 licence"
