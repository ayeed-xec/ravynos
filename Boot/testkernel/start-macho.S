// SPDX-License-Identifier: BSD-2-Clause
// Copyright (c) 2026 The ravynOS Authors
//
// Entry of the x86_64 Mach-O test kernel, in the state XNU's start.s is
// entered in (S04): 32-bit protected mode, paging off, %eax = boot_args.
// ld64.lld links the image at 0 and Boot/mkkernel moves it to RV_IMAGE_BASE,
// so a 32-bit absolute reference here holds the symbol's offset in the image,
// and RV_IMAGE_PA turns it into the physical address the loader copied it to.
	.set	RV_STACK_SIZE, 0x10000
	.set	RV_KERNEL_BASE, 0xffffff8000000000
	.set	RV_SEL_CODE64, 0x08
	.set	RV_SEL_DATA, 0x10

	.text
	.code32
	.globl	_start
_start:
	cli
	movl	%eax, %edi

	// Keep the state the loader entered in for kmain to check (S04: paging
	// off, EFER.LME, CR4.PAE and CR4.PCIDE clear, flat data selectors in
	// the loader's GDT); the code below changes all of it.
	movw	%ds, _rv_entry_ds + RV_IMAGE_PA
	movw	%es, _rv_entry_es + RV_IMAGE_PA
	movw	%fs, _rv_entry_fs + RV_IMAGE_PA
	movw	%gs, _rv_entry_gs + RV_IMAGE_PA
	movw	%ss, _rv_entry_ss + RV_IMAGE_PA
	sgdt	_rv_entry_gdtr + RV_IMAGE_PA
	movl	%cr0, %eax
	movl	%eax, _rv_entry_cr0 + RV_IMAGE_PA
	movl	%cr4, %eax
	movl	%eax, _rv_entry_cr4 + RV_IMAGE_PA
	movl	$0xc0000080, %ecx
	rdmsr
	movl	%eax, _rv_entry_efer + RV_IMAGE_PA

	movl	$(rv_gdt + RV_IMAGE_PA), %eax
	movl	%eax, rv_gdtr + 2 + RV_IMAGE_PA
	lgdt	rv_gdtr + RV_IMAGE_PA

	// The low 4 GiB, where the loader puts the kernel and boot_args, are
	// mapped twice: at 0 for the instructions that turn paging on and for
	// boot_args, and at RV_KERNEL_BASE, where the kernel runs.
	movl	$(rv_pdpt + RV_IMAGE_PA + 3), %eax
	movl	%eax, rv_pml4 + RV_IMAGE_PA
	movl	%eax, rv_pml4 + 511 * 8 + RV_IMAGE_PA
	movl	$(rv_pd + RV_IMAGE_PA + 3), %eax
	movl	$(rv_pdpt + RV_IMAGE_PA), %ebx
	movl	$4, %ecx
1:
	movl	%eax, (%ebx)
	addl	$0x1000, %eax
	addl	$8, %ebx
	loop	1b

	movl	$(rv_pml4 + RV_IMAGE_PA), %eax
	movl	%eax, %cr3

	movl	%cr4, %eax
	orl	$0x20, %eax
	movl	%eax, %cr4

	movl	$0xc0000080, %ecx
	rdmsr
	orl	$0x100, %eax
	wrmsr

	movl	%cr0, %eax
	orl	$0x80010000, %eax
	movl	%eax, %cr0

	ljmp	$RV_SEL_CODE64, $(.Lrv_long + RV_IMAGE_PA)

	.code64
.Lrv_long:
	// The upper halves of the registers are undefined after the mode switch.
	movl	%edi, %edi
	movl	$RV_SEL_DATA, %eax
	movl	%eax, %ds
	movl	%eax, %es
	movl	%eax, %ss
	leaq	.Lrv_high(%rip), %rax
	movabsq	$RV_KERNEL_BASE, %rcx
	addq	%rcx, %rax
	jmp	*%rax
.Lrv_high:
	leaq	rv_stack_top+RV_STACK_SIZE(%rip), %rsp
	call	_kmain
1:
	cli
	hlt
	jmp	1b

	.data
	.p2align 2
	.globl	_rv_entry_cr0
	.globl	_rv_entry_cr4
	.globl	_rv_entry_efer
	.private_extern	_rv_entry_cr0
	.private_extern	_rv_entry_cr4
	.private_extern	_rv_entry_efer
_rv_entry_cr0:
	.long	0
_rv_entry_cr4:
	.long	0
_rv_entry_efer:
	.long	0

	.globl	_rv_entry_ds
	.globl	_rv_entry_es
	.globl	_rv_entry_fs
	.globl	_rv_entry_gs
	.globl	_rv_entry_ss
	.globl	_rv_entry_gdtr
	.private_extern	_rv_entry_ds
	.private_extern	_rv_entry_es
	.private_extern	_rv_entry_fs
	.private_extern	_rv_entry_gs
	.private_extern	_rv_entry_ss
	.private_extern	_rv_entry_gdtr
_rv_entry_ds:
	.short	0
_rv_entry_es:
	.short	0
_rv_entry_fs:
	.short	0
_rv_entry_gs:
	.short	0
_rv_entry_ss:
	.short	0
	// sgdt in 32-bit mode stores a 16-bit limit and a 32-bit base.
_rv_entry_gdtr:
	.short	0
	.long	0

	.p2align 3
rv_gdt:
	.quad	0
	.quad	0x00af9b000000ffff
	.quad	0x00cf93000000ffff
rv_gdt_end:
rv_gdtr:
	.short	rv_gdt_end - rv_gdt - 1
	.quad	0

	.p2align 12
rv_pml4:
	.space	4096
rv_pdpt:
	.space	4096
rv_pd:
	i = 0
	.rept	4 * 512
	.quad	i * 0x200000 + 0x83
	i = i + 1
	.endr

	.zerofill __DATA,__stack,rv_stack_top,RV_STACK_SIZE,3
