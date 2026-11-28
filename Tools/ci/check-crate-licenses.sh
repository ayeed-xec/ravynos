#!/usr/bin/env bash
# SPDX-License-Identifier: BSD-2-Clause
# Copyright (c) 2026 The ravynOS Authors
#
# Every crate a Cargo.lock resolves must be under a licence ADR-24 accepts
# (GAP-09). `cargo tree --locked` is the resolution the build itself uses, so a
# lockfile that grew a copyleft dependency fails here before the image ships it.
#
# CRATE_LICENSES_FILE replays a saved `cargo tree --format '{p}|{l}'` listing;
# the planted test uses it to prove the check can fail on an offline runner.
set -uo pipefail

root=$(CDPATH="" cd -- "$(dirname -- "$0")/../.." && pwd)
cd "$root" || exit 1

# ADR-24, with the list SYSTEM-DESIGN.md 2.1 spells out: permissive licences
# plus the component ones (FreeType, libpng, bzip2, IJG, libtiff, zsh, curl,
# Less, SCOWL, OpenSSL) and APSL-1.x, which ADR-22 accepts for Apple's own
# releases alongside APSL-2.0. SPDX has no bare "BSD", so the clauses are named.
# Unlicense and LicenseRef-PublicDomain are how crates spell "public domain",
# which ADR-24 accepts.
allow='0BSD APSL-1.0 APSL-1.1 APSL-1.2 APSL-2.0 BSD-2-Clause BSD-3-Clause BSD-4-Clause MIT Apache-2.0 Zlib ISC CC0-1.0 Unlicense LicenseRef-PublicDomain BSL-1.0 FTL libpng-2.0 X11 bzip2-1.0.6 IJG libtiff ZSH curl Less SCOWL OpenSSL Unicode-3.0'

allowed() {
	case " $allow " in
	*" $1 "*) return 0 ;;
	esac
	return 1
}

# An SPDX expression and ADR-24: OR passes on any one branch, AND needs every
# branch, WITH is judged by its base licence, and parentheses bind. The tokens
# and the cursor are global because the three levels of the grammar call each
# other; `tval` carries the answer up.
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
	# `Apache-2.0 WITH LLVM-exception`: the exception adds permission, so the
	# base licence decides.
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

# verdict <package> <licence expression>
verdict() {
	local pkg=$1 expr=$2
	# Legacy `MIT/Apache-2.0` is an OR, and parentheses get their own tokens.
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
		echo "error: $pkg is licensed '$2'; '$bad' is not on the ADR-24 list" >&2
		return 1
	fi
	return 0
}

status=0
checked=0

if [ -n "${CRATE_LICENSES_FILE:-}" ]; then
	listing=$(cat -- "$CRATE_LICENSES_FILE") || {
		echo "error: cannot read CRATE_LICENSES_FILE $CRATE_LICENSES_FILE" >&2
		exit 1
	}
else
	# A literal pathspec matches only the repository root, so the lockfiles are
	# found with glob magic.
	locks=$(git ls-files -- ':(glob)**/Cargo.lock' ':!Kernel/xnu/**' ':!Tools/mig/upstream/**')
	if [ -z "$locks" ]; then
		echo "error: no Cargo.lock is tracked; the gate can see no licences" >&2
		exit 1
	fi
	listing=""
	errlog=$(mktemp) || exit 1
	trap 'rm -f "$errlog"' EXIT
	while IFS= read -r lock; do
		manifest=${lock%Cargo.lock}Cargo.toml
		# cargo prints its progress on stderr: keep it there instead of mixing
		# it into the listing, where a line without a `|` would read as a crate.
		if ! out=$(cargo tree --locked --prefix none --edges normal,build \
			--manifest-path "$manifest" --format '{p}|{l}' 2>"$errlog"); then
			cat -- "$errlog" >&2
			echo "error: cargo tree failed for $manifest; the gate cannot see licences" >&2
			status=1
			continue
		fi
		listing+="${out}"$'\n'
	done <<<"$locks"
fi

while IFS= read -r line; do
	case $line in
	*'|'*) ;;
	*) continue ;; # progress lines and blanks are not crates
	esac
	# cargo tree marks a crate it already listed with " (*)", which can land
	# before the `|` as well as at the end of the line.
	line=${line// (\*)/}
	pkg=${line%%|*}
	lic=${line##*|}
	if [ -z "$lic" ]; then
		# A path crate is the workspace's own code and claims no third-party
		# licence. A registry crate with no licence field is exactly what
		# ADR-24 must stop, so it fails here instead of being skipped.
		case "$pkg" in
		*' ('*/*) continue ;;
		esac
		echo "error: $pkg has no licence field; the gate cannot judge it" >&2
		status=1
		continue
	fi
	case "$pkg" in
	*'('*')') pkg=${pkg% (*} ;;
	esac
	checked=$((checked + 1))
	verdict "$pkg" "$lic" || status=1
done <<<"$listing"

if [ "$checked" -eq 0 ]; then
	echo "error: no third-party crate was seen; the gate checked nothing" >&2
	exit 1
fi
if [ "$status" -ne 0 ]; then
	echo "crate licence gate: FAILED" >&2
	exit 1
fi
echo "crate licence gate OK: $checked crates, all under an ADR-24 licence"
