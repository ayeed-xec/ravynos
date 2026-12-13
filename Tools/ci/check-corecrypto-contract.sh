#!/usr/bin/env bash
# SPDX-License-Identifier: BSD-2-Clause
# Copyright (c) 2026 The ravynOS Authors
#
# `Kernel/libcc_kext/include/corecrypto/` is the corecrypto interface the kernel
# compiles against (ADR-12): Apple's corecrypto sources and headers are pruned
# from the vendored tree (`VENDORS`), so nothing else in the tree declares
# `ccdigest_ctx`, `ccdrbg_generate`, or `ccdigest_info` for it.
#
# This gate compiles every libcc_kext unit against that one header root in
# freestanding mode, with no other include path: a unit that quietly relied on a
# private relative header, or that declares a struct, macro, or function shape
# the shipped headers do not, fails here rather than in a kernel build that has
# to be read to find out.
#
# It is a ratchet: Tools/ci/corecrypto-contract.txt lists the units still
# written against something other than the shipped headers, and the gate fails
# when a unit outside that list disagrees, or when a listed unit now compiles
# (the entry is then stale and must go). It may only shrink; today it is empty.
#
# The header set's own adequacy is proved elsewhere: every `<corecrypto/...>`
# name the kernel includes must resolve in this root
# (`Tools/xnuhook/src/compile.rs`, `the_kernel_corecrypto_header_names_all_resolve`).
#
# usage: check-corecrypto-contract.sh [--write]
#        --write regenerates the list from the tree
set -uo pipefail

root=$(CDPATH="" cd -- "$(dirname -- "$0")/../.." && pwd)
cd "$root" || exit 1

list=Tools/ci/corecrypto-contract.txt
cc=${CC:-clang}
own=Kernel/libcc_kext/include
write=0

[ "${1:-}" = "--write" ] || [ -z "${1:-}" ] || {
	echo "usage: $0 [--write]" >&2
	exit 2
}
[ "${1:-}" = "--write" ] && write=1

if ! command -v "$cc" >/dev/null 2>&1; then
	echo "error: $cc is required for the corecrypto contract gate." >&2
	exit 1
fi
if [ ! -d "$own/corecrypto" ]; then
	echo "error: $own/corecrypto is missing; the gate cannot judge the contract." >&2
	exit 1
fi

# bash 3.2 (macOS /bin/bash) has no mapfile and no associative arrays, and the
# gate has to run on both, so membership is a newline-delimited string.
units=()
while IFS= read -r unit; do
	[ -n "$unit" ] && units+=("$unit")
done < <(find Kernel/libcc_kext/src -name '*.c' | LC_ALL=C sort)

listed=""
order=()
if [ -f "$list" ]; then
	while IFS= read -r line || [ -n "$line" ]; do
		case $line in '' | '#'*) continue ;; esac
		case $line in
		*' '*) echo "error: $list: '$line' is not a path." >&2; exit 1 ;;
		esac
		listed="$listed$line"$'\n'
		order+=("$line")
	done <"$list"
fi

has() {
	case $'\n'"$1" in *$'\n'"$2"$'\n'*) return 0 ;; esac
	return 1
}

diverge=()
for unit in "${units[@]}"; do
	if ! out=$("$cc" -std=gnu11 -ffreestanding -fsyntax-only -I "$own" "$unit" 2>&1); then
		diverge+=("$unit")
		if [ -n "${VERBOSE:-}" ]; then
			shown=0
			while IFS= read -r line && [ "$shown" -lt 3 ]; do
				printf '  %s: %s\n' "$unit" "$line" >&2
				shown=$((shown + 1))
			done <<<"$out"
		fi
	fi
done

if [ "$write" -eq 1 ]; then
	{
		printf '# SPDX-License-Identifier: BSD-2-Clause\n'
		printf '# Copyright (c) 2026 The ravynOS Authors\n'
		printf '#\n'
		printf '# libcc_kext units that do not compile against the shipped\n'
		printf '# corecrypto headers in %s alone.\n' "$own/corecrypto"
		printf '# Regenerate with: Tools/ci/check-corecrypto-contract.sh --write\n'
		printf '# The list may only shrink: a unit that compiles must be removed\n'
		printf '# from it, and the gate fails on an entry that is stale.\n'
		if [ "${#diverge[@]:-0}" -gt 0 ]; then
			printf '%s\n' "${diverge[@]}"
		fi
	} >"$list"
	printf 'wrote %s: %d of %d units diverge\n' "$list" "${#diverge[@]:-0}" "${#units[@]}"
	exit 0
fi

seen=""
new=0
stale=0
if [ "${#diverge[@]:-0}" -gt 0 ]; then
	for unit in "${diverge[@]}"; do
		seen="$seen$unit"$'\n'
		has "$listed" "$unit" || printf 'diverges: %s\n' "$unit"
	done
	for unit in "${diverge[@]}"; do
		has "$listed" "$unit" || new=$((new + 1))
	done
fi
if [ "${#order[@]:-0}" -gt 0 ]; then
	for unit in "${order[@]}"; do
		if ! has "$seen" "$unit"; then
			printf 'fixed, remove from %s: %s\n' "$list" "$unit"
			stale=$((stale + 1))
		fi
	done
fi

printf 'corecrypto contract: %d of %d units diverge, %d listed, %d new, %d fixed\n' \
	"${#diverge[@]:-0}" "${#units[@]}" "${#order[@]:-0}" "$new" "$stale"
[ "$new" -eq 0 ] && [ "$stale" -eq 0 ]
