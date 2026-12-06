/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The ravynOS Authors */

/*
 * The subset of corecrypto's <cc.h> the kernel uses: constant-time helpers and
 * the clearing primitive. Written from the kernel's own call sites, not from
 * Apple's header, which is under the Internal Use License Agreement.
 */

#ifndef _CORECRYPTO_CC_H_
#define _CORECRYPTO_CC_H_

#include <stddef.h>
#include <stdint.h>

#define CC_ALIGNED(x) __attribute__((aligned(x)))

/* Zeroes `len` bytes at `dst` in a way the compiler may not elide. */
void cc_clear(size_t len, void *dst);

/*
 * Compares `num` bytes without branching on their values. Returns 0 when the
 * buffers are equal and 1 when they differ: `bsd/netinet6/ah_input.c:323` reads
 * `cc_cmp_safe(siz, sumpos, cksum) != 0` as "the checksum is wrong", while
 * `bsd/net/necps.c:1939` reads `== 0` as "the tag matches".
 */
int cc_cmp_safe(size_t num, const void *s1, const void *s2);

/* Reports an internal inconsistency and stops: crypto never continues on it. */
void cc_abort(const char *msg) __attribute__((noreturn));

#endif /* _CORECRYPTO_CC_H_ */
