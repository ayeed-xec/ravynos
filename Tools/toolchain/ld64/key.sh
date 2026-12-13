#!/bin/bash
# SPDX-License-Identifier: BSD-2-Clause
# Copyright (c) 2026 The ravynOS Authors

# Print the ld64 cache key: a hash over every input that decides what gets
# built (the pin and prune list in VENDORS, this directory's scripts) and the
# host tools that do the building. A key that ignored the host compiler would
# hand back binaries built by a different one.
#
# usage: key.sh [<stage1-dir>]   (default: the directory above this script;
#                                 VENDORS is two directories above it)

set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
STAGE1_DIR=$(cd "${1:-$SCRIPT_DIR/..}" && pwd)

inputs=(stage1.sh fetch-pruned.sh host-tool.sh ld64/_PROVENANCE ld64/fetch.sh
    ld64/build.sh ld64/key.sh)
host_tools=(ninja clang clang++ ld.lld llvm-ar)

# shellcheck source=Tools/toolchain/host-tool.sh
. "$STAGE1_DIR/host-tool.sh"

# shellcheck source=Tools/ci/vendors.sh
. "$STAGE1_DIR/../ci/vendors.sh"
vendors_read "$STAGE1_DIR/../../VENDORS"
vendors_index_of cctools-port ||
    vendors_die "VENDORS has no cctools-port entry"

key=$(
    {
        (cd "$STAGE1_DIR" && sha256sum "${inputs[@]}")
        printf 'pin %s %s\n' "${vendor_tags[$vendors_i]}" \
            "${vendor_commits[$vendors_i]}"
        printf 'prune %s\n' "${vendor_prunes[$vendors_i]}"
        for tool in "${host_tools[@]}"; do
            host_tool "$tool"
        done
    } | sha256sum | cut -d' ' -f1
)
printf '%s\n' "$key"
