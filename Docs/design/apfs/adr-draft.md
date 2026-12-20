<!-- SPDX-License-Identifier: BSD-2-Clause -->
<!-- Copyright (c) 2026 The ravynOS Authors -->

# Draft ADR for Docs/DECISIONS.md

Not yet in DECISIONS.md. It goes there with the next free number once the
owner accepts it.

### ADR-NNN — APFS is a from-scratch, clean-room C implementation from Apple's public reference

**Proposed (2026-12-20).** It supersedes the APFS paragraph of ADR-15
(Languages), which chose a Rust `no_std` crate, `apfs-core`.

ravynOS writes its own APFS in C. One freestanding core library,
`Kernel/libapfs`, holds the on-disk format, checksums, object map, B-trees,
space manager, checkpoints and transactions. It is linked into `apfs.kext`
(xnu VFS and IOKit, built with `Kernel/kext.sh`), into the user-space tools
(`newfs_apfs`, `fsck_apfs`, `apfs.util`, the `diskutil apfs` verbs), into the
image builder `mkapfs`, and in read-only form into the boot loader. All of it
is first-party BSD-2-Clause code. The design is in `Docs/design/apfs/`.

The parity target is that macOS 26.5 reads, writes and `fsck_apfs`-checks our
disks, and we do the same with theirs. Encryption tied to Apple hardware and
seals signed by Apple are outside the target (security.md).

Clean-room terms, which extend ADR-48:

- **Allowed sources:**
  - the Apple File System Reference and Apple's other published documentation;
  - WWDC sessions;
  - APSL sources from apple-oss-distributions;
  - academic and forensic papers;
  - permissively licensed code, read for design.
- **Black-box observation of a real Mac:** create images with Apple's tools,
  run them, and read the bytes they write with our own parsers.
- **GPL, LGPL or AGPL projects** (apfs-fuse, the Linux driver, libfsapfs):
  - read for design only, never copied;
  - every fact learned only from one is labelled `GPL-observed`;
  - such a fact is re-verified against the Reference or a black-box probe
    before it is implemented.
- **No disassembly or decompilation of Apple binaries**, and no leaked or
  internal material.

Why C rather than the Rust crate:

- The kext, the loader and the tools are all C, and xnu's VFS is a C interface.
- A Rust core would need a `no_std` build for three targets (kext, UEFI, user)
  and a C ABI wrapper on every call across that boundary, in the most
  performance-sensitive part of the kernel.
- Apple writes its file systems in C. `Kernel/libcc_kext` already shows the
  pattern of one freestanding C tree shared by kernel and user space.

The safety argument for Rust was about parsing untrusted structures. We meet
it instead with:

- untrusted-input rules in the core (architecture.md §2);
- continuous structure-aware fuzzing with sanitizers (test-plan.md).

*Rejected:*

- **The Rust `apfs-core` crate:** the reasons above.
- **Porting a GPL implementation:** ADR-48 forbids it.
- **Read-only support only:** it does not meet the parity target.
- **A user-space (FUSE-style) file system:** xnu has no FUSE, and root and
  boot need an in-kernel file system.
