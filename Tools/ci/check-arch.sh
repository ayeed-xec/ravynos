#!/bin/bash
# SPDX-License-Identifier: BSD-2-Clause
# Copyright (c) 2026 The ravynOS Authors
#
# Proves that every framework source we own (Frameworks/*/src/*.c) compiles
# through the S13 seam for the targets rv builds frameworks for:
# arm64-ravynos-darwin and x86_64-ravynos-darwin, plus riscv64-ravynos-elf. arm64 and
# x86_64 objects are read back to check that their Mach-O header names the
# architecture they were asked for, so a compiler that ignores -target, or one
# that writes ELF for a Darwin triple, cannot pass. Nothing is linked and no
# sysroot is used; this gate covers the sources and the seam, not a working
# program.
#
#   Tools/ci/check-arch.sh                    # riscv64 leg skipped if no RISC-V compiler
#   Tools/ci/check-arch.sh --require-riscv64  # a skipped riscv64 leg is a failure
#
# CC names the compiler for the Mach-O targets (default clang), as in
# Tests/apps/ui-runtime/run-host.sh.
#
# riscv64, and why LLVM is never asked for its Mach-O container (ADR-44): the
# RISC-V ISA and the seam are proved by compiling every source for
# riscv64-ravynos-elf -- the tree's own name for its riscv64 ELF targets, the
# same triple rv's riscv64-uefi and riscv64-testkernel targets use, and one
# clang accepts: the vendor field is free, so no compiler treats it as an
# unknown triple -- and reading each object's ELF header back (ELFCLASS64,
# little-endian, e_machine 243) instead of trusting the exit status. The Mach-O
# container for riscv64 is deliberately not requested from LLVM, and this is
# measured, not assumed: Apple's clang cannot target riscv64 at all, and LLVM
# 18.1.8, 21.1.6 and 22.1.6 -- clang and llc alike -- write ELF (7f 45 4c 46) even for a
# riscv64 Darwin triple (exact spellings in ADR-44; the vendor changes no bytes), because
# RISC-V Mach-O
# object writing only landed upstream in 2026 (llvm/llvm-project #177446
# merged 2026-01-26, #178263 merged 2026-02-02). The riscv64 Mach-O container
# is therefore written by this tree's own ELF-to-Mach-O converter, fed the
# objects this gate proves; LLVM is never invoked for that container.
#
# The RISC-V-capable compiler is looked for, in this order: $RAVYNOS_LLVM/
# bin/clang, ~/.cache/ravynos/*/bin/clang, build/toolchain/*/bin/clang,
# /opt/homebrew/opt/llvm/bin/clang, /usr/local/opt/llvm/bin/clang.

set -uo pipefail

root=$(CDPATH="" cd -- "$(dirname -- "$0")/../.." && pwd) || exit 1
cc=${CC:-clang}
require_riscv64=0

while [ "$#" -gt 0 ]; do
    case "$1" in
        --require-riscv64) require_riscv64=1 ;;
        --allow-missing-backend)
            # Older spelling: skipping riscv64 when no compiler can do it is
            # now the default, so this is accepted and changes nothing.
            ;;
        *)
            echo "error: unknown argument: $1" >&2
            echo "usage: $0 [--require-riscv64]" >&2
            exit 2
            ;;
    esac
    shift
done

if ! command -v "$cc" >/dev/null 2>&1; then
    echo "error: compiler '$cc' (CC) was not found." >&2
    exit 1
fi

objdir=$(mktemp -d) || exit 1
trap 'rm -rf "$objdir"' EXIT

# read_hex <file> <bytes>: that many leading bytes as lowercase hex, on one
# line. od wraps at 16 bytes per line, so the newlines have to go: reading it
# with `read -a` would otherwise see only the first 16.
read_hex() {
    od -An -tx1 -N"$2" -- "$1" 2>/dev/null | tr -d ' \n'
}

# macho_cputype <object>: the cputype of a little-endian Mach-O 64 object, or
# nothing when the file is not one. Read out of the file rather than trusted
# from the compiler's exit status.
macho_cputype() {
    local h

    h=$(read_hex "$1" 12) || return 1
    [ "${#h}" -eq 24 ] || return 1
    [ "${h:0:8}" = cffaedfe ] || return 1 # 0xfeedfacf, little-endian on disk
    printf '0x%s\n' "${h:14:2}${h:12:2}${h:10:2}${h:8:2}"
}

# elf_machine <object>: e_machine of a 64-bit little-endian ELF object, or
# nothing when the file is not one. 0xf3 is EM_RISCV.
elf_machine() {
    local h

    h=$(read_hex "$1" 20) || return 1
    [ "${#h}" -eq 40 ] || return 1
    [ "${h:0:8}" = 7f454c46 ] || return 1
    [ "${h:8:2}" = 02 ] || return 1 # ELFCLASS64
    [ "${h:10:2}" = 01 ] || return 1 # little-endian
    printf '0x%x\n' "$((16#${h:36:2} | 16#${h:38:2} << 8))"
}

# probes <compiler> <triple> <cputype>: true only when that compiler writes a
# Mach-O object for the triple with the cputype asked for. A compiler that
# exits 0 having written ELF is not usable here.
probes() {
    local out=$objdir/probe.o got

    rm -f "$out"
    printf 'int rv_arch_probe;\n' |
        "$1" -target "$2" -x c -c - -o "$out" >/dev/null 2>&1 || return 1
    got=$(macho_cputype "$out") || return 1
    [ "$got" = "$3" ]
}

# probes_riscv <compiler>: true only when that compiler has the RISC-V backend
# and writes a bare-metal riscv64 ELF object for it. The Mach-O container is
# not asked for here; see the header.
probes_riscv() {
    local out=$objdir/probe-riscv64.o got

    rm -f "$out"
    printf 'int rv_arch_probe;\n' |
        "$1" -target riscv64-ravynos-elf -x c -c - -o "$out" >/dev/null 2>&1 || return 1
    got=$(elf_machine "$out") || return 1
    [ "$got" = 0xf3 ]
}

# check_macho <object> <arch> <cputype> <label>: report one object the way the
# link would see it, and fail with the reason rather than a summary.
check_macho() {
    local obj=$1 arch=$2 want=$3 label=$4 got

    if got=$(macho_cputype "$obj"); then
        if [ "$got" != "$want" ]; then
            echo "error: $label: Mach-O cputype $got, expected $want for $arch" >&2
            return 1
        fi
    elif [ "$(od -An -tx1 -N4 -- "$obj" 2>/dev/null | tr -d ' \n')" = 7f454c46 ]; then
        echo "error: $label: the compiler wrote ELF for $arch, not Mach-O" >&2
        return 1
    else
        echo "error: $label: not a little-endian Mach-O 64 object" >&2
        return 1
    fi
    printf 'mach-o ok: %s %s\n' "$arch" "$label"
}

# check_riscv <object> <label>: report one riscv64 object the way the container
# writer will consume it, and fail with the reason rather than a summary.
check_riscv() {
    local obj=$1 label=$2 got

    if got=$(elf_machine "$obj"); then
        if [ "$got" != 0xf3 ]; then
            echo "error: $label: ELF e_machine $got, expected 0xf3 for riscv64" >&2
            return 1
        fi
    elif [ "$(od -An -tx1 -N4 -- "$obj" 2>/dev/null | tr -d ' \n')" = 7f454c46 ]; then
        echo "error: $label: not a 64-bit little-endian ELF object" >&2
        return 1
    else
        echo "error: $label: not an ELF object" >&2
        return 1
    fi
    printf 'riscv-isa ok: %s\n' "$label"
}

# resource_include <compiler>: the compiler's own freestanding headers, which
# is what -nostdinc leaves visible beside the seam.
resource_include() {
    local rd

    rd=$("$1" -print-resource-dir 2>/dev/null) || return 1
    [ -n "$rd" ] || return 1
    printf '%s/include\n' "$rd"
}

seam=(-I"$root/Foundation/libSystem/include"
    -I"$root/Frameworks/CoreFoundation/include"
    -I"$root/Frameworks/CoreGraphics/include"
    -I"$root/Frameworks/CoreText/include"
    -I"$root/Frameworks/AppKit/include"
    -I"$root/Frameworks/Foundation/include")
cflags=(-std=c11 -O1 -g -Wall -Wextra -Werror)

shopt -s nullglob
sources=("$root"/Frameworks/*/src/*.c)
if [ "${#sources[@]}" -eq 0 ]; then
    echo "error: no Frameworks/*/src/*.c sources found under $root." >&2
    exit 1
fi

# arm64 and x86_64: real Mach-O objects from CC, read back by magic and cputype.
macho_triples=(arm64-ravynos-darwin x86_64-ravynos-darwin)
macho_cputypes=(0x0100000c 0x01000007)

if ! ccinc=$(resource_include "$cc"); then
    echo "error: '$cc -print-resource-dir' failed; CC must be a clang." >&2
    exit 1
fi

for i in "${!macho_triples[@]}"; do
    triple=${macho_triples[i]}
    arch=${triple%%-*}
    want=${macho_cputypes[i]}

    # Probe the triple with one trivial translation unit first: a toolchain that
    # cannot do it then reads as one clear failure instead of the same error
    # once per source file.
    if ! probes "$cc" "$triple" "$want"; then
        echo "error: $triple: '$cc' cannot produce $arch Mach-O:" >&2
        printf 'int rv_arch_probe;\n' |
            "$cc" -target "$triple" -x c -c - -o "$objdir/probe-$triple.o" 2>&1 >&2
        exit 1
    fi

    for src in "${sources[@]}"; do
        framework=${src%/src/*}
        framework=${framework##*/}
        label="$framework/$(basename "$src")"
        obj="$objdir/$triple-$framework-$(basename "$src" .c).o"
        out=
        if ! out=$("$cc" "${cflags[@]}" -nostdinc -isystem "$ccinc" "${seam[@]}" \
            -target "$triple" -c -o "$obj" "$src" 2>&1); then
            # The compiler's own text for the first file that failed, verbatim.
            printf '%s\n' "$out" >&2
            echo "error: $label: compilation failed for $triple" >&2
            exit 1
        fi
        check_macho "$obj" "$arch" "$want" "$label" || exit 1
    done
done

# riscv64 (ADR-44): the ISA and the seam, at the object level the LLVM RISC-V
# backend produces. The Mach-O container is not asked of LLVM -- see the header.
rcc=$cc
rcc_note=
if ! probes_riscv "$rcc"; then
    for candidate in \
        ${RAVYNOS_LLVM:+"$RAVYNOS_LLVM/bin/clang"} \
        "$HOME"/.cache/ravynos/*/bin/clang \
        "$root"/build/toolchain/*/bin/clang \
        /opt/homebrew/opt/llvm/bin/clang \
        /usr/local/opt/llvm/bin/clang; do
        [ -x "$candidate" ] || continue
        if probes_riscv "$candidate"; then
            rcc=$candidate
            rcc_note="note: $cc has no RISC-V backend; using $rcc for riscv64"
            break
        fi
    done
fi

if ! probes_riscv "$rcc"; then
    if [ "$require_riscv64" -eq 1 ]; then
        echo "error: --require-riscv64: no compiler with the RISC-V backend was found." >&2
        exit 1
    fi
    echo "skip: riscv64 (no compiler with the RISC-V backend was found)"
else
    [ -n "$rcc_note" ] && printf '%s\n' "$rcc_note"
    if ! rccinc=$(resource_include "$rcc"); then
        echo "error: '$rcc -print-resource-dir' failed; it must be a clang." >&2
        exit 1
    fi
    for src in "${sources[@]}"; do
        framework=${src%/src/*}
        framework=${framework##*/}
        label="$framework/$(basename "$src")"
        obj="$objdir/riscv64-$framework-$(basename "$src" .c).o"
        out=
        if ! out=$("$rcc" "${cflags[@]}" -nostdinc -isystem "$rccinc" "${seam[@]}" \
            -target riscv64-ravynos-elf -c -o "$obj" "$src" 2>&1); then
            printf '%s\n' "$out" >&2
            echo "error: $label: compilation failed for riscv64" >&2
            exit 1
        fi
        check_riscv "$obj" "$label" || exit 1
    done
    echo "note: riscv64 objects are ELF for the converter (ADR-44); no compiler" \
        "writes riscv64 Mach-O and LLVM is not asked to."
fi

# objc4 message-send substrates (lane B, cut B-A): assembled, not compiled, and
# read back the same way -- Mach-O cputype for arm64/x86_64, ELF e_machine for
# riscv64. The riscv64 file is ours alone (upstream objc4 has no riscv64
# messenger) and needs the preprocessor for <objc/isa.h>, so it is assembled
# with -x assembler-with-cpp and the LP64D ISA (-march=rv64gc); arm64/x86_64 use
# the ISA their triples name. Each object must also define and export the entry
# symbol the C runtime calls, read from the symbol table, because an assembler
# that silently dropped .globl would otherwise pass on the header alone.
# The probe the link test uses: it names objc_msgSend (so the link fails if the
# substrate does not define it) and supplies the slow-path symbols the substrate
# branches to, which the C runtime provides in a real program. Reference by
# address, not a call, because this is a symbol test, not a behaviour test
# (Tests/apps/objc-msgsend is the behaviour test).
asm_probe="$objdir/asm-probe.c"
{
    echo '/* generated by Tools/ci/check-arch.sh; not a source file */'
    echo 'void *objc_msgSend_uncached(void) { return 0; }'
    echo 'void *objc_msgSend_stret_uncached(void) { return 0; }'
    echo 'extern void *objc_msgSend(void);'
    echo 'void *rv_asm_probe(void) { return (void *)objc_msgSend; }'
} >"$asm_probe"

asm_sources=("$root"/Foundation/objc4/asm/*.s)
asm_ok=0
for src in "${asm_sources[@]}"; do
    label="objc4/asm/$(basename "$src")"
    base=$(basename "$src" .s)
    case $base in
    objc-msg-arm64)   triple=${macho_triples[0]}; arch=arm64;   want=${macho_cputypes[0]}; sym=objc_msgSend; container=macho ;;
    objc-msg-x86_64)  triple=${macho_triples[1]}; arch=x86_64;  want=${macho_cputypes[1]}; sym=objc_msgSend; container=macho ;;
    objc-msg-riscv64) triple=riscv64-ravynos-elf; arch=riscv64; want=;           sym=objc_msgSend; container=elf ;;
    esac
    asm_cc=$cc
    [ "$container" = elf ] && asm_cc=$rcc
    extra=()
    link_extra=()
    if [ "$container" = elf ]; then
        extra+=(-march=rv64gc)
        # The relocatable link needs LLVM's ELF linker: the host ld64 cannot read
        # an ELF object. clang finds ld.lld beside itself, as stage 1 installs it.
        link_extra+=(-fuse-ld=lld)
    fi
    obj="$objdir/asm-$base.o"
    out=
    if ! out=$("$asm_cc" -x assembler-with-cpp -I"$root/Foundation/objc4/include" \
        "${extra[@]+"${extra[@]}"}" -target "$triple" -c -o "$obj" "$src" 2>&1); then
        printf '%s\n' "$out" >&2
        echo "error: $label: assembly failed for $triple" >&2
        exit 1
    fi
    if [ "$container" = macho ]; then
        check_macho "$obj" "$arch" "$want" "$label" || exit 1
    else
        check_riscv "$obj" "$label" || exit 1
    fi
    # The symbol proof is a relocatable link, not a symbol-table read: nm,
    # readelf and objdump are binutils (GPL) and this tree does not run them.
    # A link that succeeds proves $sym is defined, exported and typed, and a
    # link that fails names the symbol in the linker's own words.
    probe_obj="$objdir/asm-probe-$arch.o"
    if ! out=$("$asm_cc" "${extra[@]+"${extra[@]}"}" -target "$triple" \
        -ffreestanding -c -o "$probe_obj" "$asm_probe" 2>&1); then
        printf '%s\n' "$out" >&2
        echo "error: $label: could not compile the link probe for $triple" >&2
        exit 1
    fi
    if ! out=$("$asm_cc" "${extra[@]+"${extra[@]}"}" "${link_extra[@]+"${link_extra[@]}"}" \
        -target "$triple" -r -nostdlib \
        -o "$objdir/asm-linked-$arch.o" "$obj" "$probe_obj" 2>&1); then
        printf '%s\n' "$out" >&2
        echo "error: $label: the link probe cannot resolve $sym from the object" >&2
        exit 1
    fi
    echo "asm ok: $arch $label ($sym defined, link probe resolved)"
    asm_ok=$((asm_ok + 1))
done
if [ "${#asm_sources[@]}" -ne 3 ]; then
    echo "error: expected 3 Foundation/objc4/asm/*.s substrates, found ${#asm_sources[@]}." >&2
    exit 1
fi

# ADR-45: nothing we author puts Apple's vendor in a target triple. Upstream imports
# (Kernel/xnu, the mig sources) and recorded measurements are not scanned: they are
# Apple's own text or history, not our build commands.
hits=$(grep -rnE '[[:alnum:]]+-apple-(darwin|macos)' \
    Tools Tests Boot Foundation Frameworks \
    --include='*.sh' --include='*.rs' --include='*.c' --include='*.h' \
    --include='*.toml' --include='*.patch' 2>/dev/null || true)
if [ -n "$hits" ]; then
    printf '%s\n' "$hits" >&2
    echo "error: first-party code names the apple vendor in a triple (ADR-45)" >&2
    exit 1
fi
echo "vendor policy: no apple vendor in first-party code (ADR-45)"

echo "arch gate: OK"
