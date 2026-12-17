// SPDX-License-Identifier: BSD-2-Clause
// Copyright (c) 2026 The ravynOS Authors
	.set	RV_SEL_CODE32, 0x10
	.set	RV_SEL_DATA, 0x18
	.set	RV_CR0_PG, 0x80000000
	.set	RV_CR4_PAE, 0x00000020
	.set	RV_CR4_LA57, 0x00001000
	.set	RV_CR4_PCIDE, 0x00020000
	.set	RV_MSR_EFER, 0xc0000080
	.set	RV_EFER_LME, 0x00000100

	.text
	.globl	rv_elf_handoff
rv_elf_handoff:
	movq	%rcx, %rax
	movq	%rdx, %rdi
	jmp	*%rax

// rv_handoff32(entry, boot_args, base, moves) enters the kernel the way XNU
// expects (S04, osfmk/x86_64/start.s): 32-bit protected mode, paging off, flat
// segments, %eax = boot_args. The loader copies [rv_handoff32,
// rv_handoff32_end) to a page below 4 GB and calls the copy with that page's
// address as base. Every address here is base plus an assemble-time offset,
// so the code holds no absolute relocation and the loader image itself may sit
// above 4 GB (BUG-13).
//
// moves is a list of 16-byte records {dst, src, length, zero}, ended by a
// record of length 0, all addresses below 4 GB: the kernel image and the
// loader's hand-off data are put in place here, once paging is off, because
// the firmware may keep boot-services memory at the kernel's address until
// ExitBootServices, and its page tables, stack and descriptor tables may be
// part of that memory. From the first move on, nothing the firmware set up is
// used: no stack, no page table, and only this page's own descriptor table.
// The loader guarantees that no source, this page and the list itself lie
// outside every destination, so a move never overwrites one still to be read.
	.globl	rv_handoff32
	.globl	rv_handoff32_end
	.p2align 4
rv_handoff32:
	cli
	movl	%ecx, %ebp
	movl	%edx, %ebx
	movl	%r9d, %edx

	subq	$16, %rsp
	leaq	(.Lrv_gdt - rv_handoff32)(%r8), %rax
	movw	$(.Lrv_gdt_end - .Lrv_gdt - 1), (%rsp)
	movq	%rax, 2(%rsp)
	lgdt	(%rsp)

	leaq	(.Lrv_compat - rv_handoff32)(%r8), %rax
	pushq	$RV_SEL_CODE32
	pushq	%rax
	lretq

	.code32
.Lrv_compat:
	// Leaving IA-32e mode (Intel SDM vol. 3, "Switching Out of IA-32e
	// Mode Operation") from compatibility mode on an identity-mapped page:
	// paging off first, then EFER.LME, then CR4.PAE. Clearing CR0.PG faults
	// while CR4.PCIDE is set, and CR4.LA57 can only change outside IA-32e
	// mode and would otherwise survive into the kernel's own long-mode switch.
	movl	%cr4, %eax
	andl	$~RV_CR4_PCIDE, %eax
	movl	%eax, %cr4
	movl	%cr0, %eax
	andl	$~RV_CR0_PG, %eax
	movl	%eax, %cr0
	jmp	1f
1:
	// %ecx and %edx are rdmsr/wrmsr operands; the move list waits in %esi.
	movl	%edx, %esi
	movl	$RV_MSR_EFER, %ecx
	rdmsr
	andl	$~RV_EFER_LME, %eax
	wrmsr
	movl	%esi, %edx
	movl	%cr4, %eax
	andl	$~(RV_CR4_PAE | RV_CR4_LA57), %eax
	movl	%eax, %cr4

	movl	$RV_SEL_DATA, %eax
	movl	%eax, %ds
	movl	%eax, %es
	movl	%eax, %fs
	movl	%eax, %gs
	movl	%eax, %ss

	cld
.Lrv_move:
	movl	8(%edx), %ecx
	testl	%ecx, %ecx
	jz	.Lrv_enter
	movl	(%edx), %edi
	cmpl	$0, 12(%edx)
	jne	.Lrv_zero
	movl	4(%edx), %esi
	rep movsb
	addl	$16, %edx
	jmp	.Lrv_move
.Lrv_zero:
	xorl	%eax, %eax
	rep stosb
	addl	$16, %edx
	jmp	.Lrv_move

.Lrv_enter:
	movl	%ebx, %eax
	jmp	*%ebp

	.p2align 3
.Lrv_gdt:
	.quad	0
	.quad	0x00af9b000000ffff
	.quad	0x00cf9b000000ffff
	.quad	0x00cf93000000ffff
.Lrv_gdt_end:
rv_handoff32_end:

