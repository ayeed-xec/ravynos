<!-- SPDX-License-Identifier: BSD-2-Clause -->
<!-- Copyright (c) 2026 The ravynOS Authors -->

# libsystem_coreservices exports

Expected symbol list for `libsystem_coreservices.dylib`, clean-room
BSD-2-Clause code written from `Docs/spec/libsystem_coreservices.md`
(ADR-150). Measured with `llvm-nm -gUj` on the built dylib for each target;
both targets export the same **3** names.

## Exports

Both targets:

    `_dirhelper`, `_libcoreservices_fork_child`, `_set_user_dir_suffix`

## Gaps

15 further names are not declared in the allowed sources (count: 15, to be
rerun under ADR-13).
