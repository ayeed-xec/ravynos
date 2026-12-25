#!/usr/bin/env bash
# SPDX-License-Identifier: BSD-2-Clause
# Copyright (c) 2026 The ravynOS Authors
#
# Builds CoreFoundation.framework for x86_64 and arm64 and, for each, checks
# that the framework:
#
#   1. is an MH_DYLIB with install name
#      /System/Library/Frameworks/CoreFoundation.framework/Versions/A/CoreFoundation
#      and version 150.0.0 (current and compatibility);
#   2. loads exactly /usr/lib/libSystem.B.dylib and /usr/lib/libcorecrypto.dylib;
#   3. links honestly: every undefined symbol not exported by a staged sysroot
#      dylib is one of the gaps declared in Manifests/known-gaps.toml;
#   4. exports exactly the symbols in Docs/spec/CoreFoundation-exports.md;
#   5. exports a core set of the public API;
#   6. syntax-checks the staged public CoreFoundation headers;
#   7. compiles and links the ravynOS smoke program Tests/userland/CoreFoundation/smoke.c
#      against the framework (execution needs a booted ravynOS system).
#
# Each rv invocation writes into a fresh directory under
# ${RV_BUILD_DIR:-$root/build}/tests (AGENTS.md).

set -euo pipefail

if [ -z "${RV:-}" ]; then
    echo "CoreFoundation: RV is not set (run through rv test)" >&2
    exit 1
fi
here=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd -P)
root=$(cd "$here/../../.." && pwd -P)
tests="${RV_BUILD_DIR:-$root/build}/tests"
mkdir -p "$tests"
out=$(mktemp -d "$tests/CoreFoundation.XXXXXX")

passed=0
failed=0
check() {
    local what=$1
    shift
    if "$@" >"$out/check.log" 2>&1; then
        passed=$((passed + 1))
    else
        failed=$((failed + 1))
        echo "FAIL: $what" >&2
        head -n 20 "$out/check.log" >&2
    fi
}

identity() {
    local headers dylib_id
    headers=$(llvm-objdump --macho --private-headers "$1") || return 1
    dylib_id=$(grep -A5 'cmd LC_ID_DYLIB' <<<"$headers") &&
        [ "$(awk '$1 ~ /^MH_MAGIC/ { print $5; exit }' <<<"$headers")" = DYLIB ] &&
        grep -q 'name /System/Library/Frameworks/CoreFoundation.framework/Versions/A/CoreFoundation ' <<<"$dylib_id" &&
        grep -q 'current version 150.0.0' <<<"$dylib_id" &&
        grep -q 'compatibility version 150.0.0' <<<"$dylib_id"
}

loads() {
    local headers load count
    headers=$(llvm-objdump --macho --private-headers "$1") || return 1
    count=$(grep -c 'cmd LC_LOAD_DYLIB' <<<"$headers") &&
        [ "$count" -eq 2 ] || {
        echo "LC_LOAD_DYLIB count: ${count:-none}"
        return 1
    }
    load=$(grep -A3 'cmd LC_LOAD_DYLIB' <<<"$headers") || return 1
    grep -q 'name /usr/lib/libSystem.B.dylib ' <<<"$load" &&
        grep -q 'name /usr/lib/libcorecrypto.dylib ' <<<"$load"
}

# expected_gaps: the symbols CoreFoundation imports that no staged sysroot
# dylib exports, as declared in Manifests/known-gaps.toml (ICU-derived APIs,
# libbootstrap, flsl and the libdispatch runloop timer alias).
expected_gaps() {
    cat <<'EOF' | LC_ALL=C sort
_CFBundleAllowMixedLocalizations
_CFCalendarGetTypeID
_CFLocaleCopyCurrent
_CFLocaleGetIdentifier
_CFLocaleGetTypeID
_CFLocaleGetValue
_CFNumberFormatterCopyProperty
_CFNumberFormatterCreate
_CFNumberFormatterCreateStringWithValue
_CFNumberFormatterGetFormat
_CFNumberFormatterGetLocale
_CFNumberFormatterSetFormat
_CFNumberFormatterSetProperty
_CFStringConvertIANACharSetNameToEncoding
_CFTimeZoneGetSecondsFromGMT
_CFTimeZoneGetTypeID
__CFBundleCopyLanguageSearchListInBundle
__CFBundleCopyLanguageSearchListInDirectory
__CFCompareStringsWithLocale
___CFLocaleGetNullLocale
___CFLocaleSetNullLocale
___CFStringEncodingCreateICUEncodings
___CFStringEncodingGetICUName
___CFStringEncodingICUByteLength
___CFStringEncodingICUCharLength
___CFStringEncodingICUToBytes
___CFStringEncodingICUToUnicode
___kCFLocaleCollatorID
__dispatch_source_set_runloop_timer_4CF
_bootstrap_check_in
_bootstrap_look_up2
_bootstrap_register2
_bootstrap_strerror
_flsl
EOF
}

link_gaps() {
    local dylib=$1 build=$2 sysroot=$2/sysroot
    local imports exports gaps
    imports=$(llvm-nm -u "$dylib" | awk '{print $NF}' | LC_ALL=C sort -u) || return 1
    exports=$(
        llvm-nm -gUj "$dylib"
        for f in "$sysroot"/*/usr/lib/*.dylib "$sysroot"/*/usr/lib/system/*.dylib; do
            [ -f "$f" ] && llvm-nm -gUj "$f" 2>/dev/null
        done
    ) || return 1
    gaps=$(comm -23 <(printf '%s\n' "$imports") <(printf '%s\n' "$exports" | LC_ALL=C sort -u))
    diff -u <(expected_gaps) <(printf '%s\n' "$gaps" | LC_ALL=C sort -u)
}

exports() {
    local dylib=$1 defined symbol
    shift
    defined=$(llvm-nm -gUj "$dylib")
    for symbol in "$@"; do
        if ! grep -qxF -- "$symbol" <<<"$defined"; then
            echo "missing export: $symbol"
            return 1
        fi
    done
}

core_exports() {
    exports "$1" \
        _CFStringCreateWithCString _CFStringGetLength _CFStringGetCString \
        _CFArrayCreate _CFArrayGetCount _CFArrayGetValueAtIndex \
        _CFDictionaryCreate _CFDictionaryGetValue _CFDictionaryGetCount \
        _CFNumberCreate _CFNumberGetValue _CFDataCreate _CFDataGetBytePtr \
        _CFSetCreate _CFSetContainsValue \
        _CFRunLoopGetCurrent _CFRunLoopRunInMode _CFRunLoopAddSource \
        _CFURLCreateWithString _CFURLGetTypeID \
        _CFUUIDCreate _CFUUIDCreateString _CFUUIDGetTypeID \
        _CFPropertyListCreateWithData _CFPropertyListCreateData \
        _CFErrorCreate _CFErrorGetCode \
        _CFMessagePortCreateLocal _CFMessagePortCreateRemote \
        _CFPreferencesCopyAppValue _CFPreferencesSetAppValue \
        _CFBundleGetMainBundle _CFBundleGetIdentifier \
        _CFReadStreamCreate _CFWriteStreamCreate \
        _CFSocketCreate _CFMachPortCreate \
        _CFAllocatorGetDefault _CFAllocatorAllocate \
        _CFGetRetainCount _CFRetain _CFRelease \
        _kCFTypeArrayCallBacks _kCFTypeDictionaryKeyCallBacks \
        _kCFTypeDictionaryValueCallBacks _kCFBooleanTrue _kCFBooleanFalse
}

# expected_exports <spec> <arch>: the symbols the spec lists for both targets
# plus the arch's own paragraph.
expected_exports() {
    local spec=$1 arch=$2 line pre mk rest tok i inbody=0 grp='' oldifs=''
    local -A both=() only=()
    local -a parts=()
    while IFS= read -r line || [ -n "$line" ]; do
        case $line in
            '## Gap'*) break ;;
            '## '*)
                inbody=1
                continue
                ;;
        esac
        if [ "$inbody" = 0 ] || [ -z "$line" ]; then continue; fi
        rest=$line
        while [ -n "$rest" ]; do
            if [[ $rest =~ ^(.*)x86_64\ only:(.*)$ ]]; then
                pre=${BASH_REMATCH[1]} mk=x86_64 rest=${BASH_REMATCH[2]}
            elif [[ $rest =~ ^(.*)arm64\ only:(.*)$ ]]; then
                pre=${BASH_REMATCH[1]} mk=arm64 rest=${BASH_REMATCH[2]}
            elif [[ $rest =~ ^(.*)Both\ targets:(.*)$ ]]; then
                pre=${BASH_REMATCH[1]} mk=both rest=${BASH_REMATCH[2]}
            else
                pre=$rest; mk=''; rest=''
            fi
            oldifs=$IFS
            IFS='`' read -r -a parts <<< "$pre"
            IFS=$oldifs
            for ((i = 1; i < ${#parts[@]}; i += 2)); do
                tok=${parts[i]}
                [[ $tok == _* || $tok == \$* ]] || continue
                if [ "$grp" = both ]; then both[$tok]=1
                elif [ "$grp" = "$arch" ]; then only[$tok]=1
                fi
            done
            if [ -n "$mk" ]; then grp=$mk; fi
        done
    done < "$spec"
    printf '%s\n' "${!both[@]}" "${!only[@]}" | sort -u
}

export_list() {
    diff -u <(expected_exports "$root/Docs/spec/CoreFoundation-exports.md" "$1") \
        <(llvm-nm -gUj "$2" | LC_ALL=C sort -u)
}

# headers_probe <arch> <build-dir>: syntax-checks the staged public
# CoreFoundation headers for the target.
headers_probe() {
    local arch=$1 build=$2 sysroot=$2/sysroot dir probe=$out/probe-$1.c
    local -a flags=(--target="$arch-ravynos-macosx27.2" -nostdlibinc -fblocks -std=gnu11)
    for dir in "$sysroot"/*; do
        [ -d "$dir/usr/include" ] && flags+=(-isystem "$dir/usr/include")
        [ -d "$dir/usr/local/include" ] && flags+=(-isystem "$dir/usr/local/include")
        [ -d "$dir/System/Library/Frameworks" ] && flags+=(-F "$dir/System/Library/Frameworks")
    done
    cat > "$probe" <<'EOF'
#include <CoreFoundation/CoreFoundation.h>
#include <CoreFoundation/CFString.h>
#include <CoreFoundation/CFArray.h>
#include <CoreFoundation/CFDictionary.h>
#include <CoreFoundation/CFSet.h>
#include <CoreFoundation/CFBag.h>
#include <CoreFoundation/CFNumber.h>
#include <CoreFoundation/CFData.h>
#include <CoreFoundation/CFDate.h>
#include <CoreFoundation/CFURL.h>
#include <CoreFoundation/CFUUID.h>
#include <CoreFoundation/CFError.h>
#include <CoreFoundation/CFRunLoop.h>
#include <CoreFoundation/CFMachPort.h>
#include <CoreFoundation/CFMessagePort.h>
#include <CoreFoundation/CFBundle.h>
#include <CoreFoundation/CFPreferences.h>
#include <CoreFoundation/CFPropertyList.h>
#include <CoreFoundation/CFStream.h>
#include <CoreFoundation/CFSocket.h>
#include <CoreFoundation/CFPlugIn.h>
#include <CoreFoundation/CFUserNotification.h>
#include <CoreFoundation/CFCharacterSet.h>
#include <CoreFoundation/CFBinaryHeap.h>
#include <CoreFoundation/CFTree.h>
#include <CoreFoundation/CFXMLParser.h>

void probe(void)
{
    CFStringRef s = CFStringCreateWithCString(NULL, "probe", kCFStringEncodingUTF8);
    CFMutableArrayRef a = CFArrayCreateMutable(NULL, 0, &kCFTypeArrayCallBacks);
    CFMutableDictionaryRef d = CFDictionaryCreateMutable(NULL, 0,
        &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    CFURLRef u = CFURLCreateWithString(NULL, s, NULL);
    CFRunLoopTimerRef t = CFRunLoopTimerCreate(NULL, 0, 0, 0, 0, NULL, NULL);
    CFMessagePortRef m = CFMessagePortCreateLocal(NULL, s, NULL, NULL, NULL);
    CFArrayAppendValue(a, s);
    CFDictionarySetValue(d, s, u);
    CFRelease(m);
    CFRelease(t);
    CFRelease(u);
    CFRelease(d);
    CFRelease(a);
    CFRelease(s);
}
EOF
    clang "${flags[@]}" -fsyntax-only "$probe"
}

# smoke_probe <arch> <build-dir>: compiles and links the ravynOS smoke program
# against the framework and checks the linked Mach-O loads CoreFoundation.
smoke_probe() {
    local arch=$1 build=$2 sysroot=$2/sysroot
    local dylib=$build/CoreFoundation/CoreFoundation.framework/Versions/A/CoreFoundation
    local obj=$out/smoke-$arch.o exe=$out/cf-smoke-$arch dir load
    local -a flags=(--target="$arch-ravynos-macosx27.2" -ffreestanding -fno-builtin
        -nostdlibinc -isysroot "$sysroot" -fblocks -fconstant-cfstrings
        -fno-stack-protector -Os)
    for dir in "$sysroot"/*; do
        [ -d "$dir/usr/include" ] && flags+=(-isystem "$dir/usr/include")
        [ -d "$dir/usr/local/include" ] && flags+=(-isystem "$dir/usr/local/include")
        [ -d "$dir/System/Library/Frameworks" ] && flags+=(-F "$dir/System/Library/Frameworks")
    done
    clang "${flags[@]}" -c "$here/smoke.c" -o "$obj" || return 1
    ld64.lld -arch "$arch" -platform_version macos 27.2 27.2 -fixup_chains \
        -e __start -o "$exe" "$obj" "$dylib" -L "$sysroot/reexports" || return 1
    [ "$(llvm-objdump --macho --private-headers "$exe" |
        awk '$1 ~ /^MH_MAGIC/ { print $5; exit }')" = EXECUTE ] || return 1
    load=$(llvm-otool -L "$exe") || return 1
    [ "$(grep -c '^	' <<<"$load")" -eq 1 ] || {
        printf '%s\n' "$load"
        return 1
    }
    grep -q '/System/Library/Frameworks/CoreFoundation.framework/Versions/A/CoreFoundation' <<<"$load"
}

for arch in x86_64 arm64; do
    if ! RV_BUILD_DIR=$out "$RV" --root "$root" build -t "$arch-ravynos" CoreFoundation >"$out/$arch.log" 2>&1; then
        tail -n 20 "$out/$arch.log" >&2
        echo "CoreFoundation: rv build -t $arch-ravynos failed" >&2
        failed=$((failed + 7))
        continue
    fi
    dylib=$out/$arch-ravynos/CoreFoundation/CoreFoundation.framework/Versions/A/CoreFoundation
    check "$arch: identity" identity "$dylib"
    check "$arch: loads only libSystem.B and libcorecrypto" loads "$dylib"
    check "$arch: link gaps match known-gaps.toml" link_gaps "$dylib" "$out/$arch-ravynos"
    check "$arch: exports match Docs/spec/CoreFoundation-exports.md" export_list "$arch" "$dylib"
    check "$arch: core exports" core_exports "$dylib"
    check "$arch: public headers probe" headers_probe "$arch" "$out/$arch-ravynos"
    check "$arch: smoke program compiles and links" smoke_probe "$arch" "$out/$arch-ravynos"
done

echo "CoreFoundation: $passed passed, $failed failed"
[ "$failed" -eq 0 ]
