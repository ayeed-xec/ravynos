<!-- SPDX-License-Identifier: BSD-2-Clause -->
<!-- Copyright (c) 2026 The ravynOS Authors -->

# Recommendation: how ravynOS should build

Compares three ways to build the imported Darwin projects, records the trial,
and says what happens to `rv`. The evidence is in
[swift-build.md](swift-build.md), [closed-pieces.md](closed-pieces.md),
[apple-bi-flow.md](apple-bi-flow.md) and [multi-platform.md](multi-platform.md).

## 1. The requirement and the recommendation

**Owner requirement (2026-12-22):** native builds for all platforms, without
hand work. Read here as: no person restates a project's sources, flags or
script steps, for any platform, on any update.

Measured against that:

| Option | Meets it? | Why |
|---|---|---|
| A. Swift Build from Apple's own project files | Yes | The project file is the input; a new platform is a new SDK definition |
| B. Importer to `rv` manifests | No | Our evaluator and flag tables are a hand-made copy of Xcode's; 300 shell phases are ported by hand |
| C. Hand-written manifests | No | All of it is hand work |

So the recommendation is option A as the build system, and `rv` stops being
one:

1. Swift Build builds every component that ships an `.xcodeproj`. A component
   whose upstream ships a Makefile is built by that Makefile with Apple's
   `RC_*` environment, which is also what Apple does (xnu, ADR-60).
2. One workspace PIF holds all projects, so Swift Build orders targets across
   them. The three passes are three invocations: `installhdrs`, `installapi`,
   `install`.
3. Three small tools remain, none a build system: the PIF writer, the
   verifier (the Mach-O, dependency-honesty and export checks, run over a
   `DSTROOT`) and an `xcrun` shim. Whether they stay in the `rv` crate or are
   split out is an open question (section 7).
4. The trial in section 4 is the gate. It did not run in this session.
5. If the trial fails, the fallback under this requirement is to **patch
   Swift Build** and offer the patches upstream, not to fall back to the
   importer: the importer does not meet the requirement. Section 5 keeps the
   importer's reader specification because the PIF writer and the drift check
   share it.

### No hand-written manifests

The owner's clarification: the end state has no hand-written manifests. So
`Manifests/` goes, and every fact a manifest holds today needs another source
that is either upstream's own file, generated, or a recorded baseline that a
tool writes and a person only reviews.

| Manifest fact today | Source at the end state | Hand-written? |
|---|---|---|
| `sources`, `cflags`, `include_dirs`, `install_name`, versions | Upstream's `.xcodeproj` and xcconfigs, read by Swift Build | No |
| `name`, `kind`, `targets` | The project's targets and `SUPPORTED_PLATFORMS` | No |
| `[deps]` and build order | Not needed for order once `installhdrs` and `installapi` run first: after headers and stubs exist, `install` can run in any order (that is why Apple has those passes). Target dependencies inside a project come from the project file | No |
| Dependency honesty | The verifier compares each product's load commands and imports with the link line the project itself gave, and with the stubs | No |
| `[exports]`, export specs (ADR-116) | The `.tbd` that `installapi` generates, compared with the built dylib (`TAPI_VERIFY_MODE`) | No |
| `license` | The component's `LICENSE` or `APPLE_LICENSE` file, already required beside the tree (ADR-49) | No |
| `layer` | The directory the component sits in | No |
| `[[generate]]` steps, header installs | The project's own shell-script and headers phases | No |
| Known gaps | A baseline file the verifier writes; CI fails when a build's gaps differ from it. Reviewed, not authored | Recorded |
| Upstream version pins (`VENDORS`) | Generated from Apple's published release list (`distribution-macOS/release.json`) for the pinned macOS version | Generated |
| Local changes to upstream | `patches/` series (ADR-49). These are porting decisions, not build description | Yes, by nature |

What this does not cover, counted from the tree: of 68 manifests, 18 point at
a source directory with an `.xcodeproj`. The other 50 are of four kinds, and
each needs its own answer before `Manifests/` can be empty:

| Kind | Examples | Answer |
|---|---|---|
| A second manifest for a project that has an `.xcodeproj` elsewhere in its tree, or a `-headers` split | `libpthread-headers`, `libsyscall` (inside xnu), `libplatform` | Disappears: it is a target or the `installhdrs` action of the real project |
| Upstream ships a Makefile | `xnu`, `AvailabilityVersions` | Run the Makefile with the `RC_*` environment, each named as ADR-60 requires |
| First-party code | `libhello`, `libapfs`, `ACPIPlatform`, our Rust tools | It is our software, so it needs a project description that we write once. Proposed: a real project file per component (a PIF or a `Package.swift`), kept beside the code, not in `Manifests/` |
| Upstream ships neither, or a build we cannot run | `compiler-rt` builtins (CMake), CoreFoundation, frameworks we assemble from several sources | **Open.** Each needs a decision; this is where a hand-made description is hardest to avoid |

The 18 and 50 are a count by source directory and need a proper survey
(section 6, step 9); the split between the four kinds is not yet counted.

### Hand work that remains, stated plainly

"Without hand work" holds per project, per platform and per update. It does
not make these go away:

| Remaining work | How often | Size |
|---|---|---|
| PIF writer | Once | about 1,000 lines |
| Platform, SDK and toolchain definition folders | Once per platform | about 10 small files |
| Missing tools: `dtrace -h`, a permissive `lex`, `tapi` parity, `PlatformSupport.xcconfig` | Once per tool | [closed-pieces.md](closed-pieces.md) section 3 |
| Shims for tools Apple's scripts call (`xcrun`, `plutil`...) | Once per tool | small |
| Patches where an Apple project cannot build outside Apple (an internal header, an internal SDK library) | Per case, in the component's `patches/` series (ADR-49) | unknown until built |
| First-party components with no project file | Once per component | **Open:** a hand-written PIF, or a `Package.swift` (SwiftPM writes PIFs for Swift Build in the open source; not tested for dylibs with install names) |
| Targets needing closed tools (`actool`, `ibtool`) | Until an open tool exists | cannot be native |
| Each platform still needs its own kernel and hardware support | - | outside the build system |

The patches row is the honest limit: Apple's projects assume Apple's internal
SDK. Where ours lacks something they include, a person must decide what to do.
That is a porting decision, not build description, and it is recorded as a
patch or a known gap, never as a restated build.

## 1a. Build hosts

**Owner requirement (2026-12-22):** the build must run on Linux, FreeBSD,
Windows and macOS hosts, and on ravynOS itself.

Swift Build is the only one of the engines considered that upstream already
runs on all of the first four. Its host enum lists `macOS`, `windows`,
`linux`, `freebsd` and `openbsd` (`SWB/Sources/SWBUtil/ProcessInfo.swift`
lines 186-197), and its pull-request CI builds and tests on Linux, Windows and
FreeBSD (`SWB/.github/workflows/pull_request.yml`: `windows_build_command`,
`enable_freebsd_checks: true`). "All builds are cross-compilation builds"
(`platform-support.md`), which is the property a five-host build needs.

| Host | Engine | What stands in the way |
|---|---|---|
| Linux | Runs; upstream CI | The trial (section 4) |
| FreeBSD | Runs; upstream CI | Same as Linux. A Swift toolchain for FreeBSD is needed to build the engine |
| macOS | Runs; its home | Nothing from Xcode may be used, so it must be started with our developer directory, never Xcode's (`XCODE_ONLY_EXTRA_PLATFORM_FOLDERS`) |
| Windows | Runs; upstream CI | The engine is not the problem; Apple's projects are. See below |
| ravynOS | **Not yet possible** | Needs a Swift toolchain and runtime running on ravynOS. It then behaves as the macOS host does |

What is host-dependent, and so must be designed host-neutral now:

1. **Shell-script phases.** Swift Build runs them as `/bin/sh -c <script>`
   (`ShellScriptTaskProducer.swift` line 194), and Apple's about 300 phases are
   `sh`, `bash` and `perl` that call `sed`, `awk`, `unifdef`, `xcrun`, `plutil`
   and `install`. On Windows there is no `/bin/sh`. The build therefore ships
   its own userland as host tools: a permissive `sh` and the BSD utilities the
   tree already builds (`Tools/toolchain/chimerautils`, `bmake`), compiled for
   each host. On Windows that userland is the hard part and is **unproven**.
2. **xnu.** Its Makefiles need GNU make and `csh` (ADR-60). Available on four
   hosts; on Windows only inside a POSIX layer.
3. **File systems.** Apple's trees assume case-sensitive names and symbolic
   links (framework `Versions/Current`). macOS volumes are case-insensitive by
   default and Windows needs symlink privilege. The build directory must be on
   a case-sensitive volume, checked at start.
4. **Tools as host programs.** Everything in the toolchain folder
   ([closed-pieces.md](closed-pieces.md) section 2.4) is built per host. LLVM
   is portable to all five. `mig`, `unifdef`, `byacc`, the PIF writer and the
   verifier are ours and must stay free of host-only APIs; Rust and C both
   reach all five.
5. **Paths.** No absolute host path in any definition file; roots are passed
   in, as Apple's `SRCROOT`/`DSTROOT` already are.

Order of hosts: Linux first (CI is there), then macOS and FreeBSD (near-free
once Linux works), then ravynOS self-hosting when Swift runs on it, then
Windows last because of items 1 and 2. `rv` manifests and PureDarwin's CMake
do not change this picture: both would need the same host userland for
Apple's scripts.

## 2. The three options

| | A. Swift Build | B. xcodeproj importer to `rv` manifests | C. Hand-written `rv` manifests (today) |
|---|---|---|---|
| Who reads Apple's project files | Our PIF writer, then Apple's engine | Our importer | A person |
| Who evaluates build settings | Apple's engine (open, Apache-2.0) | Our re-implementation | A person |
| Who makes compiler and linker command lines | Apple's tool specs | `rv` | `rv` |
| Shell-script phases (about 300) | Run as written, with Xcode's environment | Each one ported or replaced | Each one ported or replaced |
| iOS and watchOS later | Same projects, another SDK | Importer must evaluate every `[sdk=]` and `[arch=]` condition correctly | Every manifest grows per-target tables |
| New closed dependency | None | None | None |
| New host dependency | A Swift toolchain to build the engine (Apache-2.0) | None | None |
| Drift on a macOS update | Re-run; the project file is the input | Re-import and review the diff | Re-read every project by hand |
| Works for xnu | No: xnu is built by its Makefiles (ADR-60) | No | No |
| Works for app-layer targets needing `actool`, `ibtool` | No (tools are closed) | No | Only with our own tools |

### Effort

Sizes are estimates from the source read, not measured.

| Work item | A | B | C |
|---|---|---|---|
| `rv xcode` front end hardening (26 projects parse cleanly) | needed | needed | - |
| PIF writer | about 1,000 lines of Rust | - | - |
| Platform, SDK and toolchain definition folders | about 10 small files per platform | - | - |
| Setting evaluator with conditions, `$(inherited)`, variants | - | about 2,000 lines, and it must match Xcode's semantics | - |
| Mapping of build settings to flags | - | A subset of `Clang.xcspec` and `Ld.xcspec` (thousands of option entries) re-expressed in `rv` | - |
| Shell phases | Host tools they call (`xcrun`, `unifdef`, `mig`, `plutil`...) | Port each | Port each |
| Building the engine in CI | Swift toolchain in the gates image; cache the binary | - | - |
| Per component | Fix what the trial finds | Review the generated manifest | Write the manifest |
| Fixed cost | High once | Highest (a second Xcode) | None |
| Cost per project and per platform | Lowest | Medium | Highest |

### Risks

| Risk | A | B | C |
|---|---|---|---|
| Mach-O for Apple platforms from a Linux host is untested upstream | **Main risk.** Could need patches to Swift Build | - | - |
| Tracking a moving upstream | Pin a release branch, as we pin LLVM | - | - |
| Our evaluator differs subtly from Xcode's | - | **Main risk.** Silent wrong flags; ADR-60 records what this cost for xnu | Same risk, by hand |
| Swift needed on the host | Yes. ADR-15 lists languages; a host tool built from a pinned Apache-2.0 toolchain needs an ADR line | - | - |
| Non-reproducible or opaque build | Mitigated: `rv` checks the output | - | - |
| Effort wasted if the trial fails | The PIF writer only; the front end and definition files serve B as well | - | - |

Option B is the hand-made copy of a build system that ADR-60 retired for xnu,
applied to 750 targets. It is the fallback, not the goal.

## 3. What happens to `rv`

Under the requirement of section 1, `rv` is not the build system at the end
state. Its checks and its project reader survive as tools; the list below says
which parts those are. During the move, a component's manifest keeps building
it until its native build passes the same checks, and is then deleted:

- **Stays in every case:** the Mach-O assertions after each link (S02), the
  dependency-honesty check (ADR-112, ADR-115), the export specs (ADR-116),
  `rv vendors check` (ADR-49), licence and layout gates, the SDK and sysroot
  layout, `rv xcrun` and `rv sdk -find` (Apple's scripts call `xcrun`).
- **Changes:** these checks run over a `DSTROOT`, not over rv's own link step,
  so they apply to output from either engine. That is the first change to make
  and it needs no Swift Build.
- **New:** `rv xcode pif` and `rv xcode drift`; the orchestration of the three
  passes and of train order from `[deps]`.
- **Goes:** `Manifests/`, one component at a time, as section 1's table gives
  each of its facts another source.
- **Never moves:** xnu (ADR-60), Rust crates, our own first-party components
  that have no `.xcodeproj`.

ADR-50 freezes `rv` for new build capability. This plan needs that freeze
lifted for `rv xcode pif`, `rv xcode drift`, the build key and DSTROOT-based
checks. The draft ADR asks for exactly that.

## 4. The trial

**Result: not run. Blocked before step 1 by disk space on the machine this
session ran on.** Steps 1-2 of the research found the trial plausible, so the
importer was not chosen instead; but no build was attempted, and nothing below
is an observed Swift Build result.

### What stopped it

- Free space on the host volume: 9.3 GiB of 460 GiB (`df -h`, 98% used),
  falling during the session.
- Free space inside the Docker VM: 2.7 GiB of 58.4 GiB
  (`docker run --rm alpine df -h /`).
- Needed, estimated: Swift 6.4.4 toolchain for Ubuntu 24.04 aarch64, 1.1 GB
  compressed (measured from the download's `Content-Length`) and about 3.5 GB
  unpacked; a Swift Build debug build tree, about 3 GB; LLVM 21.1.6 for Linux
  arm64, 1.87 GB compressed (measured). Total about 7 GB.
- Freeing the space meant deleting Docker images and volumes that belong to
  other work, which was not this task's to decide.

Two further inputs were also missing and would have been the next blockers:

- **No built SDK.** The only local sysroot
  (`build/x86_64-ravynos/sysroot` in another worktree) holds
  `SDKSettings.json` and empty folders, 12 KB. "Our SDK" must first be produced
  by `rv build` of libpthread's 17 dependencies.
- **No stage-1 LLVM.** `rv bootstrap llvm` builds it from source; CI restores
  it from a cache that is not on this machine.

### Blockers predicted from the source, in the order they would appear

These are predictions from reading Swift Build, to be confirmed or struck by
the real run. None was observed.

| # | Step | Predicted blocker | Source |
|---|---|---|---|
| 1 | Load `libpthread.xcodeproj` | Fails: runs `xcrun xcodebuild -dumpPIF` | `Messages.swift` 242-275 |
| 2 | Load a hand-made PIF | Should work; `.json` and `.pif` are accepted | Same |
| 3 | Start the core on Linux | No developer directory; Apple plugin returns `nil` off macOS | `SWBApplePlatform/Plugin.swift` 37-39 |
| 4 | Find platform `macosx` | None registered until `XCODE_EXTRA_PLATFORM_FOLDERS` points at ours | `Core.swift` 438-476 |
| 5 | Resolve `SDKROOT = macosx.internal` | Unknown SDK until ours declares that alias | `SDKRegistry.swift` 667-683 |
| 6 | `#include "<DEVELOPER_DIR>/Makefiles/CoreOS/Xcode/BSD.xcconfig"` | File absent until CoreOSMakefiles is installed in our developer directory | `pthread.xcconfig` line 1 |
| 7 | Find a toolchain | None until a `.xctoolchain` folder with `ToolchainInfo.plist` exists | `ToolchainRegistry.swift` 118 |
| 8 | Compile | `clang` 21.1.6 should accept the generated flags; any flag only Apple's clang knows would fail here | - |
| 9 | Shell phases | `install-sys-headers.sh` and others call `xcrun`, `unifdef`, `plutil`; each must resolve | `Libraries/libpthread/xcodescripts/` |
| 10 | `dtrace -h` for the provider header | No tool ([closed-pieces.md](closed-pieces.md) section 3) | `DTrace.xcspec` |
| 11 | Link | `-upward-lmacho`, `-alias_list`, `-dirty_data_list`: `ld64.lld` drops upward libraries (GAP-66) | `pthread.xcconfig` 79-109 |
| 12 | `installapi` | `clang-installapi` in place of `tapi` | `TAPI.xcspec` 445 |

### How to run it

Budget: one working day; stop and record at the first blocker that needs a
Swift Build source change. Needs about 8 GB free and a Linux host or
container. All output under `.scratch/swiftbuild-trial/<run>`.

1. Build Swift Build at a pinned release branch with a release Swift
   toolchain: `swift build --product swbuild`.
2. Build the SDK: `rv build -t arm64-ravynos` of libpthread's `[deps]`.
3. Write the platform, SDK-settings and toolchain folders of
   [closed-pieces.md](closed-pieces.md) sections 2.2-2.4 by hand.
4. Write the PIF for the one target `libsystem_pthread` from
   `rv xcode survey` output, by hand.
5. Run `swbuild build <pif> --target libsystem_pthread` with action `install`,
   `SDKROOT=macosx.internal`, `ARCHS=arm64`, `RC_ProjectSourceVersion=539.100.4`
   and the four roots set.
6. Run `rv`'s Mach-O and export checks over the `DSTROOT`, and compare the
   dylib's exports with the manifest build's.

Pass means: the same 13 sources compile, the dylib links, and `rv`'s checks
pass with no more known gaps than the manifest build has.

## 5. The importer, specified

This is option B's front end and also the drift tool that option A and C use.
It is specified here because it is the fallback if the trial fails and because
its reader is shared with the PIF writer.

### 5.1 What it reads

| Input | What is taken |
|---|---|
| `project.pbxproj` targets | Name, product type, product name, dependencies (`PBXTargetDependency`), build configuration list |
| Sources build phase | File list in order, per-file `COMPILER_FLAGS`, file type |
| Headers build phase | Public, private and project headers by `ATTRIBUTES` |
| Copy-files phases | Destination (`dstSubfolderSpec`, `dstPath`) and files |
| Shell-script phases | Script text, shell, input and output paths, `runOnlyForDeploymentPostprocessing` |
| Build rules | Custom rules by file pattern |
| Build configurations | Project-level and target-level settings, `baseConfigurationReference` |
| xcconfig files | Assignments, `#include` and `#include?`, `<DEVELOPER_DIR>` includes, conditions `[sdk=][arch=][config=][variant=]`, `$(inherited)`, nested `$($(X)_Y)` references |
| Aggregate and legacy targets | Recorded as ordering nodes; legacy (`make`) targets are reported, not imported |

### 5.2 What it evaluates

For one build key (SDK, architecture, configuration, variant) it resolves
settings in Xcode's order: built-in defaults, project xcconfig, project
settings, target xcconfig, target settings, command-line overrides. The
precedence and the condition rules are taken from Swift Build's settings code
(`SWBCore/Settings/Settings.swift`) as the specification, not from memory.

It then emits, per target and per key: sources after
`EXCLUDED_SOURCE_FILE_NAMES` and `INCLUDED_SOURCE_FILE_NAMES`, header search
paths, preprocessor definitions, `OTHER_CFLAGS`, `OTHER_LDFLAGS`, install path,
product name, dylib versions, exported-symbol and alias files.

### 5.3 What it refuses

An unknown `isa`, an unknown setting that affects flags, or a condition it
cannot evaluate is an error naming the file and line, never a guess (the rule
ADR-118 already set).

### 5.4 Shell-script phases

Not executed and not translated. Each is listed with a hash of its text and
classified by a reviewed table in the component's manifest directory:
`ported` (a manifest step does the same), `skipped` (with the reason), or
`pending`. A new or changed hash fails the drift check.

### 5.5 Drift review on a macOS update

When a `VENDORS` pin moves:

1. `rv xcode drift <component>` re-reads the project at the new tag and
   compares it with what the manifest records: source list, flags per key,
   header lists, link line, shell-phase hashes, target list.
2. The output is a per-component report: added and removed sources, changed
   settings with old and new values, new and changed shell phases.
3. CI fails if a pinned component has drift that its manifest does not
   account for. The update pull request carries the report in its description.
4. For option A the same command only reports shell-phase and target-list
   changes, since sources and settings are no longer copied.

The proof of concept already holds: a 25-line parser reproduced
`libsystem_pthread`'s 13 sources, matching `Manifests/libpthread/manifest.toml`.

## 6. The path

### macOS now

| Step | Work | Depends on |
|---|---|---|
| 1 | Lift ADR-50 for the items in the draft ADR | Owner |
| 2 | `rv` checks run over a `DSTROOT` | - |
| 3 | `rv xcode drift` in CI for the 26 projects | - |
| 4 | Build key and `OBJROOT`/`SYMROOT`/`DSTROOT` layout in `rv` | - |
| 5 | Three-pass order: `installhdrs`, `installapi` stubs, `install` | 4 |
| 6 | Run the trial | 8 GB free; a built SDK |
| 7 | If it passes: `rv xcode pif`, definition folders, engine in CI; move libSystem members first | 6 |
| 8 | If it fails: patch Swift Build and offer the patch upstream; the importer does not meet the requirement | 6 |
| 9 | Survey the manifests with no `.xcodeproj`: upstream Makefile, or first-party needing a project description | - |

Steps 2-5 are useful under every outcome.

### iOS and watchOS later

- Add an SDK definition per platform and run the same projects with that SDK
  ([multi-platform.md](multi-platform.md) section 6).
- arm64e and watchOS need Apple ld64 as the linker and one compiler-rt patch.
- No project is touched: the requirement of section 1 holds across platforms.
- Under option A this is mostly data. Under option B the importer's evaluator
  carries it. Under option C every manifest is rewritten. This difference is
  the strongest argument for A.

## 7. Open questions

1. Does Swift Build link a Mach-O dylib for `macosx` on a Linux host without
   source changes? Only the trial answers this.
2. Is `clang-installapi` close enough to Apple's `tapi` for `installapi`?
3. A permissive `dtrace -h` replacement: write one, or keep generated headers?
4. May a Swift toolchain be a host tool (ADR-15, ADR-17)? It would be pinned
   and never shipped, on the terms ADR-60 set for GNU make.
5. The SDK's canonical name: `macosx<version>` for Swift Build and clang, with
   `ravynos` kept as the display name?
6. Which arm64e position do we take: build it (needs ld64 everywhere) or stay
   arm64-only (ADR-19)?
7. Windows host: which permissive `sh` and utilities run Apple's shell
   phases there, and is running xnu's Makefiles on Windows a goal at all?
8. ravynOS self-hosting needs Swift on ravynOS: when is that planned?
9. Do the PIF writer and the verifier stay in the `rv` crate or become
   separate tools? And what describes first-party components that have no
   project file: hand-written PIFs or `Package.swift`?
8. How many cross-project dependencies do Apple's project files declare?
   If few, the workspace PIF needs an order from elsewhere (`[deps]`).
9. PIF fields that Xcode writes and the public document omits: how many matter
   for library targets?
