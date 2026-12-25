#!/bin/bash
# SPDX-License-Identifier: BSD-2-Clause
# Copyright (c) 2026 The ravynOS Authors

# Every CI gate of SYSTEM-DESIGN.md 5.6 except the boot smokes (CI's boot job
# runs those), in one place, meant to run inside the gates target of
# Tools/ci/Containerfile. Everything is compiled and linked by the stage-1
# LLVM component, which `rv bootstrap llvm` builds into build/toolchain/<key>/
# (CI restores it from the cache). CI runs this script; so can anyone with the
# image and that directory:
#
#   docker run --rm -v "$PWD:/src" -w /src ravynos-gates \
#       Tools/ci/gates.sh build/toolchain/<key> <range>
#
# usage: gates.sh <stage-1 LLVM directory> <commit-range>
#        (the range holds the commits whose messages are checked)

set -euo pipefail
step_name=start
trap 'code=$?; echo "error: gates.sh line $LINENO exited $code in step $step_name: $BASH_COMMAND" >&2' ERR

if [ "$#" -ne 2 ]; then
    echo "usage: $0 <stage-1 LLVM directory> <commit-range>" >&2
    exit 2
fi
LLVM=$1
RANGE=$2
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
cd "$ROOT"

step() {
    step_name=$1
    printf '\n== %s\n' "$*"
}

step "stage-1 LLVM ($LLVM)"
# stage1-llvm-bin.sh checks that every stage-1 tool is there and executable,
# so with its bin first on PATH each one resolves to stage 1.
llvm_bin=$(Tools/ci/stage1-llvm-bin.sh "$LLVM")
PATH="$llvm_bin:$PATH"
clang --version

step "Rust is the version rust-toolchain.toml names"
# A while loop rather than a case inside $(...): bash 3.2, which macOS still
# ships as /bin/bash, cannot parse that, and this script must at least parse
# locally. sed is out of the question: Tools/ci/check-host-tools.sh bans it in
# command position (ADR-17).
want=''
while IFS= read -r line; do
    case $line in
    'channel = "'*'"')
        want=${line#channel = \"}
        want=${want%\"}
        break
        ;;
    esac
done <rust-toolchain.toml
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

# dyld and libdyld link with Apple's ld64 (ADR-133), and rv looks it up on PATH.
# The entry's tools are named ld64 and cctools-*, never ld, so clang does not
# pick one up by itself. The xnu step below reuses the same cache entry.
step "stage-1 Apple linker (ld64)"
Tools/toolchain/ld64.sh
PATH="$PATH:$(Tools/toolchain/ld64.sh --print-bin)"

step "lint the CI and boot scripts"
step "byacc's skeleton survives a three-argument realloc macro (S02)"
Tests/toolchain/byacc-realloc/run.sh

for f in Tools/ci/*.sh Tools/toolchain/*.sh Tools/toolchain/*/*.sh Tests/gates/*.sh Tests/tools/run.sh Tests/tools/*/*.sh Tests/rv/*/*.sh Tests/probes/run.sh Tests/boot/*.sh Tests/boot/t0/run.sh Tools/rvtc/*.sh Tests/host/rvtc/*.sh Tests/toolchain/*/*.sh Tests/iig/*.sh Tests/kexts/*/*.sh Manifests/mig/tests/*.sh Manifests/libfirehose_kernel/*.sh Tools/xnu-setup/*.sh Manifests/xnu-headers/*.sh Manifests/Libc-headers/*.sh Tests/userland/*/*.sh Boot/*.sh Kernel/make.sh Kernel/kext.sh; do
    bash -n "$f"
done
shellcheck Tools/ci/*.sh Tools/toolchain/*.sh Tools/toolchain/*/*.sh Tests/gates/*.sh Tests/tools/run.sh Tests/tools/*/*.sh Tests/rv/*/*.sh Tests/probes/run.sh Tests/boot/*.sh Tests/boot/t0/run.sh Tools/rvtc/*.sh Tests/host/rvtc/*.sh Tests/toolchain/*/*.sh Tests/iig/*.sh Tests/kexts/*/*.sh Manifests/mig/tests/*.sh Manifests/libfirehose_kernel/*.sh Tools/xnu-setup/*.sh Manifests/xnu-headers/*.sh Manifests/Libc-headers/*.sh Tests/userland/*/*.sh Boot/*.sh Kernel/make.sh Kernel/kext.sh

step "host-tool, SPDX, format, layout and commit-subject gates"
Tools/ci/check-host-tools.sh
Tools/ci/check-spdx.sh
Tools/ci/check-format.sh
Tools/ci/check-layout.sh
Tools/ci/check-crate-licenses.sh
Tools/ci/check-vendored-licenses.sh
Tools/ci/check-corecrypto-contract.sh
Tools/ci/check-commit-subjects.sh "$RANGE"

step "framework sources build for arm64, x86_64 and riscv64"
Tools/ci/check-arch.sh

step "string substrate: a compiled literal is read by CFString"
Tests/apps/cf-string/run-host.sh

step "host-tool tests"
Tests/tools/run.sh

step "bench-compare: a slowdown must repeat to fail"
bash Tests/gates/bench-compare-test.sh

step "bench-floor: a ratio under its stored floor twice must fail"
bash Tests/gates/bench-floor-test.sh

step "check-bti: a global arm64 function without a landing pad must fail"
bash Tests/gates/check-bti-test.sh


step "boot loader: malformed ELF is refused"
Tests/boot/elf-parse.sh

step "boot loader: malformed Mach-O is refused"
Tests/boot/macho-parse.sh

step "boot loader: the command line is the firmware's, not a built-in one"
Tests/boot/cmdline.sh

step "boot loader: only a well-formed ACPI MCFG names the PCI window"
Tests/boot/acpi-mcfg.sh

step "boot loader: boot_args.Video is the firmware's GOP mode (S04)"
Tests/boot/video.sh

step "boot loader: ExitBootServices retries without boot services"
Tests/boot/exit-boot.sh

step "boot loader: placement, arena, runtime regions, frequencies and seed (S04)"
Tests/boot/handoff-units.sh

# AGENTS.md: a run builds into a new directory and reuses none, so cargo
# writes into one of its own under RV_BUILD_DIR (or build/). rv has no such
# option: S01 has it write build/<target>/build.ninja in the tree it builds,
# so the rv builds below update build/<arch>-ravynos as ninja does, and the
# checks read build.ninja there.
out_base=${RV_BUILD_DIR:-$ROOT/build}/gates

step "boot loader: the qemu virt fdt becomes the rvvirt apple device tree"
BOOT_BUILD_DIR="$out_base" bash Tests/boot/fdt-adt.sh
mkdir -p "$out_base"
cargo_out=$(mktemp -d "$out_base/run.XXXXXX")

step "rv: tests, lints"
cargo test --locked --manifest-path Tools/rv/Cargo.toml --target-dir "$cargo_out/rv"
cargo clippy --locked --manifest-path Tools/rv/Cargo.toml --target-dir "$cargo_out/rv" --all-targets -- -D warnings

step "kernelcache: tests, lints (ADR-84)"
cargo test --locked --manifest-path Tools/kernelcache/Cargo.toml --target-dir "$cargo_out/kernelcache"
cargo clippy --locked --manifest-path Tools/kernelcache/Cargo.toml --target-dir "$cargo_out/kernelcache" --all-targets -- -D warnings

# S02: rv links statically against musl, so no glibc is linked into it
# (GAP-08). Every gate below runs this binary, not a glibc build.
step "rv is a static musl binary"
cargo build --locked --release --target x86_64-unknown-linux-musl --manifest-path Tools/rv/Cargo.toml --target-dir "$cargo_out/rv"
RV="$cargo_out/rv/x86_64-unknown-linux-musl/release/rv"
kind=$(file -b "$RV")
case "$kind" in
    *"static-pie linked"* | *"statically linked"*) echo "$RV: $kind" ;;
    *)
        echo "error: $RV is not static: $kind" >&2
        exit 1
        ;;
esac
# Every test.toml but the qemu ones: the boot job runs the smokes, and a smoke
# run here as well would boot the same kernel twice per push. rv test has no
# kind filter, so the names are read from the manifests; a new test is picked
# up without a change here. Tests/tools (host-tools) runs the host-tool tests
# and Tests/gates/planted.sh. testspec.sh reads TOML as rv does and stops on
# a spec it cannot read, so `kind = 'script'` is not dropped.
# shellcheck disable=SC1091
. Tools/ci/testspec.sh
mapfile -t manifests < <(git ls-files -- ':(glob)Tests/**/test.toml')
names=$(testspec_names qemu "${manifests[@]}")
# boot-t0 is left out here by name: the xnu step runs Tests/boot/t0/run.sh
# itself and keeps the x86_64 image in build/gates/xnu-boot/t0/ for the boot job.
names=$(printf '%s\n' "$names" | grep -vx 'boot-t0' || true)
mapfile -t tests <<<"$names"
[ -n "$names" ] || {
    echo "error: no test.toml under Tests/ names a test to run" >&2
    exit 1
}
# clang takes its target from the name it is run by, so these links are the
# cross compilers of the libcc_kext arm64 and riscv64 suites; there is no GCC.
mkdir "$cargo_out/cross"
for triple in aarch64-linux-gnu riscv64-linux-gnu; do
    ln -s "$llvm_bin/clang" "$cargo_out/cross/$triple-clang"
done
PATH="$PATH:$cargo_out/cross" CC_AARCH64=aarch64-linux-gnu-clang CC_RISCV64=riscv64-linux-gnu-clang \
    "$RV" test "${tests[@]}"

step "parity ratchet: our headers do not shrink against Docs/spec/parity"
RV="$RV" Tools/ci/check-parity.sh

# ADR-36: the build tools' manifests name buildtools.sh as their recipe; rv
# runs it (a cache hit after the build-tools step). LLVM's recipe needs the stage0
# image, so the gates do not run it.
step "rv builds the stage-1 build tools from their manifests"
"$RV" build -t host byacc unifdef

step "commands whose tool is not built yet exit 3"
not_built() {
    local code=0
    "$RV" "$@" || code=$?
    [ "$code" -eq 3 ] || {
        echo "error: rv $* exited $code, expected 3 (E-NOT-BUILT)" >&2
        exit 1
    }
}
not_built symbolicate
not_built build -t riscv64-ravynos
not_built build sdk

step "vendored trees match their pins"
# rv checks HEAD's tree id against VENDORS, which an uncommitted edit does not
# change; the shell check reads the working tree as well (WP1.3).
Tools/ci/check-xnu-pristine.sh
"$RV" vendors check

step "libcorecrypto links freestanding for arm64 and x86_64"
# libcorecrypto is the only component built with CCGLUE_FREESTANDING and no
# libSystem behind it, so an undefined symbol there is a link failure CI cannot
# see until the whole-tree build reaches it.
Tools/ci/check-libcorecrypto-link.sh

step "rv build of the whole tree, which runs the S02 Mach-O assertion after every link"
# hello and hello-cli are Mach-O files that make Linux system calls, not
# Darwin programs (GAP-07); the assertion checks their format only. xnu is
# built by Kernel/make.sh, not rv (ADR-69), so the whole-tree build has no
# error. Each link output must pass the assertion, which rv prints as a
# "mach-o ok" line. The outputs expected are the link edges rv wrote into
# build.ninja, so a new component needs no change here.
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
    [ "$code" -eq 0 ] || problems+=("exit status $code, expected 0")
    [ -z "$errors" ] || problems+=("errors were: $errors")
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

step "CoreFoundation exports match Docs/spec/CoreFoundation-exports.md on both targets"
Tools/ci/exports.sh --build-dir "$ROOT/build"

step "rv codesign embeds an ad-hoc signature and --verify recomputes its pages"
# Sign a copy of what the whole-tree build just linked: a real link output, with
# the build's own copies left as linked. A flipped byte then has to make
# --verify fail, or its page check is a rubber stamp.
macho=$(while read -r word path rule _; do
    if [ "$word" = build ] && [[ $rule == link_* ]]; then
        printf '%s\n' "build/x86_64-ravynos/${path%:}"
        break
    fi
done <"build/x86_64-ravynos/build.ninja")
[ -n "$macho" ] || {
    echo "error: no link output under build/x86_64-ravynos to sign" >&2
    exit 1
}
signed=$(mktemp -d)/$(basename "$macho")
cp "$macho" "$signed"
"$RV" codesign --identifier com.ravyn.gates "$signed"
"$RV" codesign --verify "$signed"
printf '\377' | dd of="$signed" bs=1 seek=200 conv=notrunc status=none
if "$RV" codesign --verify "$signed" 2>/dev/null; then
    echo "error: rv codesign --verify accepted a tampered page" >&2
    exit 1
fi

step "kernelcache refuses input it cannot put in a collection"
# The boot smoke builds and boots a real collection; here only the refusals are
# cheap enough for the gates: an ELF, and a missing output.
kc_out=$(mktemp -d "$out_base/kernelcache.XXXXXX")
cargo build --locked --manifest-path Tools/kernelcache/Cargo.toml --target-dir "$kc_out/cargo"
KC=$kc_out/cargo/debug/kernelcache
if "$KC" -o "$kc_out/out" "$KC" 2>/dev/null; then
    echo "error: kernelcache accepted an ELF member" >&2
    exit 1
fi
if "$KC" "$KC" 2>/dev/null; then
    echo "error: kernelcache wrote no-named output" >&2
    exit 1
fi

step "xnu compiles through its own Makefiles no worse than its floor (ADR-69)"
while read -r arch floor; do
    case $arch in "" | "#"*) continue ;; esac
    xnu_run=$(mktemp -d "$out_base/xnu.XXXXXX")
    out=$(RV="$RV" Kernel/make.sh "$arch" "$xnu_run")
    printf '%s\n' "$out"
    result=$(tail -n 1 <<<"$out")
    read -r _ _ _ units _ <<<"$result"
    [ "$units" -ge "$floor" ] || {
        echo "error: xnu $arch compiled $units units, below the floor $floor in Tools/ci/xnu-compile-floor.txt" >&2
        exit 1
    }
    [ "$units" -eq "$floor" ] || echo "notice: xnu $arch is above its floor $floor; raise it in Tools/ci/xnu-compile-floor.txt"
    IFS=, read -r _ failed_units exit_part _ <<<"$result"
    case $failed_units in
    " 0 failed") ;;
    *)
        echo "error: xnu $arch compiled with failures: $result" >&2
        exit 1
        ;;
    esac
    # Both kernels must link: x86_64, and arm64 as the RVVIRT board with our
    # board library (Manifests/xnu/KernelSupport/RVVIRT) in place of Apple's
    # closed one.
    case $exit_part in
    *" exit 0") ;;
    *)
        echo "error: xnu $arch build exited non-zero: $result" >&2
        exit 1
        ;;
    esac
    if [ "$arch" = arm64 ]; then
        # Wave 2 lane A: the arm64 image is a plain arm64 (ADR-11) static
        # kernel with nothing undefined and the version banner in it; the boot
        # job packs the same file into the arm64 kernel collection.
        facts="$xnu_run/$arch-ravynos/link-facts.txt"
        [ -f "$facts" ] || {
            echo "error: xnu $arch wrote no link facts at $facts" >&2
            exit 1
        }
        while IFS= read -r pattern; do
            grep -Eq -- "$pattern" "$facts" || {
                echo "error: xnu $arch link facts ($facts) lack /$pattern/" >&2
                exit 1
            }
        done <<'FACTS'
^headers-pass ok$
^kernel .+$
^size [0-9]+$
^filetype MH_MAGIC_64[[:space:]]+ARM64[[:space:]]+ALL[[:space:]]+0x00[[:space:]]+EXECUTE([[:space:]]|$)
^segment __TEXT 0xfffffe0007004000$
^undefined 0$
^version Darwin Kernel Version 12377\.121\.6$
FACTS
        unstripped=""
        while read -r key value; do
            if [ "$key" = kernel ]; then unstripped=$value; fi
        done <"$facts"
        image=$(dirname "$unstripped")/$(basename "$unstripped" .unstripped)
        [ -f "$image" ] || image=$unstripped
        # design-arm64-board.md D-7: RVVIRT enforces BTI, so every global
        # function must start with a landing pad. Every arm64 kext the boot
        # collection carries goes through the same check when it is built.
        Tools/ci/check-bti.sh --exempt Tools/ci/bti-exempt.txt "$unstripped"
        boot_out=$out_base/xnu-boot-arm64
        mkdir -p "$boot_out"
        cp "$image" "$boot_out/kernel"
        cp "$facts" "$boot_out/link-facts.txt"
        # The arm64 boot collection (ADR-168): the kernel regrouped with
        # RVVirtPlatform.kext (platform expert, GICv3, PSCI, PL031),
        # RavynImage4.kext and RavynPthread.kext, as on x86_64; the boot job
        # boots it to T0 with Tests/boot/smoke-xnu-arm64.sh.
        hdrs_run=$(mktemp -d "$out_base/xnu-hdrs.XXXXXX")
        RV="$RV" Kernel/make.sh "$arch" "$hdrs_run" installhdrs
        kframework="$hdrs_run/$arch-ravynos/xnu/dst/System/Library/Frameworks/Kernel.framework"
        xnu_src="$xnu_run/$arch-ravynos/xnu/src"
        # The static trust cache on arm64 (ADR-169), as on x86_64 (ADR-161):
        # T0 built here (Tests/boot/t0/run.sh builds both arches, so this
        # block does not lean on the x86_64 pass), a copy ad-hoc signed with
        # 16 KiB pages, its cdhash in an RVTC image signed with a key made for
        # this build, RavynImage4 compiled with that key's public half, and a
        # copy of the cache with one entry byte flipped that rvtc must refuse.
        # The boot job boots both with Tests/boot/smoke-xnu-arm64.sh.
        BUILD_DIR=$boot_out/t0 bash Tests/boot/t0/run.sh
        [ -f "$boot_out/t0/t0-arm64" ] || {
            echo "error: Tests/boot/t0/run.sh wrote no $boot_out/t0/t0-arm64" >&2
            exit 1
        }
        tc_run=$(mktemp -d "$out_base/trustcache-arm64.XXXXXX")
        Tools/rvtc/build.sh --out "$tc_run/rvtc"
        cp "$boot_out/t0/t0-arm64" "$tc_run/launchd"
        "$RV" codesign --identifier org.ravynos.t0 "$tc_run/launchd"
        cdhash=$("$RV" codesign --cdhash "$tc_run/launchd")
        mkdir "$tc_run/key"
        "$tc_run/rvtc" build --out "$tc_run/trustcache.img" \
            --key-header "$tc_run/key/rv_tc_build_key.h" --cdhash "$cdhash"
        "$tc_run/rvtc" verify "$tc_run/trustcache.img" --key-header "$tc_run/key/rv_tc_build_key.h"
        cp "$tc_run/trustcache.img" "$tc_run/trustcache-tampered.img"
        printf '\001' | dd of="$tc_run/trustcache-tampered.img" bs=1 seek=84 conv=notrunc status=none
        if "$tc_run/rvtc" verify "$tc_run/trustcache-tampered.img" \
            --key-header "$tc_run/key/rv_tc_build_key.h"; then
            echo "error: rvtc accepted an arm64 trust cache with a flipped entry byte" >&2
            exit 1
        fi
        printf '%s\n' "$cdhash" >"$tc_run/launchd.cdhash"
        for f in launchd launchd.cdhash trustcache.img trustcache-tampered.img; do
            cp "$tc_run/$f" "$boot_out/$f"
        done
        platform_out=$boot_out/RVVirtPlatform.kext
        image4_out=$boot_out/RavynImage4.kext
        pthread_out=$boot_out/RavynPthread.kext
        RV="$RV" bash Kernel/kext.sh --arch "$arch" \
            --kernel-framework "$kframework" \
            --xnu-src "$xnu_src" \
            --src Kernel/Extensions/RVVirtPlatform/src \
            --plist Kernel/Extensions/RVVirtPlatform/Info.plist \
            --out "$platform_out"
        RV="$RV" bash Kernel/kext.sh --arch "$arch" \
            --kernel-framework "$kframework" \
            --xnu-src "$xnu_src" \
            --src Kernel/Extensions/RavynImage4/src \
            --plist Kernel/Extensions/RavynImage4/Info.plist \
            --include "$tc_run/key" --define RV_TC_HAVE_BUILD_KEY=1 \
            --out "$image4_out"
        RV="$RV" bash Kernel/kext.sh --arch "$arch" \
            --kernel-framework "$kframework" \
            --xnu-src "$xnu_src" \
            --src Libraries/libpthread/kern \
            --plist Kernel/Extensions/RavynPthread/Info.plist \
            --module pthread \
            --include Libraries/libpthread --include Libraries/libpthread/include \
            --include Libraries/libpthread/private --private-first \
            --define __PTHREAD_EXPOSE_INTERNALS__=1 --cflag -Wno-int-conversion \
            --out "$pthread_out"
        for kext in "$platform_out" "$image4_out" "$pthread_out"; do
            Tools/ci/check-bti.sh --exempt Tools/ci/bti-exempt.txt \
                "$kext/Contents/MacOS/$(basename "$kext" .kext)"
        done
        pseudo=$(find "$xnu_run/$arch-ravynos/xnu/obj" -type d -path '*/config/System.kext/PlugIns' | head -n 1)
        [ -d "$pseudo" ] || {
            echo "error: xnu $arch wrote no pseudo kexts under $xnu_run/$arch-ravynos/xnu/obj" >&2
            exit 1
        }
        "$KC" -o "$boot_out/boot.kc" --arch arm64 --kernel "$boot_out/kernel" \
            --pseudo "$pseudo" "$platform_out" "$image4_out" "$pthread_out"
    fi
    if [ "$arch" = x86_64 ]; then
        # Wave 2 lane A: the linked x86_64 image must be what the loader and
        # Boot/run-xnu.sh place on the machine, with nothing undefined and the
        # xnu version banner string in it. The boot job boots the same file, so
        # it is kept with link-facts.txt for the artifact upload.
        facts="$xnu_run/$arch-ravynos/link-facts.txt"
        [ -f "$facts" ] || {
            echo "error: xnu $arch wrote no link facts at $facts" >&2
            exit 1
        }
        while IFS= read -r pattern; do
            grep -Eq -- "$pattern" "$facts" || {
                echo "error: xnu $arch link facts ($facts) lack /$pattern/" >&2
                exit 1
            }
        done <<'FACTS'
^headers-pass ok$
^kernel .+$
^size [0-9]+$
^filetype MH_MAGIC_64[[:space:]]+X86_64[[:space:]]+ALL[[:space:]]+0x00[[:space:]]+EXECUTE([[:space:]]|$)
^unixthread 1$
^segment __HIB 0xffffff8000100000$
^segment __TEXT 0xffffff8000200000$
^undefined 0$
^version Darwin Kernel Version 12377\.121\.6$
FACTS
        unstripped=""
        while read -r key value; do
            if [ "$key" = kernel ]; then unstripped=$value; fi
        done <"$facts"
        image=$(dirname "$unstripped")/kernel
        [ -f "$image" ] || image=$unstripped
        boot_out=$out_base/xnu-boot
        mkdir -p "$boot_out"
        cp "$image" "$boot_out/kernel"
        cp "$facts" "$boot_out/link-facts.txt"
        # Wave 2 lane C: a kernel collection carrying ACPIPlatform.kext and the
        # pseudo kexts, packed with the kernelcache built above. The boot job
        # boots the same collection with Tests/boot/smoke-acpiplatform.sh.
        # Wave 2 lane D: RavynImage4.kext rides in the same collection and
        # registers the Image4 and AMFI interfaces before the trust cache
        # runtime starts; RavynPthread.kext registers the pthread function
        # table before bsd_init calls pthread_init() (ADR-128).
        hdrs_run=$(mktemp -d "$out_base/xnu-hdrs.XXXXXX")
        RV="$RV" Kernel/make.sh "$arch" "$hdrs_run" installhdrs
        kframework="$hdrs_run/$arch-ravynos/xnu/dst/System/Library/Frameworks/Kernel.framework"
        xnu_src="$xnu_run/$arch-ravynos/xnu/src"
        # Wave 2 lane B (ADR-161): T0 as the ramdisk root (/sbin/launchd,
        # mockfs, md0), built first because the static trust cache names it.
        # The xnu build above left ld64 in build/toolchain, which T0 links
        # with. A copy is ad-hoc signed (4 KiB pages for x86_64) and its cdhash
        # goes into an RVTC image that Tools/rvtc signs with a key generated
        # for this build; RavynImage4 below is compiled with that key's public
        # half, and the private half is never written. A second copy signed
        # under another identifier has a cdhash in no cache, and a copy of the
        # cache with one entry byte flipped must be refused; the boot job boots
        # all three with Tests/boot/smoke-xnu.sh and smoke-xnu-trustcache.sh.
        BUILD_DIR=$boot_out/t0 bash Tests/boot/t0/run.sh
        tc_run=$(mktemp -d "$out_base/trustcache.XXXXXX")
        Tools/rvtc/build.sh --out "$tc_run/rvtc"
        cp "$boot_out/t0/t0-x86_64" "$tc_run/launchd"
        "$RV" codesign --identifier org.ravynos.t0 "$tc_run/launchd"
        cdhash=$("$RV" codesign --cdhash "$tc_run/launchd")
        cp "$boot_out/t0/t0-x86_64" "$tc_run/launchd-unknown"
        "$RV" codesign --identifier org.ravynos.t0.unknown "$tc_run/launchd-unknown"
        unknown_cdhash=$("$RV" codesign --cdhash "$tc_run/launchd-unknown")
        mkdir "$tc_run/key"
        "$tc_run/rvtc" build --out "$tc_run/trustcache.img" \
            --key-header "$tc_run/key/rv_tc_build_key.h" --cdhash "$cdhash"
        "$tc_run/rvtc" verify "$tc_run/trustcache.img" --key-header "$tc_run/key/rv_tc_build_key.h"
        cp "$tc_run/trustcache.img" "$tc_run/trustcache-tampered.img"
        # Byte 84 is the first entry's hash type, 2 (SHA-256); 1 (SHA-1) is a
        # well-formed entry, so only the signature can catch the change.
        printf '\001' | dd of="$tc_run/trustcache-tampered.img" bs=1 seek=84 conv=notrunc status=none
        if "$tc_run/rvtc" verify "$tc_run/trustcache-tampered.img" \
            --key-header "$tc_run/key/rv_tc_build_key.h"; then
            echo "error: rvtc accepted a trust cache with a flipped entry byte" >&2
            exit 1
        fi
        printf '%s\n' "$cdhash" >"$tc_run/launchd.cdhash"
        printf '%s\n' "$unknown_cdhash" >"$tc_run/launchd-unknown.cdhash"
        for f in launchd launchd.cdhash launchd-unknown launchd-unknown.cdhash \
            trustcache.img trustcache-tampered.img; do
            cp "$tc_run/$f" "$boot_out/$f"
        done
        kext_out=$boot_out/ACPIPlatform.kext
        image4_out=$boot_out/RavynImage4.kext
        pthread_out=$boot_out/RavynPthread.kext
        RV="$RV" bash Kernel/kext.sh --arch "$arch" \
            --kernel-framework "$kframework" \
            --xnu-src "$xnu_src" \
            --src Kernel/Extensions/ACPIPlatform/src \
            --plist Kernel/Extensions/ACPIPlatform/Info.plist \
            --out "$kext_out"
        RV="$RV" bash Kernel/kext.sh --arch "$arch" \
            --kernel-framework "$kframework" \
            --xnu-src "$xnu_src" \
            --src Kernel/Extensions/RavynImage4/src \
            --plist Kernel/Extensions/RavynImage4/Info.plist \
            --include "$tc_run/key" --define RV_TC_HAVE_BUILD_KEY=1 \
            --out "$image4_out"
        RV="$RV" bash Kernel/kext.sh --arch "$arch" \
            --kernel-framework "$kframework" \
            --xnu-src "$xnu_src" \
            --src Libraries/libpthread/kern \
            --plist Kernel/Extensions/RavynPthread/Info.plist \
            --module pthread \
            --include Libraries/libpthread --include Libraries/libpthread/include \
            --include Libraries/libpthread/private --private-first \
            --define __PTHREAD_EXPOSE_INTERNALS__=1 --cflag -Wno-int-conversion \
            --out "$pthread_out"
        pseudo=$(find "$xnu_run/$arch-ravynos/xnu/obj" -type d -path '*/config/System.kext/PlugIns' | head -n 1)
        [ -d "$pseudo" ] || {
            echo "error: xnu $arch wrote no pseudo kexts under $xnu_run/$arch-ravynos/xnu/obj" >&2
            exit 1
        }
        "$KC" -o "$boot_out/boot.kc" --kernel "$boot_out/kernel" --pseudo "$pseudo" \
            "$kext_out" "$image4_out" "$pthread_out"
    fi
    step "iig: the DriverKit headers it generates compile for $arch (WP1.9)"
    RV="$RV" RV_EXPORT_HDRS="$xnu_run/$arch-ravynos/xnu/obj/EXPORT_HDRS" Tests/iig/driverkit-headers.sh
done <Tools/ci/xnu-compile-floor.txt

step "the read-only S01 commands answer for the built tree"
# grep reads to the end (no -q), so rv never writes into a closed pipe.
"$RV" graph libhello | grep -x 'libhello (foundation)' >/dev/null
read -r deployment <Tools/rv/deployment-version
"$RV" shell -t arm64-ravynos --print libhello | grep -- "--target=arm64-ravynos-macosx$deployment " >/dev/null
"$RV" sdk -t x86_64-ravynos
[ -f build/x86_64-ravynos/sysroot/usr/lib/libhello.dylib ]
"$RV" audit size -t x86_64-ravynos | grep 'total (x86_64-ravynos)' >/dev/null

# The negative fixtures ran above as `rv test rv-negative`.
step "license audit"
"$RV" audit license

printf '\nall gates passed\n'
