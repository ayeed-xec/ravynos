#!/bin/bash
# SPDX-License-Identifier: BSD-2-Clause
# Copyright (c) 2026 The ravynOS Authors

# Print the stage-1 cache key: a hash over every input that decides what gets
# built, the llvm-project prune list in VENDORS, and the host tools that do the
# building (build.sh compiles with the host clang, links with its lld and
# archives with its llvm-ar). A key that ignored the host compiler would hand
# back binaries built by a different one.
#
# usage: key.sh [<stage1-dir>]   (default: the directory above this script;
#                                 VENDORS is two directories above it)

set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
STAGE1_DIR=$(cd "${1:-$SCRIPT_DIR/..}" && pwd)

# Relative to the stage-1 directory. key.sh is listed because a change to how
# the key is computed changes what the key means.
inputs=(stage1.sh llvm/_PROVENANCE llvm/fetch.sh llvm/build.sh llvm/host-triple.cmake
    llvm/hash-tools.sh llvm/key.sh)
host_tools=(cmake ninja clang clang++ ld.lld llvm-ar llvm-ranlib)

# host_tool <name>: the first line of the tool's --version, the content hash of
# the file it runs and the content hash of every shared object the dynamic
# loader maps for it. The version line alone is not enough: every build of a
# release prints the same one. Nor is the file alone: the stage-0 clang is a
# small driver, and the compiler is in libclang-cpp and libLLVM. Paths are left
# out, since they differ between hosts while the bytes do not.
host_tool() {
    local path out line lib so hash
    if ! path=$(command -v "$1"); then
        printf '%s missing\n' "$1"
        return
    fi
    # Capture the whole output: a consumer that stops after the first line
    # (head) gives the producer SIGPIPE, and pipefail would turn that into a
    # failed key computation.
    out=$("$path" --version 2>/dev/null) || out=""
    read -r hash _ < <(sha256sum "$path")
    printf '%s %s %s\n' "$1" "${out%%$'\n'*}" "$hash"
    # With LD_TRACE_LOADED_OBJECTS set, the glibc loader lists the objects a
    # dynamic executable would map, one "\t[soname => ]path (0x...)" line each,
    # and exits without running it. A static tool just prints its version, and
    # nothing of that starts with a tab.
    while IFS= read -r line; do
        [[ $line == $'\t'* ]] || continue
        read -r -a lib <<<"$line"
        if [[ ${lib[0]} == /* ]]; then
            so=${lib[0]}
        elif [ "${lib[1]:-}" = "=>" ] && [[ ${lib[2]:-} == /* ]]; then
            so=${lib[2]}
        else
            continue
        fi
        read -r hash _ < <(sha256sum "$so")
        printf '  %s %s\n' "${so##*/}" "$hash"
    done < <(LD_TRACE_LOADED_OBJECTS=1 "$path" --version 2>/dev/null || true)
}

# shellcheck source=Tools/ci/vendors.sh
. "$STAGE1_DIR/../ci/vendors.sh"
vendors_read "$STAGE1_DIR/../../VENDORS"

key=$(
    {
        (cd "$STAGE1_DIR" && sha256sum "${inputs[@]}")
        printf 'prune %s\n' "${vendor_prunes[${vendor_index[llvm-project]}]}"
        for tool in "${host_tools[@]}"; do
            host_tool "$tool"
        done
    } | sha256sum
)
printf '%s\n' "${key%% *}"
