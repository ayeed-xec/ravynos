#!/bin/bash
# SPDX-License-Identifier: BSD-2-Clause
# Copyright (c) 2026 The ravynOS Authors
#
# The one shell reader of VENDORS. It is sourced, never run:
#
#   . "$root/Tools/ci/vendors.sh"
#   vendors_read "$root/VENDORS"
#
# VENDORS is TOML, and rv parses it as such. This reader accepts only the
# subset the file uses: comments, blank lines, [[vendor]] headers and one-line
# `key = value` pairs with a known key. Anything else, a key set twice and an
# entry without a name, path or licence are errors that exit 1, so a line rv
# reads one way cannot be skipped here.
#
# After vendors_read, entry i is vendor_names[i], vendor_paths[i],
# vendor_upstreams[i], vendor_tags[i], vendor_commits[i], vendor_trees[i],
# vendor_lics[i], vendor_fetches[i] (true or empty) and vendor_prunes[i] (one
# path per line); vendor_index_of <name> prints its i. vendor_index is the same
# map as an associative array where bash has one, for the toolchain scripts that
# index it directly.

vendors_die() {
	echo "error: $*" >&2
	exit 1
}

# validate_rel <path> <what>: a VENDORS path is untrusted input. It must stay
# inside the repository, name no dot or empty component, and fit the bounds a
# path needs to be usable.
validate_rel() {
	local p=$1 what=$2
	[ -n "$p" ] || vendors_die "$what is empty"
	[ "${#p}" -le 4096 ] || vendors_die "$what is longer than 4096 bytes"
	case $p in
	/*) vendors_die "$what '$p' is absolute" ;;
	*/) vendors_die "$what '$p' ends with a slash" ;;
	esac
	[[ $p == *[[:cntrl:]]* ]] && vendors_die "$what contains a control character"
	case "/$p/" in
	*//* | */./* | */../*) vendors_die "$what '$p' has an empty or dot component" ;;
	esac
	return 0
}

vendor_names=()
vendor_paths=()
vendor_upstreams=()
vendor_tags=()
vendor_commits=()
vendor_trees=()
vendor_lics=()
vendor_fetches=()
vendor_prunes=()
vendor_index_ready=0
if [ "${BASH_VERSINFO[0]:-0}" -ge 4 ]; then
	declare -A vendor_index
	vendor_index_ready=1
fi

# vendor_index_of <name>: the entry's number, or failure when VENDORS names no
# such entry. A scan, because bash 3.2 has no associative arrays and this file
# is read by every gate.
vendor_index_of() {
	local v=0
	while [ "$v" -lt "${#vendor_names[@]}" ]; do
		if [ "${vendor_names[$v]}" = "$1" ]; then
			printf '%s' "$v"
			return 0
		fi
		v=$((v + 1))
	done
	return 1
}

# vendors_finish: record the entry vendors_read has just read; it sees
# vendors_read's locals.
vendors_finish() {
	[ "$in_entry" -eq 1 ] || return 0
	[ -n "$name" ] || vendors_die "$file:$lineno: a vendor entry has no name"
	[ -n "$path" ] || vendors_die "$file:$lineno: vendor $name has no path"
	[ -n "$lic" ] || vendors_die "$file:$lineno: vendor $name has no license"
	[[ $name =~ ^[A-Za-z0-9._-]+$ ]] ||
		vendors_die "$file:$lineno: vendor name '$name' is not a plain name"
	if vendor_index_of "$name" >/dev/null 2>&1; then
		vendors_die "$file:$lineno: two entries are named $name"
	fi
	validate_rel "$path" "$file:$lineno: path"
	if [ "$vendor_index_ready" -eq 1 ]; then
		vendor_index[$name]=${#vendor_names[@]}
	fi
	vendor_names+=("$name")
	vendor_paths+=("$path")
	vendor_upstreams+=("$upstream")
	vendor_tags+=("$tag")
	vendor_commits+=("$commit")
	vendor_trees+=("$tree")
	vendor_lics+=("$lic")
	vendor_fetches+=("$fetch")
	vendor_prunes+=("$prunes")
}

vendors_read() {
	local file=$1 line key raw value list item in_entry=0 lineno=0 seen=''
	local name='' path='' upstream='' tag='' commit='' tree='' lic='' fetch='' prunes=''
	local pair_re='^([a-z_]+)[[:space:]]*=[[:space:]]*("([^"]*)"|true|false|\[[^]]*\])[[:space:]]*$'
	[ -r "$file" ] || vendors_die "cannot read $file"
	while IFS= read -r line || [ -n "$line" ]; do
		lineno=$((lineno + 1))
		case "$line" in
		"" | "#"*) continue ;;
		"[[vendor]]")
			vendors_finish
			name='' path='' upstream='' tag='' commit='' tree='' lic='' fetch='' prunes='' seen=''
			in_entry=1
			continue
			;;
		esac
		[ "$in_entry" -eq 1 ] ||
			vendors_die "$file:$lineno: unexpected line before the first [[vendor]]: $line"
		[[ $line =~ $pair_re ]] || vendors_die "$file:$lineno: cannot read: $line"
		key=${BASH_REMATCH[1]}
		raw=${BASH_REMATCH[2]}
		value=${BASH_REMATCH[3]}
		case " $seen " in
		*" $key "*) vendors_die "$file:$lineno: $key is set twice in one entry" ;;
		esac
		seen="$seen $key"
		# Each key has the TOML type rv's parser expects: a string, the bare
		# boolean `fetch`, or an array of strings. A backslash would be a TOML
		# escape this reader does not decode, so it is refused.
		[[ $raw != *\\* ]] || vendors_die "$file:$lineno: an escape this reader cannot decode: $line"
		case $key in
		name | path | upstream | tag | commit | tree | license | patches | provenance | fetch | prune | subdirs) ;;
		*) vendors_die "$file:$lineno: unknown key $key" ;;
		esac
		case $key in
		fetch)
			case $raw in
			true) fetch=true ;;
			false) ;;
			*) vendors_die "$file:$lineno: fetch is true or false, not $raw" ;;
			esac
			continue
			;;
		prune | subdirs)
			[[ $raw == \[* ]] || vendors_die "$file:$lineno: $key is an array of strings"
			[ "$key" = prune ] || continue
			list=${raw:1:${#raw}-2}
			while [[ $list =~ ^[[:space:]]*\"([^\"]*)\"[[:space:]]*(,|$)(.*)$ ]]; do
				item=${BASH_REMATCH[1]}
				list=${BASH_REMATCH[3]}
				[ -n "$item" ] || vendors_die "$file:$lineno: empty prune path"
				validate_rel "$item" "$file:$lineno: prune path"
				prunes+="$item"$'\n'
			done
			[[ $list =~ ^[[:space:]]*$ ]] || vendors_die "$file:$lineno: cannot read the prune list: $raw"
			continue
			;;
		esac
		[[ $raw == \"* ]] || vendors_die "$file:$lineno: $key is a string"
		case $key in
		name) name=$value ;;
		path) path=$value ;;
		upstream) upstream=$value ;;
		tag) tag=$value ;;
		commit) commit=$value ;;
		tree) tree=$value ;;
		license) lic=$value ;;
		esac
	done <"$file"
	lineno=$((lineno + 1))
	vendors_finish
	[ "${#vendor_names[@]}" -gt 0 ] || vendors_die "$file names no vendored tree"
}
