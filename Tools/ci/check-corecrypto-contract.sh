#!/usr/bin/env bash
# SPDX-License-Identifier: BSD-2-Clause
# Copyright (c) 2026 The ravynOS Authors
#
# libcc_kext implements the interface that `Kernel/xnu/EXTERNAL_HEADERS/
# corecrypto/` declares (ADR-12). A unit that only compiles against
# `Kernel/libcc_kext/include` may still declare a different `struct`
# `ccdigest_ctx`, a different `ccdrbg_generate` arity, or a different
# `ccdigest_info`: the kernel compiles against the contract and links this
# library, so the two shapes must be the same shape.
#
# This gate compiles every libcc_kext unit with the contract first on the
# include path -- the order a kernel translation unit gets from
# Tools/xnuhook/src/compile.rs -- and reports the units whose definitions
# disagree with it. It is a ratchet: Tools/ci/corecrypto-contract.txt lists
# the units that are still written against libcc_kext's own headers, and the
# gate fails when a unit outside that list disagrees, or when a listed unit
# now compiles (the entry is then stale and must go). Paying the list down is
# the port to the contract; it may only shrink.
#
# usage: check-corecrypto-contract.sh [--write]
#        --write regenerates the list from the tree
set -uo pipefail

root=$(CDPATH="" cd -- "$(dirname -- "$0")/../.." && pwd)
cd "$root" || exit 1

list=Tools/ci/corecrypto-contract.txt
cc=${CC:-clang}
contract=Kernel/xnu/EXTERNAL_HEADERS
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
for dir in "$contract" "$own"; do
	if [ ! -d "$dir" ]; then
		echo "error: $dir is missing; the gate cannot judge the contract." >&2
		exit 1
	fi
done

mapfile -t units < <(find Kernel/libcc_kext/src -name '*.c' | LC_ALL=C sort)

declare -A listed
order=()
if [ -f "$list" ]; then
	while IFS= read -r line || [ -n "$line" ]; do
		case $line in '' | '#'*) continue ;; esac
		case $line in
		*' '*) echo "error: $list: '$line' is not a path." >&2; exit 1 ;;
		esac
		listed[$line]=1
		order+=("$line")
	done <"$list"
fi

diverge=()
for unit in "${units[@]}"; do
	if ! out=$("$cc" -std=gnu11 -ffreestanding -fsyntax-only -I "$contract" -I "$own" "$unit" 2>&1); then
		diverge+=("$unit")
		if [ -n "${VERBOSE:-}" ]; then
			printf '%s\n' "$out" | sed -n '1,3p' | sed "s|^|  $unit: |" >&2
		fi
	fi
done

if [ "$write" -eq 1 ]; then
	{
		printf '# SPDX-License-Identifier: BSD-2-Clause\n'
		printf '# Copyright (c) 2026 The ravynOS Authors\n'
		printf '#\n'
		printf '# libcc_kext units still written against libcc_kext'"'"'s own headers\n'
		printf '# instead of the contract in %s.\n' "$contract/corecrypto"
		printf '# Regenerate with: Tools/ci/check-corecrypto-contract.sh --write\n'
		printf '# The list may only shrink: a unit that compiles against the\n'
		printf '# contract must be removed from it.\n'
		printf '%s\n' "${diverge[@]}"
	} >"$list"
	printf 'wrote %s: %d of %d units diverge\n' "$list" "${#diverge[@]}" "${#units[@]}"
	exit 0
fi

declare -A seen
for unit in "${diverge[@]}"; do
	seen[$unit]=1
	[ -n "${listed[$unit]:-}" ] || printf 'diverges: %s\n' "$unit"
done

new=0
for unit in "${diverge[@]}"; do
	[ -n "${listed[$unit]:-}" ] || new=$((new + 1))
done
stale=0
for unit in "${order[@]}"; do
	if [ -z "${seen[$unit]:-}" ]; then
		printf 'fixed, remove from %s: %s\n' "$list" "$unit"
		stale=$((stale + 1))
	fi
done

printf 'corecrypto contract: %d of %d units diverge, %d listed, %d new, %d fixed\n' \
	"${#diverge[@]}" "${#units[@]}" "${#order[@]}" "$new" "$stale"
[ "$new" -eq 0 ] && [ "$stale" -eq 0 ]
