<!-- SPDX-License-Identifier: BSD-2-Clause -->
<!-- Copyright (c) 2026 The ravynOS Authors -->

# Manifests

Everything ravynOS adds to a component, one folder per component, so that the
component's own folder stays the upstream project root (ADR-71).

- `manifest.toml`: the build recipe `rv` reads.
- `PROVENANCE`: upstream URL, tag, commit, licence and local changes.
- `patches/`: our changes, applied to a build copy.
- Any source of ours that belongs to the component (`mig`, `objc4`,
  `CoreFoundation`, `libSystem`).
