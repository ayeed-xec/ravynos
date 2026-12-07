/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The ravynOS Authors */

/*
 * The memory primitives corecrypto calls, for both kinds of build.
 *
 * Apple's corecrypto calls memcpy/memset/memmove/memcmp directly and gets them
 * from libkern inside the kernel, where the toolchain supplies <string.h>. This
 * tree has no kernel libc header set yet, and a kernel static library has no
 * business depending on one: the four names map onto cc.h's compiler-builtin
 * macros, so the header set the kernel compiles against stays closed and libkern
 * still supplies the out-of-line memcpy a builtin lowers to when the size is
 * only known at run time.
 *
 * The mapping goes through cc.h's macros rather than a function named memcpy:
 * a function of that name would capture the very call the builtin lowers to and
 * recurse. The guards leave the names alone if the platform's <string.h> was
 * already included, and a source file that wants the libc version can include
 * it before this header.
 */

#ifndef _CORECRYPTO_CCMEM_H_
#define _CORECRYPTO_CCMEM_H_

#include <corecrypto/cc.h>

#if !defined(_STRING_H_) && !defined(_STRING_H) && !defined(__STRING_H__)

#define memcpy(dst, src, n) cc_memcpy((dst), (src), (n))
#define memmove(dst, src, n) cc_memmove((dst), (src), (n))
#define memset(dst, c, n) cc_memset((dst), (c), (n))
#define memcmp(a, b, n) cc_memcmp((a), (b), (n))

#endif /* no <string.h> seen */

#endif /* _CORECRYPTO_CCMEM_H_ */
