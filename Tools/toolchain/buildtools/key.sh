#!/bin/bash
# SPDX-License-Identifier: BSD-2-Clause
# Copyright (c) 2026 The ravynOS Authors

# Print the cache key of the stage-1 build tools: a hash over every file that
# decides what build.sh produces, the byacc and unifdef pins, and the host
# compiler that builds them. The two keys share no repository input, so a
# change to these tools never moves the LLVM key and an LLVM change never
# rebuilds these. The key includes the content hash of the clang and ld.lld
# that build them (in CI the stage-1 ones): every stage-1 LLVM build reports
# the same "clang version 21.1.6", so a version line alone would hand back
# tools built by a different compiler.
#
# usage: key.sh

set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="$(cd "$SCRIPT_DIR/../../.." && pwd)"

cd "$ROOT"

first_line() {
    local line="" text
    while IFS= read -r text; do
        line=$text
        break
    done < <("$1" --version 2>/dev/null)
    printf '%s\n' "$line"
}

# content_hash <file>: the sha256 alone, since the path differs per checkout.
content_hash() {
    local hash
    read -r hash _ < <(sha256sum "$1")
    printf '%s\n' "$hash"
}

# Whole directories, so a new patch or header cannot slip past the key. The
# glob lists each directory's files in byte order, the order the key is taken
# in; symbolic links are left out, as they are not inputs.
inputs=()
export LC_ALL=C
shopt -s globstar nullglob dotglob
for path in Tools/toolchain/buildtools/** Tools/toolchain/buildtools.sh \
    Tools/mig/build.sh Tools/mig/_PROVENANCE Tools/mig/rvpatch.c \
    Tools/mig/patches/** Tools/mig/scanner/** Tools/mig/include/** Tools/mig/upstream/** \
    Tools/rv/deployment-version Boot/mkfat/mkfat.c Boot/elf2pe/elf2pe.c; do
    if [ -f "$path" ] && [ ! -L "$path" ]; then
        inputs+=("$path")
    fi
done

{
    sha256sum "${inputs[@]}"
    bash "$SCRIPT_DIR/vendor-pin.sh" byacc
    bash "$SCRIPT_DIR/vendor-pin.sh" unifdef
    # The first line of `clang --version` is the same on x86_64 and arm64
    # hosts; the target triple and machine tell the binaries apart.
    printf 'host %s %s\n' "$(uname -sm)" "$(clang -dumpmachine 2>/dev/null || echo none)"
    for tool in clang ld.lld; do
        if command -v "$tool" >/dev/null 2>&1; then
            printf '%s %s %s\n' "$tool" "$(first_line "$tool")" "$(content_hash "$(command -v "$tool")")"
        else
            printf '%s missing\n' "$tool"
        fi
    done
} | sha256sum | {
    read -r key _
    printf '%s\n' "$key"
}
