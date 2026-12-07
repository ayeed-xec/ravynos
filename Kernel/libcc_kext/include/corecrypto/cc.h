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
#include <string.h>

/*
 * In a kernel or user-space build Apple's <cc_config.h> and <cc_impl.h> sit on
 * the include path and own the configuration and implementation kinds; take
 * their answers when they are there and fall back below when they are not, so
 * this header, and the library, also compile alone on the host.
 */
#if defined(__has_include)
#if __has_include(<corecrypto/cc_config.h>)
#include <corecrypto/cc_config.h>
#endif
#if __has_include(<corecrypto/cc_impl.h>)
#include <corecrypto/cc_impl.h>
#endif
#endif

#ifndef CC_ALIGNED
#define CC_ALIGNED(x) __attribute__((aligned(x)))
#endif

/* The remaining macros Apple's headers are written against (ccmode_impl.h,
 * ccdigest_impl.h, ccmode.h). Shapes follow the places XNU uses them: a
 * context of _alignment_ bytes, the mode-function name with no decoration,
 * a compile-time assert, and the ctx-depth arithmetic cc_ctx_decl needs. */
#define cc_concat_(a, b) a##b
#define cc_concat(a, b) cc_concat_(a, b)

#ifndef cc_assert
#define cc_assert(x) ((void)0)
#endif

#ifndef cc_static_assert
#define cc_static_assert(e, m) _Static_assert(e, m)
#endif

#ifndef CC_MAX_ALIGNMENT
#define CC_MAX_ALIGNMENT ((size_t)16)
#endif

#define cc_pad_align(_size_) ((_size_) + CC_MAX_ALIGNMENT - 1) & ~(CC_MAX_ALIGNMENT - 1)

#define cc_ctx_n(_type_, _size_) ((_size_) + sizeof(_type_) - 1) / sizeof(_type_)

#ifndef cc_aligned_struct
#define cc_aligned_struct(_alignment_)                                                             \
    typedef struct {                                                                               \
        uint8_t b[_alignment_];                                                                    \
    } CC_ALIGNED(_alignment_)
#endif

/* Apple's ptrauth builds sign these pointers; a kernel without ptrauth, and
 * the host, use the plain name. */
#ifndef CC_SPTR
#define CC_SPTR(_sn_, _n_) _n_
#endif

/* An enum whose constants keep the width of _type_: a name, then the constants.
 * XNU's register_crypto.h declares crypto_digest_alg_t this way. */
#ifndef __enum_decl
#define __enum_decl(_name, _type, ...)                                                             \
    typedef _type _name;                                                                           \
    enum __VA_ARGS__
#endif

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
