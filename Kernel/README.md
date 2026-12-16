<!-- SPDX-License-Identifier: BSD-2-Clause -->
<!-- Copyright (c) 2026 The ravynOS Authors -->

# Kernel

The `xnu` component (Docs/DESIGN.md 3.2). `Kernel/xnu` is Apple's tree at
the tag pinned in `VENDORS`, never edited; `Manifests/xnu/patches` is the rvpatch
series applied to the build copy (ADR-10). `Manifests/xnu/manifest.toml` names
`Tools/xnuhook` as the build hook.

State: incomplete (SYSTEM-DESIGN.md 2.4).

What `rv build xnu -t <target>` does today:

- copies `Kernel/xnu` to `build/<target>/xnu/src/` and applies
  `Manifests/xnu/patches/series` with rvpatch;
- builds `Tools/xnuhook` for `host`, runs it under the S01 hook contract and
  checks that it plans the same bytes twice;
- builds what the plan holds: the two libkern parsers, regenerated with byacc
  (ADR-17), in `build/<target>/xnu/parsers/`;
- exits 3 with `E-NOT-BUILT S05`, because the plan links no kernel.

What is missing, all S05 work for W1 (`Tools/xnuhook/README.md` lists the
plan steps):

- configure, `xnu-config`, the system-call generators and mig over the
  kernel `.defs`;
- compiling the kernel sources and installing its headers into the sysroot;
- the kernel link, which needs Apple `ld64` (`-kernel`, `-alias_list`), a
  stage-1 tool from W1 (S02);
- booting the result (S05, S09).
