<!-- SPDX-License-Identifier: BSD-2-Clause -->
<!-- Copyright (c) 2026 The ravynOS Authors -->

# Kernel

The kernel layer (Docs/DESIGN.md 3.2): Apple's XNU, our corecrypto for it, and
our kexts.

| Path | What it is |
| --- | --- |
| `xnu/` | Apple's XNU at the tag pinned in `VENDORS` (`xnu-12377.121.6`), never edited (ADR-10). `VENDORS` also lists the files pruned from it: the Bison output of the two libkern grammars and Apple's corecrypto files. |
| `libcc_kext/` | Our corecrypto for the kernel (BSD-2-Clause), written against the contract XNU includes (ADR-63). `include/corecrypto/` takes the place of the pruned headers. `rv` builds it as a static library from `Manifests/libcc_kext/manifest.toml`. |
| `Extensions/` | Our IOKit drivers, as kexts. Nothing is there yet (`Extensions/README.md`). |
| `make.sh` | The xnu build runner (ADR-60, ADR-69). |

The component's metadata is in `Manifests/xnu/` (ADR-71): `manifest.toml`,
`PROVENANCE`, and `patches/`, the rvpatch series in the order `patches/series` gives.
The patches are applied to a build copy, never to `Kernel/xnu`.

## How the kernel is built

XNU is built by its own Makefiles, the way Apple builds it, not by a plan of ours
(ADR-60; the hand-made plan and rv's build hooks are retired, ADR-62 and ADR-72).
`rv` knows xnu as a declared, unbuilt component: its manifest lists no sources.

```
RV=<rv> Kernel/make.sh <x86_64|arm64> <run-dir> [make arguments...]
```

The runner:

- builds `iig` into `<run-dir>/bin` (`Tools/iig/build.sh`);
- runs `rv build xnu -t <arch>-ravynos --ninja-only` with `RV_BUILD_DIR=<run-dir>`,
  which copies `Kernel/xnu` to `<run-dir>/<arch>-ravynos/xnu/src` and applies the
  patch series there, and runs `rv sdk -t <arch>-ravynos`;
- runs GNU make in that copy with `KERNEL_CONFIGS=RELEASE`, objects under
  `<run-dir>/<arch>-ravynos/xnu/obj` and the log in
  `<run-dir>/<arch>-ravynos/make.log`. arm64 is configured for `VMAPPLE`.

The tools are the stage-1 ones: clang as `clang --target=<arch>-ravynos-macosx`,
`byacc`, `unifdef`, `mig`, `config`, and FreeBSD `sed` and the one true `awk` from
the build tools' `libexec/bsdutils`, which the runner puts first on `PATH` and
checks. `csh` comes from the host. `XCRUN` is `rv sdk -t <target>`, so the
makefiles' SDK and tool questions are answered from this tree. GNU make is a host
program for this build alone (ADR-60).

The last line the runner prints is the result:

```
xnu make <arch>: <n> units compiled, <n> failed, make exit <status>, log <path>
```

## State

Incomplete. The gates run the runner for both arches and require the number of
units compiled to be at least the floor in `Tools/ci/xnu-compile-floor.txt`
(ADR-69); the floor only rises. The kernel does not link and has not booted
(GAP-15 in `Docs/STATUS.md`, which lists what each arch still fails on). The three
`SETUP` tools that run only at link time are seeded as `false` by the runner.
