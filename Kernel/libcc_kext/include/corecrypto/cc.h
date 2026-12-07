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

/*
 * The helpers XNU's own crypto code calls from this header. Apple's cc.h is
 * replaced by this file, so every name the kernel uses has to exist here; the
 * shapes are the ones the call sites rely on. A zero input to clz/ctz/ffs is
 * defined (the width, or zero for ffs), because a helper that traps is worse
 * than one that answers.
 */
#define cc_byte(x) ((uint8_t)(x))
#define cc_ceiling(a, b) (((a) + (b) - 1) / (b))
#define cc_ctx_sizeof(type) (sizeof(type))

#ifndef cc_counted_by
#define cc_counted_by(p, n) ((p))
#endif
#ifndef cc_sized_by
#define cc_sized_by(p, n) ((p))
#endif
#ifndef cc_sized_by_or_null
#define cc_sized_by_or_null(p, n) ((p) == NULL ? NULL : cc_sized_by(p, n))
#endif
#ifndef cc_unsafe_forge_bidi_indexable
#define cc_unsafe_forge_bidi_indexable(p, n) ((p))
#endif

#define cc_clz32(x) ((unsigned)((x) == 0u ? 32u : (unsigned)__builtin_clz((unsigned)(x))))
#define cc_clz64(x)                                                                                \
    ((unsigned)((x) == 0u ? 64u : (unsigned)__builtin_clzll((unsigned long long)(x))))
#define cc_ctz32(x) ((unsigned)((x) == 0u ? 32u : (unsigned)__builtin_ctz((unsigned)(x))))
#define cc_ctz64(x)                                                                                \
    ((unsigned)((x) == 0u ? 64u : (unsigned)__builtin_ctzll((unsigned long long)(x))))
#define cc_ffs32(x) ((unsigned)((x) == 0u ? 0u : (unsigned)__builtin_ffs((int)(x))))
#define cc_ffs64(x) ((unsigned)((x) == 0u ? 0u : (unsigned)__builtin_ffsll((long long)(x))))
#define cc_popcount32(x) ((unsigned)__builtin_popcount((unsigned)(x)))
#define cc_popcount64(x) ((unsigned)__builtin_popcountll((unsigned long long)(x)))

#define cc_clz32_fallback(x) cc_clz32(x)
#define cc_clz64_fallback(x) cc_clz64(x)
#define cc_ctz32_fallback(x) cc_ctz32(x)
#define cc_ctz64_fallback(x) cc_ctz64(x)
#define cc_ffs32_fallback(x) cc_ffs32(x)
#define cc_ffs64_fallback(x) cc_ffs64(x)
#define cc_popcount32_fallback(x) cc_popcount32(x)
#define cc_popcount64_fallback(x) cc_popcount64(x)

#define cc_load32_be(p)                                                                            \
    ((uint32_t)(((uint32_t)((const uint8_t *)(p))[0] << 24) |                                      \
                ((uint32_t)((const uint8_t *)(p))[1] << 16) |                                      \
                ((uint32_t)((const uint8_t *)(p))[2] << 8) | (uint32_t)((const uint8_t *)(p))[3]))
#define cc_load64_be(p)                                                                            \
    (((uint64_t)cc_load32_be(p) << 32) | (uint64_t)cc_load32_be((const uint8_t *)(p) + 4))
#define cc_store32_be(p, v)                                                                        \
    do {                                                                                           \
        uint32_t _cc_v32 = (v);                                                                    \
        ((uint8_t *)(p))[0] = (uint8_t)(_cc_v32 >> 24);                                            \
        ((uint8_t *)(p))[1] = (uint8_t)(_cc_v32 >> 16);                                            \
        ((uint8_t *)(p))[2] = (uint8_t)(_cc_v32 >> 8);                                             \
        ((uint8_t *)(p))[3] = (uint8_t)_cc_v32;                                                    \
    } while (0)
#define cc_store64_be(p, v)                                                                        \
    do {                                                                                           \
        uint64_t _cc_v64 = (v);                                                                    \
        cc_store32_be((uint8_t *)(p), (uint32_t)(_cc_v64 >> 32));                                  \
        cc_store32_be((uint8_t *)(p) + 4, (uint32_t)_cc_v64);                                      \
    } while (0)
#define cc_load_le(p)                                                                              \
    ((uint32_t)((uint32_t)((const uint8_t *)(p))[0] | ((uint32_t)((const uint8_t *)(p))[1] << 8) | \
                ((uint32_t)((const uint8_t *)(p))[2] << 16) |                                      \
                ((uint32_t)((const uint8_t *)(p))[3] << 24)))
#define cc_store_le(p, v)                                                                          \
    do {                                                                                           \
        uint32_t _cc_vle = (v);                                                                    \
        ((uint8_t *)(p))[0] = (uint8_t)_cc_vle;                                                    \
        ((uint8_t *)(p))[1] = (uint8_t)(_cc_vle >> 8);                                             \
        ((uint8_t *)(p))[2] = (uint8_t)(_cc_vle >> 16);                                            \
        ((uint8_t *)(p))[3] = (uint8_t)(_cc_vle >> 24);                                            \
    } while (0)

#define cc_mul_overflow(a, b, r) __builtin_mul_overflow((a), (b), (r))
/* Builtins, not <string.h>: the kernel target has no libc header search. */
#define cc_memcpy(dst, src, n) __builtin_memcpy((dst), (src), (n))
#define cc_memmove(dst, src, n) __builtin_memmove((dst), (src), (n))
#define cc_memset(dst, c, n) __builtin_memset((dst), (c), (n))
#define cc_memcmp(a, b, n) __builtin_memcmp((a), (b), (n))

/* The same contract as cc_assert, with a message and an explicit stop. */
#ifndef cc_require
#define cc_require(cond, msg)                                                                      \
    do {                                                                                           \
        if (!(cond))                                                                               \
            cc_abort(msg);                                                                         \
    } while (0)
#endif
#define cc_require_action(cond, msg, action)                                                       \
    do {                                                                                           \
        if (!(cond)) {                                                                             \
            action;                                                                                \
            cc_abort(msg);                                                                         \
        }                                                                                          \
    } while (0)
#define cc_require_or_return(cond, ret)                                                            \
    do {                                                                                           \
        if (!(cond))                                                                               \
            return (ret);                                                                          \
    } while (0)

#endif /* _CORECRYPTO_CC_H_ */
