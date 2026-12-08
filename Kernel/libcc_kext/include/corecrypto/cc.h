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

#define cc_pad_align(_size_) (((_size_) + CC_MAX_ALIGNMENT - 1) & ~(CC_MAX_ALIGNMENT - 1))

#define cc_ctx_n(_type_, _size_) ((_size_) + sizeof(_type_) - 1) / sizeof(_type_)

/* A context of `_size_` bytes declared as an array of `_type_`, named
 * `_name_`: the contract's macro, so a header that sizes a context here and
 * a translation unit that sizes it with the contract agree on the bytes. */
#ifndef cc_ctx_decl
#define cc_ctx_decl(_type_, _size_, _name_)                                                        \
    _type_ _name_##_array[cc_ctx_n(_type_, (_size_))];                                             \
    _type_ *_name_ = _name_##_array
#endif
#ifndef cc_ctx_decl_vla
#define cc_ctx_decl_vla(_type_, _size_, _name_) cc_ctx_decl(_type_, _size_, _name_)
#endif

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

/* cc_sized_by, cc_counted_by and cc_unsafe_forge_bidi_indexable are the
 * standard's annotations and come from <corecrypto/cc_config.h>, included
 * above. They are not restated here: `cc_priv.h` declares `uint8_t
 * cc_sized_by(8) *y`, one argument, so a second shape for the same name broke
 * every Apple header that annotates a length. */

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

/* cc_load32_be, cc_load64_be, cc_store32_be, cc_store64_be, cc_load_le and
 * cc_store_le are `cc_priv.h`'s: it declares them as static inline functions
 * whose value comes first. Restating them here as macros with the other
 * argument order made that header's own declarations expand into statements. */

#define cc_mul_overflow(a, b, r) __builtin_mul_overflow((a), (b), (r))
/* cc_memcpy, cc_memmove, cc_memset and cc_memcmp are `cc_priv.h`'s: it defines
 * them for the `_chk` builtins and the kernel's `random.h` includes it. Our
 * sources call memcpy and friends, which <corecrypto/ccmem.h> maps. */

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
