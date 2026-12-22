/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The ravynOS Authors */

/*
 * The per-SoC CPU tunables that osfmk/arm64/start.s applies with
 * APPLY_TUNABLES (x12 = MIDR_EL1, two scratch registers). xnu publishes the
 * call site but not this file: on Apple boards it writes implementation
 * registers. RVVIRT is a generic ARMv8 CPU under QEMU, which has no such
 * registers and needs no workaround, so the macro is empty. Written from the
 * call site only (start.s), not from any Kernel Debug Kit.
 */

#if defined(ARM64_BOARD_CONFIG_RVVIRT)
.macro APPLY_TUNABLES midr, tmp1, tmp2
.endmacro
#else
#error "tunables.s is RVVIRT's: this board has no ravynOS tunables"
#endif
