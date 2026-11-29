#!/usr/bin/env bash
# SPDX-License-Identifier: BSD-2-Clause
# Copyright (c) 2026 The ravynOS Authors
#
# Check a restored stage-1 LLVM cache entry and print its bin directory, for
# the gates and the boot smokes to put first on PATH (WP0.4: CI builds with
# the cached stage 1). The gate image has no compiler or linker of its own, so
# an entry that is missing, half-restored or tampered with must stop the run
# here rather than surface later as a confusing build error.
#
# usage: stage1-llvm-bin.sh <build/toolchain/<key>>

set -euo pipefail

if [ "$#" -ne 1 ]; then
    echo "usage: $0 <stage-1 LLVM directory>" >&2
    exit 2
fi
if [ ! -d "$1" ]; then
    echo "error: $1 does not exist; restore the stage-1 LLVM cache entry (stage1-llvm.yml builds it)" >&2
    exit 1
fi
dir=$(cd "$1" && pwd)
key=${dir##*/}

stamp=""
if [ -f "$dir/.stage1-ok" ]; then
    IFS= read -r stamp <"$dir/.stage1-ok" || true
fi
if [ "$stamp" != "stage1 $key" ]; then
    echo "error: $dir is not a finished stage-1 build of key $key (.stage1-ok says '${stamp}')" >&2
    exit 1
fi
# The recorded list must name exactly the files hash-tools.sh lists: a
# truncated tools.sha256 would otherwise pass the check below on what is left.
want=$(bash "$(dirname "${BASH_SOURCE[0]}")/../toolchain/llvm/hash-tools.sh" --list)
have=$(while read -r _ name; do printf '%s\n' "$name"; done <"$dir/tools.sha256")
if [ "$have" != "$want" ]; then
    echo "error: $dir/tools.sha256 does not list the stage-1 files hash-tools.sh names" >&2
    exit 1
fi
(cd "$dir" && sha256sum --quiet -c tools.sha256) >&2 || {
    echo "error: the files in $dir do not match its tools.sha256" >&2
    exit 1
}
while IFS= read -r name; do
    case "$name" in
        bin/*)
            [ -x "$dir/$name" ] || {
                echo "error: $dir/$name is not executable" >&2
                exit 1
            }
            ;;
    esac
done <<<"$want"
echo "$dir/bin"
