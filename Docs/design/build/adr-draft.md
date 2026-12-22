<!-- SPDX-License-Identifier: BSD-2-Clause -->
<!-- Copyright (c) 2026 The ravynOS Authors -->

# Native build ADR (draft)

A draft entry for `Docs/DECISIONS.md`. It is **not** accepted and is not in
that file. Number 132 is the next free one as of 2026-12-22: `darwin-clean`
ends at ADR-126, pull request 40 uses 127-130 and pull request 36 uses 131.
Renumber if another pull request lands first.

---

### ADR-132 — Every platform is built natively from upstream's own project files, with no restated builds

**Proposed (2026-12-22). Not accepted; needs the owner, and the trial of
`Docs/design/build/recommendation.md` section 4 for the second decision.**

- **Requirement (owner, 2026-12-22).** Native builds for all platforms,
  without hand work and without hand-written manifests: no person restates a project's sources, flags or script
  steps, for any platform, on any update.
- **Hosts (owner, 2026-12-22).** The build runs on Linux, FreeBSD, Windows
  and macOS, and on ravynOS itself. Host order and the host-neutral rules are
  in `recommendation.md` section 1a; Windows and ravynOS are not yet proven.
- **Decision 1 (no trial needed).** A build is keyed by component, SDK,
  architecture list and variant, and uses Apple's roots (`SRCROOT`, `OBJROOT`,
  `SYMROOT`, `DSTROOT`) and Apple's three passes: `installhdrs`, then
  `installapi` stubs, then `install` in `[deps]` order. `rv`'s Mach-O,
  dependency-honesty and export checks (S02, ADR-112, ADR-115, ADR-116) run
  over a `DSTROOT`, whichever engine produced it. `rv xcode drift` compares
  each pinned `.xcodeproj` and its xcconfigs with the component's manifest and
  fails CI on unexplained drift.
- **Decision 2 (after the trial passes).** A component that ships an
  `.xcodeproj` is built by Swift Build (swiftlang/swift-build, Apache-2.0)
  from a PIF that `rv xcode pif` writes from that project file, against our
  own platform, SDK and toolchain definition folders; a component whose
  upstream ships a Makefile is built by it, each one named as ADR-60 requires.
  Swift Build is the build system and `rv` is not: what survives of `rv` is
  the PIF writer, the verifier and an `xcrun` shim. There are no hand-written
  manifests at the end state: every fact a manifest holds comes from
  upstream's project files, from a generated file, or from a baseline the
  verifier records (`recommendation.md` section 1). A component's manifest
  builds it only until its native build passes the same checks, and is then
  deleted. iOS and watchOS are added as SDK definitions, with no change to
  any project.
- **Decision 3.** ADR-50's freeze of `Tools/rv` is lifted for exactly: the
  build key, the roots layout, the three-pass order, DSTROOT-based checks,
  `rv xcode pif` and `rv xcode drift`.
- **Host tools.** Swift Build and the Swift toolchain that compiles it are
  host programs only, pinned, never vendored into a product or an SDK, on the
  terms ADR-60 set for GNU make. Nothing from Xcode is used: no binary, no
  private spec, no SDK.
- **Not covered.** xnu (ADR-60), Rust crates, first-party components with no
  `.xcodeproj`, and targets that need closed tools (`actool`, `ibtool`).
- **Why.** Apple's project files are the specification of these builds: 26
  projects, about 750 targets, about 300 shell phases and about 130 xcconfigs.
  A manifest restates part of one by hand and drifts on every update; ADR-60
  records what that cost for xnu. Apple's engine is open and reads those files'
  settings model directly. iOS and watchOS are the same projects with another
  SDK, which a per-target manifest table cannot express without copying.
- **Trade-off.** A Swift toolchain becomes a host dependency. Building Mach-O
  for an Apple platform on a Linux host is not tested upstream, so we may
  carry patches. `xcodebuild -dumpPIF` is closed, so the PIF writer is ours to
  maintain against a format Apple can change.

*Rejected:* (1) an importer that generates full `rv` manifests: it
re-implements Xcode's setting evaluation and tool option tables by hand, so
it does not meet the requirement; if the trial fails, Swift Build is patched
instead.
(2) Hand-written manifests for all 750 targets across three platforms. (3)
darwinbuild: BSD-licensed but dead since 2021, ends at OS X 10.8 plists, and
calls closed `xcodebuild`. (4) Adopting Swift Build before the trial: its
Linux-host Mach-O path is unproven.
