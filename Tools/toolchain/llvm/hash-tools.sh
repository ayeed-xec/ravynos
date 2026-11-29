#!/bin/bash
# SPDX-License-Identifier: BSD-2-Clause
# Copyright (c) 2026 The ravynOS Authors

# Print the content hash of every stage-1 tool and library in an install
# directory, as "sha256  bin/name" lines in the fixed order of the list. Both
# sides of `stage1.sh --verify` call this — the build that records tools.sha256
# and the rebuild that is compared against it — so the two lists always cover
# the same files in the same form.
#
# usage: hash-tools.sh <install-dir>   hashes the files below <install-dir>
#        hash-tools.sh --list          prints their paths, one per line

set -euo pipefail

# The stage-1 tool set: what stage 2 and the rv build need, and nothing else
# (SYSTEM-DESIGN.md S02 stage-1/D8). A glob over bin/ would also hash clang-21,
# clang-cl, clang-cpp and llvm-objcopy and would print "./clang" where the
# recorded list says "bin/clang", so a rebuild could never match.
# lib/libclang.so is a symlink; sha256sum hashes the library it names, whatever
# its version.
TOOLS=(bin/clang bin/clang++ bin/lld bin/ld.lld bin/ld64.lld bin/lld-link bin/wasm-ld bin/llvm-ar
    bin/llvm-nm bin/llvm-symbolizer bin/llvm-strip bin/llvm-objdump bin/llvm-lipo bin/llvm-readtapi
    bin/dsymutil lib/libclang.so)

if [ "$#" -ne 1 ]; then
    echo "usage: $0 <install-dir>|--list" >&2
    exit 2
fi

if [ "$1" = "--list" ]; then
    printf '%s\n' "${TOOLS[@]}"
    exit 0
fi

DIR=$1
if [ ! -d "$DIR" ]; then
    echo "error: $DIR is not a directory" >&2
    exit 1
fi

for tool in "${TOOLS[@]}"; do
    if [ ! -f "$DIR/$tool" ]; then
        echo "error: $DIR/$tool is missing" >&2
        exit 1
    fi
done

cd "$DIR"
sha256sum "${TOOLS[@]}"
