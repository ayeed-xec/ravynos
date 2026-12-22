<!-- SPDX-License-Identifier: BSD-2-Clause -->
<!-- Copyright (c) 2026 The ravynOS Authors -->

# Apple's build-and-integration flow, and how ravynOS would follow it

How Apple's build service ("B&I", also "XBS") drives the engine, from public
material only: Apple's open-source releases and the old darwinbuild project.
Files were read on 2026-12-22 at these tags: xnu-12377.1.9, libpthread-539,
Libsystem-1356, libplatform-375.100.10, Libc-1752.100.10, dyld-1378,
PureDarwin/darwinbuild `cde9443`. Shorthand: `AOD/<repo>/x` is
`https://github.com/apple-oss-distributions/<repo>/blob/main/x`; `DB/x` is
`https://github.com/PureDarwin/darwinbuild/blob/master/x`; `SWB/x` as in
[swift-build.md](swift-build.md). **Inferred** marks what no public source
states.

## 1. The variables

| Variable | Meaning | Evidence |
|---|---|---|
| `SRCROOT` | The project's source tree. | `AOD/xnu/Makefile` lines 8-18; `DB/README` section 4 |
| `OBJROOT` | Intermediates. | Same |
| `SYMROOT` | Unstripped products with symbols. | Same |
| `DSTROOT` | The install root: the project's products laid out as they sit on the system. | Same; `SWB/Sources/SWBCore/Specs/CoreBuildSystem.xcspec` defines all four |
| `RC_ProjectName` | Which build project this run is. One source tree can be several projects. | `AOD/xnu/Makefile` lines 50-178 branches on `Libsyscall`, `libkxld_host`, `xnu_tests`; `DB/README` 4.1 calls it "a build alias" |
| `RC_ARCHS` | Space-separated architectures to build. | `AOD/xnu/makedefs/MakeInc.top` lines 46-49: "Accept either explicit ARCH_CONFIGS or XBS-style RC_ARCHS" |
| `RC_ProjectSourceVersion` | The project version; becomes the dylib current version. | `AOD/libpthread/xcodescripts/pthread.xcconfig` line 79: `DYLIB_CURRENT_VERSION = $(RC_ProjectSourceVersion)` |
| `RC_CFLAGS` | Non-arch flags plus one `-arch` per `RC_ARCHS` entry. | `DB/darwinxref/plugins/environment.c` line 59 |
| `RC_XBS`, `RC_BUILDIT` | `RC_XBS=YES` under the build service; `RC_BUILDIT=YES` when started by the developer wrapper `buildit`. | `AOD/xnu/config/newvers.pl` lines 88-89; `AOD/xnu/Makefile` line 183 |
| `RC_RELEASE` | The release (train) name. **Inferred** from use. | `AOD/CoreOSMakefiles/ReleaseControl/Common.make` line 49 |
| `SDKROOT` | The SDK to build against, by name or path. | `AOD/xnu/README.md` line 36; `AOD/xnu/makedefs/MakeInc.cmd` line 127 |

Other `RC_*` names seen in public files: `RC_SUPPORTED_ARCHS`,
`RC_PLATFORM_INSTALL_PATH`, `RC_DEVTOOLS`, `RC_BRIDGE` (dyld `configs/`).

## 2. The actions and their order

Swift Build defines the actions `installsrc`, `installhdrs`, `installapi`,
`install`, `clean`, `build` (`SWB/Sources/SWBProtocol/BuildAction.swift` lines
16-27).

- **`installsrc`** copies the sources into `SRCROOT` (`AOD/xnu/Makefile` lines
  94-95).
- **`installhdrs`** installs only headers into `DSTROOT`. Scripts check
  `$ACTION` to do less: `AOD/libpthread/xcodescripts/install-sys-headers.sh`
  line 26; `AOD/Libc/xcodescripts/build_linklists.sh` line 6, "Skip script
  during installhdrs". xcconfigs opt in with `INSTALLHDRS_SCRIPT_PHASE = YES`.
- **`installapi`** writes `.tbd` text stubs with TAPI, compiling nothing.
  Projects opt in with `SUPPORTS_TEXT_BASED_API = YES`
  (`AOD/libpthread/xcodescripts/pthread-tapi.xcconfig` lines 2-4;
  `AOD/Libc/xcodescripts/libc.xcconfig` lines 141-143). `TAPI_VERIFY_MODE`
  makes the later real build check itself against the stub
  (`CoreBuildSystem.xcspec` lines 1880-1911).
- **`install`** compiles, links and installs into `DSTROOT`.

Why headers and stubs first: they break cycles. libSystem's members include
each other's private headers and link each other; after `installhdrs` every
header exists, and after `installapi` every dylib has a `.tbd` to link against,
so the real builds can then run in any order that the remaining dependencies
allow. Public evidence for the order:
`AOD/dyld/dyld-vfs-overlay/write-vfs-overlay.sh` lines 8-9, "installhdrs merges
the build products into the SDK before the other targets run
installapi/install"; and `DB/README` 3.1, header installs exist for "working
around various circular dependencies".

**Inferred:** the exact production sequence (all projects' `installhdrs`, then
all `installapi`, then `install` in dependency order). Only the per-project
gates and the dyld sentence are public.

## 3. Building against the SDK earlier projects populated

- Projects name an internal SDK: `SDKROOT = macosx.internal`
  (`pthread.xcconfig` line 3; `AOD/libplatform/xcodeconfig/libplatform.xcconfig`
  line 6; `AOD/dyld/configs/base.xcconfig` line 89;
  `AOD/CoreOSMakefiles/Xcode/BSD.xcconfig`).
- Headers go to `DSTROOT` under an SDK-relative prefix:
  `${DSTROOT}/${SDK_INSTALL_HEADERS_ROOT}/usr/include` and
  `/usr/local/include` for private ones (`install-sys-headers.sh` lines 30-40).
- Later projects read them back from the SDK: `Libsyscall.xcconfig` line 32
  uses `$(SDKROOT)/$(SDK_INSTALL_HEADERS_ROOT)/System/Library/Frameworks/System.framework/PrivateHeaders`.
- Tools are found through the SDK: `xcrun -sdk $(SDKROOT) -find clang`
  (`AOD/xnu/makedefs/MakeInc.cmd` lines 219-288).
- So each project's `DSTROOT` is merged into the SDK that the next project
  builds against. Outside the build service, dyld fakes that merge with a clang
  VFS overlay that "virtually install[s] the build products into the SDK"
  (`write-vfs-overlay.sh` line 3).
- A missing earlier project is an error, not a fallback:
  `AOD/configd/configd.tproj/update-mach-services` line 147, "MISSING THE ROOT
  FOR AN ESSENTIAL PROJECT".

**Inferred:** what `macosx.internal` contains. The xnu README (line 217) says
private headers "are only available for Apple Internal Development"; nothing
public lists the SDK's contents.

## 4. Trains and ordering

- A release is a list of (project, version) pairs. That list is public:
  `https://github.com/apple-oss-distributions/distribution-macOS/blob/main/release.json`
  and `https://opensource.apple.com/releases/`. Our `VENDORS` pins are the same
  thing.
- The word "train" is public (`AOD/dyld/configs/tools_base.xcconfig` line 14,
  "RC_DEVTOOLS=YES on xcode build trains"), and so is the wrapper's name, "The
  B&I build script (~rc/bin/buildit)" (`AOD/gcc/build_gcc`). The wrapper and
  the service are not published.
- **Dependency order is not public for any current release.** The only
  published order data is in darwinbuild's old plists (section 5).
  ravynOS must derive its own, which it already does: `[deps]` in every
  manifest, checked by `rv` (ADR-112, ADR-115).

## 5. darwinbuild

- **What it did** (`DB/README` sections 2-4). `darwinbuild -init <plist>` set
  up `Sources`, `Roots`, `Headers`, `Symbols`, `Logs`. A per-release plist named
  every project, its version, its environment and its build dependencies, kept
  in an SQLite database by `darwinxref`. For one project it fetched the source
  tarball, installed the dependency roots into a `BuildRoot`, set `SRCROOT`,
  `OBJROOT`, `SYMROOT`, `DSTROOT`, `RC_ProjectName` and the plist's
  environment, pointed `SDKROOT` at an SDK inside the BuildRoot, and ran
  `xcodebuild install` if the project had an `.xcodeproj`, else `make install`
  (`DB/darwinbuild/darwinbuild.in` lines 602-625, 750-770). The result became a
  root for later projects, and the files and Mach-O load commands it produced
  were recorded. `-headers` ran `installhdrs`; `-logdeps` traced the files a
  build opened.
- **Licence.** BSD-style (`DB/LICENSE.txt`, "Copyright © 2004-2012 Apple
  Inc.", "Redistribution and use in source and binary forms"). Acceptable under
  ADR-48. It bundles SQLite (public domain).
- **State.** Dead. `macosforge/darwinbuild` and the PureDarwin fork are both
  archived; the last substantive commits are from 2020-2021. The bundled plists
  stop at build 12A269 (OS X 10.8); the README targets a third-party plist for
  macOS 10.12.4. It calls closed `xcodebuild`, so it never ran on Linux.
- **Use to us.** A design reference for the flow in section 6, nothing more.
  Its recorded-roots and load-command database is the same idea as `rv`'s
  Mach-O and dependency checks.

## 6. How ravynOS would follow the flow

| Apple's flow | ravynOS |
|---|---|
| Release = list of project versions | `VENDORS` pins (ADR-49) |
| `SRCROOT` | The component directory, read-only (ADR-10) |
| `OBJROOT`, `SYMROOT`, `DSTROOT` | Per component and per run under the build directory: `build/<sdk>/<component>/{obj,sym,dst}`; never inside the source tree |
| `RC_ProjectName` | The manifest name. One tree, several projects is already how `libpthread` and `libpthread-headers` work |
| `RC_ARCHS` | The target's architecture list ([multi-platform.md](multi-platform.md)) |
| `RC_ProjectSourceVersion` | Taken from the `VENDORS` tag (`libpthread-539.100.4` gives `539.100.4`), replacing `current_version` typed into manifests |
| Pass 1: `installhdrs` for every project | Today's `*-headers` manifests. Native: the same projects built with action `installhdrs` |
| Pass 2: `installapi` | Not done today; we link real dylibs in order and list cycles as known gaps (GAP-66). Native: `.tbd` stubs first, which removes the upward-link workarounds |
| Pass 3: `install` in dependency order | `rv build` in `[deps]` order |
| Merge `DSTROOT` into the SDK | `rv` installs into `build/<target>/sysroot`; that sysroot is our `macosx.internal` |
| Missing root is an error | `rv`'s dependency-honesty check (ADR-112): an undeclared import fails the build |
| Verification after install | `rv`'s Mach-O assertions (S02) and export specs (ADR-116), run over `DSTROOT` whichever engine produced it |

The three-pass order is the one design change this flow asks of us regardless
of engine: it is what lets Apple's projects build with their real link lines.
