#!/bin/bash
# SPDX-License-Identifier: BSD-2-Clause
# Copyright (c) 2026 The ravynOS Authors

# Every CI gate of SYSTEM-DESIGN.md 5.6 except the boot smokes, in one place,
# meant to run inside the image built from Tools/ci/Containerfile. CI runs this
# script; so can anyone with the image:
#
#   docker run --rm -v "$PWD:/src" -w /src ravynos-gates Tools/ci/gates.sh <range>
#
# usage: gates.sh <commit-range>   (the commits whose subjects are checked)

set -euo pipefail

if [ "$#" -ne 1 ]; then
    echo "usage: $0 <commit-range>" >&2
    exit 2
fi
RANGE=$1
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
cd "$ROOT"

step() { printf '\n== %s\n' "$*"; }

step "Rust is the version rust-toolchain.toml names"
want=$(while IFS= read -r line; do
    case "$line" in
        'channel = "'*)
            line=${line#channel = \"}
            printf '%s\n' "${line%\"}"
            break
            ;;
    esac
done <rust-toolchain.toml)
have=$(rustc --version)
case "$have" in
    "rustc $want "*) echo "$have" ;;
    *)
        echo "error: image $have, rust-toolchain.toml $want" >&2
        exit 1
        ;;
esac

step "stage-1 build tools (byacc, unifdef, rvpatch, mkfat, elf2pe, mig)"
Tools/toolchain/buildtools.sh
bin=$(Tools/toolchain/buildtools.sh --print-bin)
PATH="$bin:$PATH"
for tool in byacc unifdef rvpatch mig; do
    [ "$(command -v "$tool")" = "$bin/$tool" ] || {
        echo "error: $tool resolves to $(command -v "$tool"), not stage 1" >&2
        exit 1
    }
done

step "lint the CI and boot scripts"
for f in Tools/ci/*.sh Tests/tools/run.sh Tests/rv/negative/run.sh Tests/boot/*.sh Tools/mig/tests/*.sh Boot/*.sh; do
    bash -n "$f"
done
shellcheck Tools/ci/*.sh Tests/tools/run.sh Tests/rv/negative/run.sh Tests/boot/*.sh Tools/mig/tests/*.sh Boot/*.sh

step "host-tool, SPDX, format and commit-subject gates"
Tools/ci/check-host-tools.sh
Tools/ci/check-spdx.sh
Tools/ci/check-format.sh
Tools/ci/check-crate-licenses.sh
Tools/ci/check-vendored-licenses.sh
Tools/ci/check-commit-subjects.sh "$RANGE"

step "host-tool tests"
Tests/tools/run.sh

step "boot loader: malformed Mach-O is refused"
Tests/boot/macho-parse.sh

step "rv: build, tests, lints"
cargo build --locked --manifest-path Tools/rv/Cargo.toml
cargo test --locked --manifest-path Tools/rv/Cargo.toml
cargo clippy --locked --manifest-path Tools/rv/Cargo.toml --all-targets -- -D warnings
RV="$ROOT/Tools/rv/target/debug/rv"
"$RV" test

step "commands whose tool is not built yet exit 3"
not_built() {
    local code=0
    "$RV" "$@" || code=$?
    [ "$code" -eq 3 ] || {
        echo "error: rv $* exited $code, expected 3 (E-NOT-BUILT)" >&2
        exit 1
    }
}
not_built kernelcache
not_built codesign
not_built symbolicate
not_built build -t riscv64-ravynos
not_built build sdk

step "vendored trees match their pins"
"$RV" vendors check

step "rv build of the whole tree, which runs the S02 Mach-O assertion after every link"
# hello and hello-cli are Mach-O files that make Linux system calls, not
# Darwin programs (GAP-07); the assertion checks their format only. xnu's
# hook plan links nothing yet, so the whole-tree build ends with exactly one
# error, E-NOT-BUILT S05 for xnu (exit 3). rv reports that only after ninja
# built everything else and each link output passed the assertion, which rv
# prints as a "mach-o ok" line. The outputs expected are the link edges rv
# wrote into build.ninja, so a new component needs no change here.
for arch in x86_64 arm64; do
    code=0
    out=$("$RV" build -t "$arch-ravynos" 2>&1) || code=$?
    printf '%s\n' "$out"
    errors=$(grep '^error' <<<"$out" || true)
    linked=$(while read -r word path rule _; do
        if [ "$word" = build ] && [[ $rule == link_* ]]; then
            printf '%s\n' "${path%:}"
        fi
    done <"build/$arch-ravynos/build.ninja" | sort)
    checked=$(grep '^mach-o ok: ' <<<"$out" | while read -r _ _ path _; do
        printf '%s\n' "$path"
    done | sort)
    problems=()
    [ "$code" -eq 3 ] || problems+=("exit status $code, expected 3")
    if [[ $errors != "error: E-NOT-BUILT S05: xnu is not built yet: "* ]] || [ "$(wc -l <<<"$errors")" -ne 1 ]; then
        problems+=("errors were: ${errors:-none}; expected only E-NOT-BUILT S05 for xnu")
    fi
    [ -n "$linked" ] || problems+=("build.ninja has no link edge")
    unchecked=$(comm -23 <(printf '%s\n' "$linked") <(printf '%s\n' "$checked"))
    [ -z "$unchecked" ] || problems+=("linked but not checked: ${unchecked//$'\n'/ }")
    unlinked=$(comm -13 <(printf '%s\n' "$linked") <(printf '%s\n' "$checked"))
    [ -z "$unlinked" ] || problems+=("checked but not a link edge: ${unlinked//$'\n'/ }")
    if [ "${#problems[@]}" -ne 0 ]; then
        for problem in "${problems[@]}"; do
            printf 'error: rv build -t %s-ravynos: %s\n' "$arch" "$problem" >&2
        done
        exit 1
    fi
done

step "rv build xnu runs the xnuhook plan, then stops at E-NOT-BUILT S05"
# The hook reads the pruned list from VENDORS through the xnu manifest, so
# build.ninja's generator edge must re-run it when either changes. ninja
# itself lists the edge's inputs, unescaped; rv names them from the tree's
# canonical path.
tree=$(pwd -P)
for arch in x86_64 arm64; do
    not_built build xnu -t "$arch-ravynos"
    for f in OSUnserialize.cpp OSUnserializeXMLSharedImplementation.h; do
        [ -s "build/$arch-ravynos/xnu/parsers/$f" ] || {
            echo "error: rv build xnu -t $arch-ravynos did not generate parsers/$f" >&2
            exit 1
        }
    done
    regen=$(ninja -C "build/$arch-ravynos" -t query build.ninja)
    for input in VENDORS Kernel/manifest.toml; do
        grep -Fx "    $tree/$input" <<<"$regen" >/dev/null || {
            printf 'error: rv build xnu -t %s-ravynos: %s is not an input of the generator edge:\n%s\n' \
                "$arch" "$input" "$regen" >&2
            exit 1
        }
    done
    # Then an edit to VENDORS must make ninja plan that edge. Only the
    # file's time changes, and it is put back.
    stamp=$(mktemp)
    touch -r VENDORS "$stamp"
    touch VENDORS
    explain=$(ninja -C "build/$arch-ravynos" -n -d explain build.ninja 2>&1) || true
    touch -r "$stamp" VENDORS
    rm -f "$stamp"
    grep -F "older than most recent input $tree/VENDORS " <<<"$explain" >/dev/null || {
        printf 'error: rv build xnu -t %s-ravynos: a newer VENDORS does not re-run the hook:\n%s\n' \
            "$arch" "$explain" >&2
        exit 1
    }
done

step "the read-only S01 commands answer for the built tree"
# grep reads to the end (no -q), so rv never writes into a closed pipe.
"$RV" graph libhello | grep -x 'libhello (foundation)' >/dev/null
read -r deployment <Tools/rv/deployment-version
"$RV" shell -t arm64-ravynos --print libhello | grep -- "--target=arm64-apple-macosx$deployment " >/dev/null
"$RV" sdk -t x86_64-ravynos
[ -f build/x86_64-ravynos/sysroot/usr/lib/libhello.dylib ]
"$RV" audit size -t x86_64-ravynos | grep 'total (x86_64-ravynos)' >/dev/null

step "license audit and negative fixtures"
"$RV" audit license
RV="$RV" bash Tests/rv/negative/run.sh

step "mig from the pinned tree plus its patches"
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
Tools/mig/build.sh --out "$out" --smoke
Tools/mig/tests/arch.sh "$out/bin/mig"
Tools/mig/tests/depfile.sh "$out/bin/mig"
Tools/mig/tests/golden.sh "$out/bin/mig"

step "xnuhook plans the byacc parsers (S05)"
cargo test --locked --manifest-path Tools/xnuhook/Cargo.toml
cargo clippy --locked --manifest-path Tools/xnuhook/Cargo.toml --all-targets -- -D warnings

printf '\nall gates passed\n'
