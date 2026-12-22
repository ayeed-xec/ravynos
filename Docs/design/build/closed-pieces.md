<!-- SPDX-License-Identifier: BSD-2-Clause -->
<!-- Copyright (c) 2026 The ravynOS Authors -->

# Closed pieces: what a native build needs that only Xcode has

Question: can Swift Build build Apple's Darwin projects from their own
`.xcodeproj` and `.xcconfig` files on Linux, with no closed Xcode piece?

Short answer: **the engine can, the inputs around it cannot yet.** Every
missing piece is listed here with our replacement. None is engine code, and
none needs anything copied from Xcode: each replacement is written from the
open-source reader that consumes it (Swift Build, clang) and from Apple's
open-source projects that reference it.

Sources use the shorthand of [swift-build.md](swift-build.md): `SWB/x` is a
path in swiftlang/swift-build at commit `6c838b6`; `AOD/<repo>/x` is
`https://github.com/apple-oss-distributions/<repo>/blob/main/x`.

## 1. What Swift Build ships and what it lacks

| Input | Ships in the open source? | Evidence |
|---|---|---|
| Engine, settings model, xcconfig reader, task producers | Yes | [swift-build.md](swift-build.md) section 2 |
| Build-setting definitions | Yes | `SWB/Sources/SWBCore/Specs/CoreBuildSystem.xcspec` |
| Tool specs: clang, ld, libtool, TAPI, unifdef, yacc, lex, strip, copy | Yes | `SWB/Sources/SWBUniversalPlatform/Specs/` (31 files) |
| Darwin specs: product types, architectures, MiG, DTrace, lipo, kext, DriverKit, iig | Yes | `SWB/Sources/SWBApplePlatform/Specs/` (80 files) |
| Per-OS spec files for macOS, iOS, watchOS, tvOS, visionOS | Yes | `macOSProductTypes.xcspec`, `iOSDevice.xcspec`, `watchOSDevice.xcspec` and siblings in the same folder |
| `.xcodeproj` / `.xcworkspace` reader | **No** | `SWB/Sources/SWBBuildService/Messages.swift` lines 242-275 runs `xcrun xcodebuild -dumpPIF` |
| Platform definitions (`MacOSX.platform/Info.plist` and the others) | **No** | Looked up under `<developer dir>/Platforms` (`SWB/Sources/SWBCore/Core.swift` lines 455-476) |
| SDK definitions (`SDKSettings.plist` / `.json`) and SDK content | **No** | `SWB/Sources/SWBCore/SDKRegistry.swift` lines 102-106, 643-668 |
| `*.internal` SDK names | **No** | The default `supportedSDKCanonicalNameSuffixes` is empty (`SWB/Sources/SWBCore/Extensions/SDKRegistryExtension.swift` lines 30-32) and no plugin in the repository overrides it |
| Toolchain folder (`XcodeDefault.xctoolchain`) | **No** | Search paths are `<developer dir>/Toolchains` and `/Library/Developer/Toolchains` (`Core.swift` lines 281-299) |
| A developer directory on Linux | **No** | `SWB/Sources/SWBApplePlatform/Plugin.swift` lines 37-39 returns `nil` off macOS |

## 2. Each closed piece and our replacement

### 2.1 Project reader: `.xcodeproj` to PIF

- **Closed piece.** `xcodebuild -dumpPIF`.
- **Needed for.** Every one of the 26 imported projects.
- **Replacement.** `rv xcode pif <project>`: extend the ADR-118 parser in
  `Tools/rv/src/xcode.rs` to write PIF JSON. It already reads targets, build
  phases, shell phases, sources, dependencies, build configurations and
  xcconfig includes. The PIF schema is public:
  `SWB/SwiftBuild.docc/Core/project-interchange-format.md` and the loaders
  under `SWB/Sources/SWBCore/ProjectModel/`.
- **Size.** Medium. The PIF keeps build settings as unevaluated strings and
  references xcconfig files by path, so the generator does no evaluation.
- **Risk.** A PIF field Xcode writes and the document omits. The loader source
  is the tie-breaker.

### 2.2 Platform definitions

- **Closed piece.** `Platforms/MacOSX.platform/Info.plist`,
  `iPhoneOS.platform`, `WatchOS.platform` and the simulator platforms.
- **Replacement.** Our own `SDK/Platforms/<Name>.platform/Info.plist`, given to
  Swift Build with `XCODE_EXTRA_PLATFORM_FOLDERS` and
  `XCODE_ONLY_EXTRA_PLATFORM_FOLDERS=YES` (`Core.swift` lines 438-476).
- **Keys the loader reads** (`SWB/Sources/SWBCore/PlatformRegistry.swift`,
  lines 445-560): `Type` (must be `Platform`), `Name`, `Identifier`,
  `Description`, `FamilyName`, `FamilyIdentifier`, optional `Version`,
  `FamilyDisplayName`, `FamilyPlatforms`, `DefaultProperties`,
  `IsDeploymentPlatform`.
- **Size.** Small: one plist per platform. Values are ours; the platform
  *names* (`macosx`, `iphoneos`, `watchos`) must match because Apple's
  xcconfigs condition on them (`[sdk=macosx*]`).

### 2.3 SDK definitions and the `*.internal` names

- **Closed piece.** `MacOSX.sdk/SDKSettings.json` and, never distributed, the
  `macosx.internal` / `iphoneos.internal` / `watchos.internal` SDKs. The tree
  has 159 references to `macosx.internal` and 82 to `iphoneos.internal` in
  imported xcconfig and project files (counted with `grep`).
- **Replacement.** ravynOS already builds its own SDK from source (ADR-02,
  ADR-13). Add to it an `SDKSettings.json` that Swift Build and clang both
  accept, with `CanonicalName = macosx<version>` and
  `Aliases = ["macosx.internal"]` (`SDKRegistry.swift` lines 667-683 read
  `CanonicalName` and `Aliases`). Our SDK *is* the internal SDK in Apple's
  sense: it is the one that holds the private headers earlier projects
  installed ([apple-bi-flow.md](apple-bi-flow.md) section 3).
- **Keys Swift Build reads** (`SDKRegistry.swift` lines 640-900):
  `CanonicalName`, `Aliases`, `DisplayName`, `DefaultProperties`,
  `CustomProperties`, `DefaultDeploymentTarget`, `MaximumDeploymentTarget`,
  `SupportedTargets`, `Variants`, `DefaultVariant`, `IsBaseSDK`, `Toolchains`,
  and the three search-path lists.
- **Keys clang reads** (`clang/lib/Basic/DarwinSDKInfo.cpp` at
  `llvmorg-21.1.6`): `CanonicalName`, `Version`, `MaximumDeploymentTarget`,
  `VersionMap`.
- **Conflict to resolve.** `rv` writes `CanonicalName: ravynos-27.2` today.
  clang maps the canonical-name prefix to an OS and Apple's xcconfigs match
  `sdk=macosx*`, so the Swift Build view of the SDK must be named `macosx...`.
  ADR-45 already says the vendor name changes no bytes; the same reasoning
  applies to the SDK name.

### 2.4 Toolchain folder

- **Closed piece.** `XcodeDefault.xctoolchain`.
- **Replacement.** A `ravynOS.xctoolchain` folder: a `ToolchainInfo.plist` and
  `usr/bin` symlinks into the stage-1 LLVM and build tools.
- **Tools the specs name, and where ours come from:**

| Spec wants | Ours |
|---|---|
| `clang`, `clang++` | stage-1 LLVM 21.1.6 |
| `ld` (through the clang driver) | `ld64.lld`, or Apple `ld64` (ADR-04) via `ALTERNATE_LINKER` |
| `libtool` | `llvm-libtool-darwin` |
| `lipo` | `llvm-lipo` |
| `strip`, `install_name_tool`, `nmedit` | `llvm-strip`, `llvm-install-name-tool`; **no `nmedit` equivalent**, see section 3 |
| `tapi` (`$(TAPI_EXEC)`) | `clang-installapi` and `llvm-readtapi` (both in LLVM 21.1.6); option parity with Apple's `tapi` is **Inferred**, not tested |
| `unifdef` | `Tools/toolchain/unifdef` |
| `mig` | `Tools/mig` |
| `yacc`, `lex` | `byacc` (ADR-60); a permissive `lex` is needed |
| `dtrace -h` | **missing**, see section 3 |
| `codesign` (`/usr/bin/codesign`) | `rv codesign`; needs a wrapper with that name or `CODE_SIGNING_ALLOWED=NO` |
| `dsymutil` | LLVM `dsymutil` |

### 2.5 Xcode-internal xcconfig and makefile includes

- **Closed piece.** Files reached through `<DEVELOPER_DIR>`.
- **Found in the tree:** `<DEVELOPER_DIR>/Makefiles/CoreOS/Xcode/BSD.xcconfig`
  (10 includes) and `<DEVELOPER_DIR>/AppleInternal/XcodeConfig/PlatformSupport.xcconfig`
  (3 includes).
- **Replacement.** `BSD.xcconfig` is public (`AOD/CoreOSMakefiles/Xcode/BSD.xcconfig`,
  APSL): import CoreOSMakefiles as a component and install it into our
  developer directory. `PlatformSupport.xcconfig` is not published: write our
  own from the settings the including projects then use (clean-room; the
  including files are the specification). Swift Build resolves
  `<DEVELOPER_DIR>` itself (`MacroConfigFileLoader.swift` lines 178-184).

### 2.6 `/AppleInternal` install paths and test harnesses

- **Closed piece.** darwintest, BATS and the `/AppleInternal/Tests/...` install
  locations (about 150 references).
- **Replacement.** None needed for products. These are test targets; they are
  left out of the build request (targets are chosen per build, not per
  project). Paths are only strings, so a test target that is wanted later
  installs under our DSTROOT unchanged.

### 2.7 Signing, provisioning and other services

- **Closed piece.** Provisioning profiles, entitlements processing against
  Apple's services, asset-catalog and Interface Builder compilers (`actool`,
  `ibtool`), CoreData and CoreML compilers.
- **Replacement.** None for the Darwin layer: the 26 projects are libraries,
  tools and kexts. For the framework and application layers the spec files are
  open but the tools are closed; those targets stay on `rv` manifests until an
  open tool exists. This bounds what "native" can cover.

## 3. Gaps with no replacement yet

| Gap | Who needs it | Plan |
|---|---|---|
| `dtrace -h` (header from `.d` provider files) | libpthread, Libc, libdispatch, xnu probes | Apple's dtrace is CDDL, outside ADR-48. Write a small provider-header generator from the public USDT documentation, or keep generating the headers in a manifest step as today. |
| `nmedit` | Projects with `EXPORTED_SYMBOLS_FILE` on static products | Check whether any pinned target reaches that path; if so, cctools `nmedit` is APSL. |
| `lex` | A few command-line tools | Permissive lex (BSD `flex` is BSD-licensed). |
| Apple `tapi` option parity | Every `installapi` target | Test `clang-installapi` against the pinned `.tbd` exports that ADR-116 already records. |
| Mach-O link on a Linux host through Swift Build | Everything | Unproven upstream; this is what the trial measures. |

## 4. The four SDK names in the question

| Name | Open definition exists? | Our answer |
|---|---|---|
| `macosx` | Spec files yes; platform and SDK definitions no | Write the platform plist and `SDKSettings.json`; content is our SDK. |
| `iphoneos` | Same | Same, when iOS starts. See [multi-platform.md](multi-platform.md). |
| `watchos` | Same | Same, when watchOS starts. |
| `*.internal` | Not defined anywhere public | An alias of our own SDK of the same platform. **Inferred** from use: Apple's projects expect the internal SDK to hold private headers under `usr/local/include` and `System.framework/PrivateHeaders` (`AOD/xnu/libsyscall/Libsyscall.xcconfig` line 32), which is what ours holds. |
