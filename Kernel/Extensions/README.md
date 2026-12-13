<!-- SPDX-License-Identifier: BSD-2-Clause -->
<!-- Copyright (c) 2026 The ravynOS Authors -->

# Kernel/Extensions

Our IOKit drivers, as kexts: the storage, network, GPU and input families each
export the IOKit classes its devices are matched by (DESIGN.md 3.2).

Nothing here yet, and nothing is created until a driver and the family it
belongs to are written together: a kext without the class it exports is a
hand-written surface with no behaviour behind it.

- The kernel itself is [../xnu/](../xnu/), pristine and pinned, and the local
  changes are a patch series in [../patches/](../patches/).
- The kext-side corecrypto replacement is
  [../libcc_kext/](../libcc_kext/), which an extension links against rather
  than calling a libc it cannot see.
- Tools that load and inspect kexts from user space are
  [../kext_tools/](../kext_tools/).
