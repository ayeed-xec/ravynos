/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The ravynOS Authors */

/*
 * The T0 program's entry and syscalls. A static Mach-O has no libSystem, so
 * _start takes the stack the kernel built (argc, argv, envp, apple) and the two
 * traps T0 needs are spelled out per architecture: Darwin numbers a trap by
 * putting the syscall number and its class in the register the kernel reads.
 */

#if defined(__x86_64__)

	.globl _start
_start:
	movq	%rsp, %rdi
	andq	$-16, %rsp
	call	_t0_main
	movq	%rax, %rdi
	movl	$0x2000001, %eax
	syscall
	hlt

	.globl _t0_write
_t0_write:
	movl	$0x2000004, %eax
	syscall
	ret

#elif defined(__arm64__)

	.globl _start
_start:
	mov	x0, sp
	bl	_t0_main
	mov	x16, #1
	svc	#0x80
	brk	#0

	.globl _t0_write
_t0_write:
	mov	x16, #4
	svc	#0x80
	ret

#endif
