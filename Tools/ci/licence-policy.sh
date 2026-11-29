#!/bin/bash
# SPDX-License-Identifier: BSD-2-Clause
# Copyright (c) 2026 The ravynOS Authors
#
# The licence rule of the tree, for the shell gates. It is sourced, never run:
#
#   root=$(CDPATH="" cd -- "$(dirname -- "$0")/../.." && pwd)
#   . "$root/Tools/ci/licence-policy.sh"
#
# The lists live in Tools/ci/licence-policy.txt, which `rv audit license` reads
# too, and no id is spelled here, so a gate and the audit cannot disagree about
# what is acceptable (GAP-56). The caller sets `root` before sourcing this file.
# shellcheck disable=SC2154 # `root` comes from the gate that sources this file.

licence_policy_txt="$root/Tools/ci/licence-policy.txt"
licence_policy_allow=''
licence_policy_prohibit=''
if [ ! -r "$licence_policy_txt" ]; then
	echo "error: cannot read $licence_policy_txt; the gate cannot judge a licence" >&2
	exit 1
fi
while read -r kind id _; do
	case $kind in
	allow) licence_policy_allow+=" $id" ;;
	prohibit) licence_policy_prohibit+=" $id" ;;
	esac
done <"$licence_policy_txt"
if [ -z "$licence_policy_allow" ] || [ -z "$licence_policy_prohibit" ]; then
	echo "error: $licence_policy_txt lists no allow or no prohibit id" >&2
	exit 1
fi

# allowed <id>: an exact SPDX id from the allow list, either case. An empty id
# grants nothing: the pattern below would otherwise match the two spaces around
# the list and accept a dangling operator such as `MIT AND`.
allowed() {
	local id=${1,,}
	[ -n "$id" ] || return 1
	case " ${licence_policy_allow,,} " in
	*" $id "*) return 0 ;;
	esac
	return 1
}

# copyleft <id>: a prohibited family id, whatever case, version suffix or `+`
# it carries. The family must end at the id or at a `-`, so an id that only
# starts with the letters of a family (GPLish) is judged as the id it is.
copyleft() {
	local id=${1%%+*}
	local family
	for family in $licence_policy_prohibit; do
		case ${id,,} in
		"${family,,}" | "${family,,}"-*) return 0 ;;
		esac
	done
	return 1
}

# SPDX expression evaluation. OR passes on one branch, AND needs all of them,
# WITH is judged by its base licence and parentheses bind. The tokens and the
# cursor are global because the three levels of the grammar call each other;
# `licence_val` carries the answer up and `licence_bad` names the first
# rejected token. An expression that does not parse to its last token is
# refused whole (`licence_malformed`): a reader that stopped early would judge
# `MIT SSPL-1.0` or `MIT or SSPL-1.0` by its first id alone.
licence_toks=()
licence_pos=0
licence_val=0
licence_bad=''
licence_malformed=0

# licence_id <token>: whether the token can stand where a licence id goes.
licence_id() {
	case $1 in
	'' | AND | OR | WITH | '(' | ')') return 1 ;;
	esac
	return 0
}

licence_atom() {
	local tok=${licence_toks[licence_pos]:-}
	if [ "$tok" = '(' ]; then
		licence_pos=$((licence_pos + 1))
		licence_or
		if [ "${licence_toks[licence_pos]:-}" = ')' ]; then
			licence_pos=$((licence_pos + 1))
		else
			licence_malformed=1
		fi
	elif licence_id "$tok"; then
		licence_pos=$((licence_pos + 1))
		if allowed "$tok"; then
			licence_val=1
		else
			licence_val=0
			[ -n "$licence_bad" ] || licence_bad=$tok
		fi
	else
		licence_malformed=1
		licence_val=0
		return 0
	fi
	# `Apache-2.0 WITH LLVM-exception`: the exception adds permission, so the
	# base licence decides. It must still name an exception.
	if [ "${licence_toks[licence_pos]:-}" = WITH ]; then
		licence_id "${licence_toks[licence_pos + 1]:-}" || licence_malformed=1
		licence_pos=$((licence_pos + 2))
	fi
}

licence_and() {
	local all=1
	licence_atom
	[ "$licence_val" -eq 1 ] || all=0
	while [ "$licence_pos" -lt "${#licence_toks[@]}" ] && [ "${licence_toks[licence_pos]}" = AND ]; do
		licence_pos=$((licence_pos + 1))
		licence_atom
		[ "$licence_val" -eq 1 ] || all=0
	done
	licence_val=$all
}

licence_or() {
	local any=0
	licence_and
	[ "$licence_val" -eq 0 ] || any=1
	while [ "$licence_pos" -lt "${#licence_toks[@]}" ] && [ "${licence_toks[licence_pos]}" = OR ]; do
		licence_pos=$((licence_pos + 1))
		licence_and
		[ "$licence_val" -eq 0 ] || any=1
	done
	licence_val=$any
}

# licence_verdict <who> <expression>: judge an SPDX expression and report on
# stderr. <who> is the subject of the sentence, e.g. "serde v1.0.229 is
# licensed" or "Kernel/xnu: licence". A prohibited id refuses the expression
# before the operators are considered, so `MIT OR GPL-2.0` fails like `GPL-2.0`.
licence_verdict() {
	local who=$1 expr=$2 tok
	# Legacy `MIT/Apache-2.0` is an OR, and parentheses get their own tokens.
	expr=${expr//\// OR }
	expr=${expr//\(/ ( }
	expr=${expr//\)/ ) }
	licence_toks=()
	builtin read -r -a licence_toks <<<"$expr"
	if [ "${#licence_toks[@]}" -eq 0 ]; then
		echo "error: $who '$2'; the expression names no licence" >&2
		return 1
	fi
	for tok in "${licence_toks[@]}"; do
		if copyleft "$tok"; then
			echo "error: $who '$2'; '$tok' is prohibited (SYSTEM-DESIGN.md 2.1)" >&2
			return 1
		fi
	done
	licence_pos=0
	licence_val=0
	licence_bad=''
	licence_malformed=0
	licence_or
	if [ "$licence_malformed" -eq 1 ] || [ "$licence_pos" -lt "${#licence_toks[@]}" ]; then
		echo "error: $who '$2'; not a well-formed SPDX expression" >&2
		return 1
	fi
	if [ "$licence_val" -eq 0 ]; then
		echo "error: $who '$2'; '$licence_bad' is not on the ADR-24 list" >&2
		return 1
	fi
	return 0
}
