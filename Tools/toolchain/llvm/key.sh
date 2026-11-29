#!/bin/bash
# SPDX-License-Identifier: BSD-2-Clause
# Copyright (c) 2026 The ravynOS Authors

# Print the stage-1 cache key: a hash over every input that decides what gets
# built, plus the versions of the host tools that do the building (build.sh
# links with the host lld and archives with its llvm-ar). A key that ignored the
# host compiler would hand back binaries built by a different one.
#
# usage: key.sh [<stage1-dir>]   (default: the directory above this script)

set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
STAGE1_DIR=${1:-$(cd "$SCRIPT_DIR/.." && pwd)}

# Relative to the stage-1 directory. key.sh is listed because a change to how
# the key is computed changes what the key means.
inputs=(stage1.sh llvm/_PROVENANCE llvm/fetch.sh llvm/build.sh llvm/hash-tools.sh llvm/key.sh)
host_tools=(cmake ninja clang clang++ ld.lld llvm-ar llvm-ranlib)

host_version() {
    local out
    if command -v "$1" >/dev/null 2>&1; then
        # Capture the whole output: a consumer that stops after the first line
        # (head) gives the producer SIGPIPE, and pipefail would turn that into a
        # failed key computation.
        out=$("$1" --version 2>/dev/null) || out=""
        if [ -n "$out" ]; then
            printf '%s\n' "${out%%$'\n'*}"
        fi
    else
        printf 'missing\n'
    fi
}

key=$(
    {
        (cd "$STAGE1_DIR" && sha256sum "${inputs[@]}")
        for tool in "${host_tools[@]}"; do
            printf '%s %s\n' "$tool" "$(host_version "$tool")"
        done
    } | sha256sum
)
printf '%s\n' "${key%% *}"
