// SPDX-License-Identifier: BSD-2-Clause
// Copyright (c) 2026 The ravynOS Authors
//
// S04: enter the kernel at EL1 with the MMU and caches off, x0 = boot_args PA.
// The caller (Boot/loader/main.c, rv_arm64_flush) has already cleaned the data
// cache to the point of coherency over every loaded range and invalidated the
// I-cache, so nothing here touches memory.
	.text
	.globl	rv_macho_handoff
	.globl	rv_elf_handoff
rv_macho_handoff:
rv_elf_handoff:
	mov	x3, x0			// x3 = entry PA
	mov	x0, x1			// x0 = boot_args PA
	msr	daifset, #0xf

	// Firmware may run us at EL2; the kernel starts at EL1.
	mrs	x9, CurrentEL
	cmp	x9, #(2 << 2)
	b.ne	1f
	mrs	x10, hcr_el2
	orr	x10, x10, #(1 << 31)	// HCR_EL2.RW: EL1 is AArch64
	msr	hcr_el2, x10
	mov	x10, #0x3c5		// EL1h, DAIF masked
	msr	spsr_el2, x10
	adr	x10, 1f
	msr	elr_el2, x10
	eret
1:
	mrs	x10, sctlr_el1
	mov	x11, #0x1005		// M(0) | C(2) | I(12)
	bic	x10, x10, x11
	msr	sctlr_el1, x10
	isb
	br	x3
