<!-- SPDX-License-Identifier: BSD-2-Clause -->
<!-- Copyright (c) 2026 The ravynOS Authors -->

# macOS, iOS and watchOS from one tree

How Apple builds the same projects for several platforms, what our toolchain
supports for each, and what to design now so iOS and watchOS do not need a
second build system.

Sources were read on 2026-12-22. `L/x` is
`https://github.com/llvm/llvm-project/blob/llvmorg-21.1.6/x`; `AOD/<repo>/x` is
`https://github.com/apple-oss-distributions/<repo>/blob/main/x` (tags:
libpthread-539, libplatform-375.100.10, Libc-1752.100.10, dyld-1378,
xnu-12377.1.9, ld64-957.1, AvailabilityVersions-157.2). Nothing was compiled
or linked for this document: every support claim is from reading source.
**Inferred** marks what is not confirmed.

## 1. How Apple's projects express several platforms

One target, one source list, and settings that vary by condition.

- **The platform list is a setting.** `SUPPORTED_PLATFORMS = macosx iphoneos
  iphonesimulator appletvos appletvsimulator watchos watchsimulator driverkit`
  (`AOD/libpthread/xcodescripts/pthread.xcconfig` line 4; the same list in
  `AOD/libplatform/xcodeconfig/libplatform.xcconfig` line 7 and
  `AOD/Libc/xcodescripts/libc.xcconfig` line 4).
- **The SDK picks the platform.** `SDKROOT = macosx.internal` is only a
  default; the build overrides it per run. xnu derives its platform from the
  SDK: `xcrun -sdk $(SDKROOT) -show-sdk-platform-path`
  (`AOD/xnu/makedefs/MakeInc.cmd` lines 146-153).
- **Differences are conditions on settings**, `[sdk=<glob>]` and
  `[arch=<glob>]`:
  - `LIBMACHO_LDFLAGS[sdk=macosx*] = -Wl,-upward-lmacho`, emptied for
    `[sdk=macosx*][arch=x86_64*]` (`pthread.xcconfig` lines 106-109)
  - `EXCLUDED_SOURCE_FILE_NAMES[sdk=iphonesimulator*] = *.c *.s`
    (`pthread.xcconfig` lines 123-124): the source list itself varies
  - `MTE_DEFINITIONS[arch=arm64e] = CONFIG_MTE=1`
    (`libplatform.xcconfig` lines 51-52)
  - `SIM_SUFFIX[sdk=*simulator*] = _sim` (`libc.xcconfig` line 68)
- **The architecture list comes from outside the project**: `RC_ARCHS`
  ([apple-bi-flow.md](apple-bi-flow.md) section 1). dyld names the full set it
  knows: `x86_64 x86_64h armv7m armv7em arm64 arm64e arm64_32`
  (`AOD/dyld/configs/ld.xcconfig` line 14). No pinned xcconfig has a literal
  `[arch=arm64_32]`; watch differences are keyed on `sdk=watch*`.

So a build is identified by the tuple **(project, SDK, architecture list,
variant)**. The project file does not change between platforms.

## 2. `TARGET_OS_*` and availability

- **clang defines the `TARGET_OS_*` macros itself** from the target triple.
  The table is `L/clang/include/clang/Basic/TargetOSMacros.def` lines 34-54
  (`TARGET_OS_OSX` is `Triple.isMacOSX()`, and so on); the Darwin driver turns
  it on by default (`L/clang/lib/Driver/ToolChains/Darwin.cpp` lines
  3280-3282). A header tests for it with
  `__has_extension(define_target_os_macros)`.
- **Our header defers to clang, then falls back to macOS.**
  `Libraries/TargetConditionals/include/TargetConditionals.h` lines 18-38
  define `TARGET_OS_OSX 1`, `TARGET_OS_IPHONE 0`, `TARGET_OS_WATCH 0` when the
  extension is off. That fallback is wrong for iOS and watchOS. It only bites
  with the extension disabled, but it should become
  `__is_target_os(...)` tests (builtins at
  `L/clang/lib/Lex/PPMacroExpansion.cpp` lines 372-379) before a second
  platform is added. Apple publishes no current `TargetConditionals.h`; the
  only open one is the old CarbonHeaders template.
- **AvailabilityVersions is already multi-platform.** `availability.dsl` names
  `macos`, `ios`, `watchos`, `tvos`, `bridgeos`, `driverkit`, `visionos`, and
  one run of the `availability` script generates the headers for all of them.
  Nothing per platform to build.
- **xnu does not use `TargetConditionals.h`** (`AOD/xnu/README.md` lines
  479-480); it strips with `XNU_PLATFORM_*` unifdef symbols.

## 3. Architectures

| Architecture | Where it is used | ABI note |
|---|---|---|
| `x86_64` | macOS (Intel), simulators | LP64 |
| `arm64` | macOS, iOS, simulators, watchOS from Series 9 on | LP64 |
| `arm64e` | Apple's own system binaries on Apple silicon; pointer authentication | LP64, signed pointers |
| `arm64_32` | watchOS Series 4 to 8 | ILP32 on 64-bit hardware. `CPU_TYPE_ARM64_32 = CPU_TYPE_ARM \| CPU_ARCH_ABI64_32` (`AOD/xnu/osfmk/mach/machine.h` lines 132, 156) |

watchOS therefore needs two device slices. Apple's announcement "New 64-bit
requirement for watchOS apps" (`https://developer.apple.com/news/?id=zt8rydnt`)
requires arm64 in App Store uploads from April 2026. **Inferred:** its exact
wording; the page could not be fetched and was read from search summaries.
**Inferred:** whether Apple's watchOS system libraries on new watches are
arm64 or arm64e.

## 4. What our toolchain supports

LLVM 21.1.6 (our stage 1) and Apple's open ld64 (`ld64-957.1`, APSL-2.0,
ADR-04).

| Target | clang 21.1.6 | ld64.lld 21.1.6 | Apple ld64-957.1 | compiler-rt builtins 21.1.6 |
|---|---|---|---|---|
| x86_64, arm64 macOS | yes | yes | yes | yes |
| arm64 iOS, simulators | yes | yes | yes | yes |
| arm64_32 watchOS | yes | yes, without chained fixups | yes | yes |
| arm64 watchOS device | **Inferred** yes (no dedicated code path) | arch and platform accepted | yes | **not in the slice list** |
| arm64e, any OS | yes; driver enables the ptrauth ABI | **no** | yes | in the Apple arch list |

Evidence:

- **clang, arm64_32.** `arm64_32` parses to `Triple::aarch64_32`
  (`L/llvm/lib/TargetParser/Triple.cpp` line 580); 32-bit pointers in the data
  layout (`L/clang/lib/Basic/Targets/AArch64.cpp` lines 1632-1633); the
  watchOS C++ ABI (`AArch64.cpp` lines 1793-1797); macro `__ARM64_ARCH_8_32__`
  (lines 1806-1809).
- **clang, arm64e.** `__arm64e__` (`AArch64.cpp` lines 1815-1816); the driver
  adds `-fptrauth-calls`, `-fptrauth-returns` and the rest, "On arm64e, we
  enable all the features required for the Darwin userspace ABI"
  (`Darwin.cpp` lines 3190-3229). **Inferred:** that upstream 21 matches
  Apple's shipping arm64e ABI in every detail; Apple's fork was not compared.
- **lld.** Mach-O targets are `ARM64.cpp`, `ARM64_32.cpp`, `X86_64.cpp`
  (`L/lld/MachO/Arch/`); anything else is "missing or unsupported -arch"
  (`L/lld/MachO/Driver.cpp` lines 800-810). The ARM64 target writes
  `CPU_SUBTYPE_ARM64_ALL` (`Arch/ARM64.cpp` line 213) and `lld/MachO` contains
  no authenticated-pointer fixup code, so it cannot produce arm64e.
  "-fixup_chains is only supported on x86_64 and arm64 targets"
  (`Driver.cpp` lines 1108-1110). `-platform_version` accepts `macos`, `ios`,
  `watchos`, `tvos`, `driverkit`, `xros` and the simulator forms (lines
  712-723).
- **Apple ld64.** `struct arm64e` and `struct arm64_32`
  (`AOD/ld64/src/ld/Architectures.hpp` lines 44-72); arm64e authenticated
  chained fixups (`src/abstraction/MachOFileAbstraction.hpp` lines 189-201).
  It is the last open Apple linker: dyld-1378 ships a `configs/ld.xcconfig`
  for the newer one but no `ld/` source directory. **Inferred** from that
  absence: the newer linker is closed.
- **compiler-rt.** watchOS builtins are `armv7 armv7k arm64_32`
  (`L/compiler-rt/cmake/builtin-config-ix.cmake` lines 178-182); arm64 for a
  watch device is absent. The slice list is filtered by probing an Apple-style
  SDK (lines 133-137).
- **Tools.** `llvm-lipo`, `llvm-libtool-darwin`, `dsymutil`, `llvm-readtapi`
  and `clang-installapi` are all in LLVM 21.1.6
  (`L/clang/tools/clang-installapi/CMakeLists.txt` line 14).
- **Kernel.** The open xnu supports `X86_64 X86_64H ARM64`
  (`AOD/xnu/makedefs/MakeInc.def` line 12) and its SoC list is Mac-only. There
  is no ARM64_32 kernel configuration in the open source, so watchOS user
  space on arm64_32 has no open kernel to run on. That is a hardware and
  kernel question, outside the build system.

## 5. Toolchain gaps, by platform

| Platform | Gap | Fix |
|---|---|---|
| macOS | none for x86_64 and arm64 | |
| macOS, iOS arm64e | lld cannot link it | Link arm64e with Apple ld64 (already ours under ADR-04), or stay on arm64 (ADR-19 names arm64, not arm64e) |
| iOS | compiler-rt and libSystem built for the `ios` platform | A second SDK and a second pass over the same projects |
| watchOS arm64_32 | No chained fixups in lld | Use ld64, or classic fixups |
| watchOS arm64 | No compiler-rt builtins slice | Patch in `Tools/toolchain/compiler-rt` patches series |
| watchOS | No open kernel for watch hardware | Out of scope here |
| all | SDK must carry `SDKSettings.json` with a platform-prefixed `CanonicalName` | [closed-pieces.md](closed-pieces.md) section 2.3 |

## 6. What must be designed now

These hold whichever engine wins. Each is cheap today and expensive after
iOS exists.

1. **A build is keyed by (component, SDK, architectures, variant), not by
   `<arch>-ravynos`.** Today's harness name carries only the architecture
   (ADR-03) and the build directory is `build/<arch>-ravynos`. Add the platform:
   `build/<sdk>/<arch>/` or a target name of the form `<arch>-<platform>`.
   macOS stays the default so no manifest changes.
2. **One SDK per platform, each with its own sysroot.** `macosx`, later
   `iphoneos` and `watchos`, each populated by the three passes of
   [apple-bi-flow.md](apple-bi-flow.md). Never one sysroot with platform
   subfolders: Apple's settings assume `$(SDKROOT)` is one platform.
3. **Conditions, not copies.** A per-platform difference is a condition on a
   setting (`[sdk=]`, `[arch=]`), as in Apple's xcconfigs. `rv` manifests have
   `[flags.<target>]` tables, which copy every flag per target (see
   `Manifests/libpthread/manifest.toml`: two identical 11-line lists). That
   does not scale to six SDK and architecture pairs.
4. **Architectures are a list per build**, and universal output is made by
   building each slice and merging with `llvm-lipo`, as `RC_ARCHS` does.
5. **The linker is chosen per architecture.** lld where it works, ld64 for
   arm64e and where chained fixups are required.
6. **`TargetConditionals.h` falls back through `__is_target_os`**, not through
   constants.
7. **Mach-O checks take the platform as input.** `rv`'s assertions check the
   `LC_BUILD_VERSION` platform and minimum version; they must read the expected
   platform from the build key instead of assuming macOS.
8. **Deployment versions per platform.** `Tools/rv/deployment-version` holds
   one number (27.2). It becomes one per platform, with AvailabilityVersions as
   the source.

With these eight in place, adding iOS is "add an SDK definition and run the
same projects again", which is how Apple does it.
