#!/bin/bash
# SPDX-License-Identifier: BSD-2-Clause
# Copyright (c) 2026 The ravynOS Authors
#
# Builds each probe, Tests/probes/<group>/<probe>/main.c, with the macOS SDK's
# clang, runs it, and writes its output and the facts of the machine into one
# results file to send back (SYSTEM-DESIGN.md 2.3, Tests/probes/REQUESTS.md).
# It runs on macOS on Apple hardware only, as an ordinary user, with the stock
# /bin/bash 3.2, so it avoids newer bash features.
#
# usage: run.sh [--out DIR] [--workdir DIR] [--arch ARCH]... [GROUP/PROBE]...
#   --out DIR      new directory for binaries and results
#                  (default .scratch/probes/<UTC time> in the checkout)
#   --workdir DIR  existing directory on the volume the probes should use, for
#                  example a mounted HFS+ image; a new subdirectory is made there
#   --arch ARCH    arm64 or x86_64, repeatable (default: the native one, plus
#                  x86_64 under Rosetta on Apple silicon when it is installed)
#   GROUP/PROBE    run only these probes, for example syscall/open-close
set -uo pipefail

ROOT=$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)

die() {
    echo "run.sh: $*" >&2
    exit 2
}

out=""
workdir=""
arches=()
probes=()
while [ "$#" -gt 0 ]; do
    case "$1" in
        --out) [ "$#" -ge 2 ] || die "--out needs a directory"; out=$2; shift 2 ;;
        --workdir) [ "$#" -ge 2 ] || die "--workdir needs a directory"; workdir=$2; shift 2 ;;
        --arch) [ "$#" -ge 2 ] || die "--arch needs arm64 or x86_64"; arches+=("$2"); shift 2 ;;
        -h | --help)
            echo "usage: $0 [--out DIR] [--workdir DIR] [--arch ARCH]... [GROUP/PROBE]..."
            exit 0
            ;;
        -*) die "unknown option $1" ;;
        *) probes+=("$1"); shift ;;
    esac
done

[ "$(uname -s)" = Darwin ] || die "probes observe macOS; run this on a Mac"
# The reboot probe asks for a halt and expects EPERM; as root the Mac would halt.
[ "$(id -u)" -ne 0 ] || die "run as an ordinary user, not root"
command -v xcrun >/dev/null 2>&1 ||
    die "xcrun not found; install the Command Line Tools: xcode-select --install"
xcrun --find clang >/dev/null 2>&1 ||
    die "xcrun finds no clang; install the Command Line Tools: xcode-select --install"

native=$(uname -m)
if [ "${#arches[@]}" -eq 0 ]; then
    arches=("$native")
    if [ "$native" = arm64 ] && arch -x86_64 /usr/bin/true 2>/dev/null; then
        arches+=(x86_64)
    fi
fi
for a in "${arches[@]}"; do
    case "$a" in
        arm64 | x86_64) ;;
        *) die "unsupported arch $a" ;;
    esac
done

if [ "${#probes[@]}" -eq 0 ]; then
    for src in "$ROOT"/Tests/probes/*/*/main.c; do
        [ -f "$src" ] || continue
        rel=${src#"$ROOT"/Tests/probes/}
        probes+=("${rel%/main.c}")
    done
fi
[ "${#probes[@]}" -gt 0 ] || die "no probes found under $ROOT/Tests/probes"
for p in "${probes[@]}"; do
    [ -f "$ROOT/Tests/probes/$p/main.c" ] || die "no probe $p (expected Tests/probes/$p/main.c)"
done

stamp=$(date -u +%Y%m%dT%H%M%SZ)
[ -n "$out" ] || out="$ROOT/.scratch/probes/$stamp"
[ ! -e "$out" ] || die "$out exists; every run writes a new directory"
mkdir -p "$out/bin" || die "cannot create $out"
if [ -n "$workdir" ]; then
    [ -d "$workdir" ] || die "--workdir $workdir is not a directory"
    work="$workdir/rvprobe-$stamp"
else
    work="$out/work"
fi
mkdir "$work" || die "cannot create $work"

# sysctl_or <name>: the value, or "unavailable" so a missing key is recorded too.
sysctl_or() {
    sysctl -n "$1" 2>/dev/null || echo unavailable
}

model=$(sysctl_or hw.model)
build=$(sw_vers -buildVersion)
results="$out/$(date -u +%Y-%m-%d)-$model-$build.txt"

commit=$(git -C "$ROOT" rev-parse HEAD 2>/dev/null) || commit=unknown
changed=$(git -C "$ROOT" status --porcelain -- Tests/probes 2>/dev/null) || changed=""
clang_version=$(xcrun clang --version 2>&1) || clang_version=unknown
read -r clang_first <<<"$clang_version"

# Record facts only, never the host name, user name or serial number: the file
# is committed to a public repository. uname -a would print the host name, so
# the fields are named one by one.
{
    echo "# SPDX-License-Identifier: BSD-2-Clause"
    echo "# Copyright (c) 2026 The ravynOS Authors"
    echo "format: ravynos-probe-results 1"
    echo "date: $(date -u +%Y-%m-%dT%H:%M:%SZ)"
    echo "commit: $commit"
    if [ -n "$changed" ]; then
        echo "probes-modified-locally: yes"
    fi
    echo "macos.product: $(sw_vers -productName)"
    echo "macos.version: $(sw_vers -productVersion)"
    echo "macos.build: $build"
    echo "uname: $(uname -s -r -v -m)"
    echo "hw.model: $model"
    echo "cpu: $(sysctl_or machdep.cpu.brand_string)"
    echo "hw.ncpu: $(sysctl_or hw.ncpu)"
    echo "hw.memsize: $(sysctl_or hw.memsize)"
    echo "hw.pagesize: $(sysctl_or hw.pagesize)"
    echo "sdk.version: $(xcrun --show-sdk-version 2>/dev/null || echo unknown)"
    echo "sdk.build: $(xcrun --show-sdk-build-version 2>/dev/null || echo unknown)"
    echo "clang: $clang_first"
    if [ -n "$workdir" ]; then
        echo "workdir: given with --workdir"
    fi
} >"$results"

failed=0
for a in "${arches[@]}"; do
    translated=0
    if [ "$a" != "$native" ]; then
        translated=1
    fi
    for p in "${probes[@]}"; do
        name="${p//\//-}-$a"
        bin="$out/bin/$name"
        echo "== probe $p arch=$a translated=$translated" >>"$results"
        if ! xcrun clang -arch "$a" -std=gnu11 -O1 -Wall -Wextra -Werror \
            -o "$bin" "$ROOT/Tests/probes/$p/main.c" >"$out/bin/$name.log" 2>&1; then
            echo "build-failed" >>"$results"
            cat "$out/bin/$name.log" >>"$results"
            echo "run.sh: $p ($a) did not build; see $results" >&2
            failed=$((failed + 1))
            continue
        fi
        mkdir "$work/$name" || die "cannot create $work/$name"
        status=0
        if [ "$translated" -eq 1 ]; then
            arch "-$a" "$bin" "$work/$name" </dev/null >>"$results" 2>&1 || status=$?
        else
            "$bin" "$work/$name" </dev/null >>"$results" 2>&1 || status=$?
        fi
        echo "== exit $status" >>"$results"
        if [ "$status" -ne 0 ]; then
            echo "run.sh: $p ($a) exited $status" >&2
            failed=$((failed + 1))
        fi
    done
done

echo "results: $results"
if [ "$failed" -ne 0 ]; then
    echo "run.sh: $failed probe run(s) failed; send the results file anyway" >&2
    exit 1
fi
