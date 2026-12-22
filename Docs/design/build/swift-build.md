<!-- SPDX-License-Identifier: BSD-2-Clause -->
<!-- Copyright (c) 2026 The ravynOS Authors -->

# Swift Build: how Apple's open build engine works

Research for the native-build question (see [recommendation.md](recommendation.md)).
Every claim cites a file read on 2026-12-22 from the public repository at
commit `6c838b621250e10f15fd8c2e0d8346d20409b2e2` (main, 2026-12-21). `SWB/x`
below means
`https://github.com/swiftlang/swift-build/blob/6c838b621250e10f15fd8c2e0d8346d20409b2e2/x`.
Nothing here comes from Xcode's binaries, its private specs or an Apple SDK.
A claim that could not be confirmed is marked **Inferred**.

## 1. Licence

Apache-2.0: `SWB/LICENSE.txt` is the Apache License 2.0 text, and the README
points at `https://swift.org/LICENSE.txt` (Apache-2.0 with the runtime library
exception). Its engine dependency, swift-llbuild, is under the same licence.
Both are inside the ADR-48 list.

## 2. Architecture

The README states what it is: "a high-level build system based on llbuild",
"used by SwiftPM, Xcode, and Swift Playground" (`SWB/README.md`). The layers
below are named in `SWB/SwiftBuild.docc/Architecture/build-system-architecture.md`.

| Layer | Module | What it does |
|---|---|---|
| Service | `SWBBuildService`, `SwiftBuild`, `SWBProtocol` | Runs as a separate process; the client sends serialized messages over a pipe. One service per client process. |
| Project model | `SWBCore/ProjectModel`, `SWBProjectModel` | The workspace, projects, targets, build phases, build configurations, as loaded from a PIF. |
| Settings | `SWBMacro`, `SWBCore/Settings` | Typed build-setting declarations, `$(X)` expression parsing and evaluation, conditions such as `[sdk=...]` and `[arch=...]`, xcconfig loading. |
| Specifications | `SWB*Platform/Specs/*.xcspec`, `SWBCore/SpecImplementations` | Data files that describe tools, file types, product types and architectures. |
| Platforms, SDKs, toolchains | `SWBCore/PlatformRegistry.swift`, `SDKRegistry.swift`, `ToolchainRegistry.swift` | Loaded from disk at start, not from the PIF. |
| Task construction | `SWBTaskConstruction` | Turns (workspace, build request) into tasks with full command lines: a `BuildPlan`. |
| Task execution | `SWBTaskExecution`, `SWBBuildSystem` | Writes the llbuild manifest, runs tasks, some of them in-process "task actions". |
| Engine | `SWBLLBuild` | A shim over llbuild's C API; llbuild is linked into the service. |

### 2.1 PIF, the project model

"The Project Interchange Format (PIF) is a structured representation of the
project model created by clients to send to Swift Build"
(`SWB/SwiftBuild.docc/Core/project-interchange-format.md`). It is JSON: a
workspace object, project objects and target objects, each with a signature so
a client can send only what changed. The same document says what a PIF does
**not** hold: environment variables, specifications, platform and SDK
definitions, toolchain definitions, and the per-build request (action, run
destination, overrides). Those come from the `Core` object and from the build
request.

### 2.2 xcspec specifications

"Swift Build uses external data files known as `xcspec` files for storing the
specification data" (`SWB/SwiftBuild.docc/Core/xcspecs.md`). They are property
lists with `Identifier`, `Type`, optional `Domain`, `BasedOn` and `Class`. They
are "automatically discovered and loaded from plugins. These plugins are
provided by the Swift Build project itself." The repository carries 132 of
them:

| Plugin | xcspec files | Examples |
|---|---|---|
| `SWBUniversalPlatform` | 31 | `Clang.xcspec`, `Ld.xcspec`, `Libtool.xcspec`, `TAPI.xcspec`, `Unifdef.xcspec`, `Yacc.xcspec`, `Lex.xcspec`, `PBXCp.xcspec`, `ProductTypes.xcspec`, `StripSymbols.xcspec`, `CodeSign.xcspec` |
| `SWBApplePlatform` | 80 | `macOSProductTypes.xcspec`, `macOSArchitectures.xcspec`, `DarwinProductTypes.xcspec`, `DarwinLibtool.xcspec`, `MiG.xcspec`, `DTrace.xcspec`, `Lipo.xcspec`, `KernelExtension.xcspec`, `Iig.xcspec`, `DriverKit.xcspec`, `iOSDevice.xcspec`, `watchOSDevice.xcspec` |
| `SWBCore` | 3 | `CoreBuildSystem.xcspec` (the build settings themselves), `NativeBuildSystem.xcspec`, `ExternalBuildSystem.xcspec` |
| Others | 18 | Android, generic Unix, QNX, WebAssembly, Windows |

### 2.3 Build-system core and task construction

A `ProductPlanner` makes a `ProductPlan` per target and a `TaskProducer` per
chunk of work; "a task producer roughly corresponds to a build phase". Producers
call tool specifications to create tasks. The result is a `BuildPlan`, from
which the build description and the llbuild manifest are written
(`build-system-architecture.md`, "Task Construction"). Producers for Xcode's
phases are in
`SWB/Sources/SWBTaskConstruction/TaskProducers/BuildPhaseTaskProducers/`:
`SourcesTaskProducer`, `HeadersTaskProducer`, `CopyFilesTaskProducer`,
`ShellScriptTaskProducer`, `BuildRuleTaskProducer` and others.

Shell-script phases are supported. `ShellScriptTaskProducer.swift` (lines
159-164) computes the script environment from the target's settings and exports
`SCRIPT_INPUT_FILE_n` and the file-list variables, as Xcode does.

Build actions are an enum in `SWB/Sources/SWBProtocol/BuildAction.swift`
(lines 16-27): `build`, `clean`, `install`, `installapi`, `installhdrs`,
`installloc`, `installsrc` and others. These are the actions Apple's flow uses
([apple-bi-flow.md](apple-bi-flow.md)).

### 2.4 How it drives clang, ld and the other tools

Each tool is a spec with an executable name and an option table that maps build
settings to arguments. `Clang.xcspec` names `ExecPath = "clang"` (line 34);
`Unifdef.xcspec` names `unifdef`; `TAPI.xcspec` names `$(TAPI_EXEC)`.
`Ld.xcspec` (`com.apple.pbx.linkers.ld`) builds the link command, and has
`ALTERNATE_LINKER` and `ALTERNATE_LINKER_PATH` settings (lines 1019-1053) to
pick a different linker. Executables are found through the toolchain registry
(`ToolchainRegistry.swift`, which reads a toolchain's `Info.plist` or
`ToolchainInfo.plist`, line 118). Some steps never leave the process: file
copies, Info.plist processing and the linker wrapper are task actions under
`SWB/Sources/SWBTaskExecution/TaskActions/`.

xcconfig files are read by `SWB/Sources/SWBCore/MacroConfigFileLoader.swift`,
which also resolves the `#include "<DEVELOPER_DIR>/..."` form (lines 178-184)
that Apple's projects use.

## 3. From `.xcodeproj` to what Swift Build consumes

The conversion is **not** in the open source. When the service is given an
`.xcodeproj` or `.xcworkspace` it runs Xcode:

```
Process.getOutput(url: URL(fileURLWithPath: "/usr/bin/xcrun"),
    arguments: ["xcodebuild", "-dumpPIF", pifPath.str, argument, path.str], ...
```

(`SWB/Sources/SWBBuildService/Messages.swift`, lines 242-275). The same code
accepts a `.json` or `.pif` file directly. A search of `Sources/` for a
`project.pbxproj` reader finds none; the only other mentions of `xcodeproj` are
file-type specs and a mock PIF in a console command. So the open engine starts
at the PIF, and the reader of Xcode's project file format lives in closed Xcode.

`SWBProjectModel` and the PIF document describe the format well enough to
write one. `rv xcode survey` (ADR-118) already parses `project.pbxproj` and
xcconfig files, which is the hard half of a PIF generator.

## 4. What runs on Linux today

- Swift Build builds and runs on Linux. It is "the default SwiftPM build system
  in nightly snapshots" and can be turned on in Swift 6.2 and 6.3 with
  `--build-system swiftbuild` (`SWB/README.md`).
- Linux is a host and a target through `SWBGenericUnixPlatform`. "All builds
  are cross-compilation builds regardless of whether the host platform happens
  to be the same as the target platform"
  (`SWB/SwiftBuild.docc/Architecture/platform-support.md`).
- The Apple plugin is compiled and loaded on every host: `Package.swift` lists
  `SWBApplePlatform` among `pluginTargetNames` with no host condition (lines
  258-262, 480-489). Its specs therefore load on Linux.
- What the Apple plugin does not do on Linux is find a developer directory:
  `fallbackDeveloperDirectory` returns the Xcode path only when
  `hostOperatingSystem == .macOS`, otherwise `nil`
  (`SWB/Sources/SWBApplePlatform/Plugin.swift`, lines 37-39). The platform
  document says Apple targets require "an Xcode or Command Line Tools
  installation on a macOS host to provide the actual SDKs".
- Platform folders can be supplied from outside: `Core.initializePlatformRegistry`
  appends every path in the `XCODE_EXTRA_PLATFORM_FOLDERS` environment variable
  to the platform search paths, and `XCODE_ONLY_EXTRA_PLATFORM_FOLDERS` drops
  the default ones (`SWB/Sources/SWBCore/Core.swift`, lines 438-476). A
  platform is a `<Name>.platform/Info.plist`
  (`PlatformRegistry.swift`, lines 421-436); an SDK is a `<Name>.sdk` folder
  with `SDKSettings.plist` or `.json` (`SDKRegistry.swift`, lines 102-106,
  643-668).
- The test suite marks 86 tests `requireHostOS(.macOS)` and skips 7 on Linux
  (counted with `grep` over `Tests/`). **Inferred:** building a Mach-O dylib
  for an Apple platform on a Linux host is not something upstream tests, so it
  is unproven rather than known-broken. The trial in
  [recommendation.md](recommendation.md) section 4 is the test of it.

## 5. What this means for ravynOS

The engine, the settings model, the xcconfig reader, the task producers and
most Darwin tool specs are open and Apache-2.0. Three inputs are missing on
Linux, and each is data or a small program, not engine work: a PIF for each
project, platform and SDK definition folders, and a toolchain folder. They are
listed one by one in [closed-pieces.md](closed-pieces.md).
