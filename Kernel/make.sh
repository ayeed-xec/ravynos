#!/usr/bin/env bash
# SPDX-License-Identifier: BSD-2-Clause
# Copyright (c) 2026 The ravynOS Authors

set -euo pipefail

if [ "$#" -lt 2 ]; then
    echo "usage: RV=<rv> $0 <x86_64|arm64> <run-dir> [make arguments...]" >&2
    exit 2
fi
arch=$1
shift
mkdir -p "$1"
run=$(cd "$1" && pwd -P)
shift
root=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd -P)
cd "$root"

case "$arch" in
    x86_64) configs=(ARCH_CONFIGS=X86_64) ;;
    arm64) configs=(ARCH_CONFIGS=ARM64 MACHINE_CONFIGS=VMAPPLE) ;;
    *)
        echo "error: arch must be x86_64 or arm64, not $arch" >&2
        exit 2
        ;;
esac
target=$arch-ravynos

bsdutils=$(dirname "$(command -v byacc)")/../libexec/bsdutils
PATH=$bsdutils:$PATH
for tool in config sed awk byacc unifdef mig csh; do
    command -v "$tool" >/dev/null || {
        echo "error: $tool is not on PATH" >&2
        exit 1
    }
done
for tool in sed awk; do
    [ "$(command -v "$tool")" = "$bsdutils/$tool" ] || {
        echo "error: $tool resolves to $(command -v "$tool"), not $bsdutils/$tool" >&2
        exit 1
    }
done

mkdir -p "$run/bin"
Tools/iig/build.sh --out "$run/bin/iig"
PATH=$run/bin:$PATH

RV_BUILD_DIR=$run "$RV" build xnu -t "$target" --ninja-only
"$RV" sdk -t "$target" >/dev/null

src=$run/$target/xnu/src
obj=$run/$target/xnu/obj
setup=$obj/SETUP
mkdir -p "$obj/hostcompat"
printf '#include <stdlib.h>\n#include <string.h>\n#include <unistd.h>\n#include <fcntl.h>\n' >"$obj/hostcompat/libc.h"
printf '#define _GNU_SOURCE 1\n#include <errno.h>\n#define getprogname() program_invocation_short_name\n' >"$obj/hostcompat/host.h"

stamp=$(($(date +%s) + 2))
seed() {
    local dir=$setup/$1 bin=$2
    shift 2
    mkdir -p "$dir"
    for f in "$@"; do
        touch -d "@$stamp" "$dir/$f"
    done
    cp "$bin" "$dir/$(basename "$dir")"
    touch -d "@$((stamp + 1))" "$dir/$(basename "$dir")"
}
seed config "$(command -v config)" parser.c parser.h lexer.yy.c lexer.yy.h \
    externs.o main.o mkheaders.o mkioconf.o mkmakefile.o openp.o searchp.o lexer.yy.o parser.o
for t in kextsymboltool setsegname installfile; do
    seed "$t" "$(type -P false)" "$t.o"
done

demoted=(missing-include-dirs poison-system-directories reserved-identifier pointer-to-int-cast
    void-pointer-to-int-cast void-pointer-to-enum-cast implicit-int-conversion unused-but-set-variable
    unsafe-buffer-usage)
extra=(-I"$root/Kernel/libcc_kext/include")
for w in "${demoted[@]}"; do
    extra+=("-Wno-error=$w")
done

code=0
(
    cd "$src"
    AVAILABILITY_PL=$root/Tools/toolchain/availability.pl RV_SDK_VERSION=26.0 make -k -j"${JOBS:-$(nproc)}" \
        SRCROOT="$src" OBJROOT="$obj" DSTROOT="$run/$target/xnu/dst" \
        "${configs[@]}" KERNEL_CONFIGS=RELEASE PLATFORM=MacOSX \
        RC_DARWIN_KERNEL_VERSION=12377.121.6 \
        MIGCC="$(type -P clang)" CC="clang --target=$target-macosx" CXX="clang++ --target=$target-macosx" \
        OTHER_IIG_FLAGS="--target=$target-macosx" \
        XCRUN="$RV sdk -t $target" HOST_SDKROOT_RESOLVED=/ HOST_OS_VERSION=26.0 \
        HOST_CC="clang -idirafter $obj/hostcompat -include $obj/hostcompat/host.h" HOST_CODESIGN=true \
        SYSCTL_HW_PHYSICALCPU=8 SYSCTL_HW_LOGICALCPU=8 MEMORY_SIZE=17179869184 \
        INSTALL=install INSTALL_FLAGS="-m 0444" DATA_INSTALL_FLAGS="-m 0644" \
        DATA_INSTALL_FLAGS_RO="-m 0444" EXEC_INSTALL_FLAGS="-m 0755" \
        CFLAGS_EXTRA="${extra[*]}" \
        "$@"
) >"$run/$target/make.log" 2>&1 || code=$?

units=$(find "$obj" -path "$setup" -prune -o \( -name '*.o' -o -name '*.cpo' \) -print | wc -l)
failed=$(grep -cE '^make\[[0-9]+\]: \*\*\* .*\.(o|cpo)\] Error' "$run/$target/make.log" || true)
for w in "${demoted[@]}"; do
    printf 'demoted -W%s raised %s times\n' "$w" "$(grep -c -- "\[-W$w\]" "$run/$target/make.log" || true)"
done
echo "xnu make $arch: $units units compiled, $failed failed, make exit $code, log $run/$target/make.log"
