/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The ravynOS Authors */

/*
 * The slice of corecrypto's bignum header the kernel's crypto headers use.
 * A `ccn_` vector is an array of `cc_unit` words, and `ccn_sizeof_size()`
 * rounds a byte count up to a whole number of such words.
 *
 * Only the sizing macro is live: `libkern/crypto/aes.h:45,47` and
 * `libkern/crypto/aesxts.h:43` bound fixed-size context buffers with it
 * (`libkern/crypto/des.h:38` includes this header but uses nothing from it).
 * The arithmetic functions of the contract's ccn interface have no caller in
 * the kernel sources libcc_kext serves, so they are not declared here.
 *
 * Written from those call sites; the wording and the rest of Apple's header
 * are under the Internal Use License Agreement and are not reproduced.
 */

#ifndef _CCK_CCN_H_
#define _CCK_CCN_H_

#include <stdint.h>

/*
 * The word width is the target's, which `cc_config.h` states as
 * `CCN_UNIT_SIZE` in the kernel build. When this header is used on its own
 * (the host compile checks) take it from the compiler instead.
 */
#ifndef CCN_UNIT_SIZE
#if defined(__LP64__) || (defined(__SIZEOF_POINTER__) && __SIZEOF_POINTER__ == 8)
#define CCN_UNIT_SIZE 8
#else
#define CCN_UNIT_SIZE 4
#endif
#endif

#if CCN_UNIT_SIZE == 8
typedef uint64_t cc_unit;
#elif CCN_UNIT_SIZE == 4
typedef uint32_t cc_unit;
#else
#error "CCN_UNIT_SIZE must be 4 or 8"
#endif

/*
 * Bytes needed to hold a `_size_`-byte value as whole `cc_unit` words: the
 * same rounding as the contract's `ccn_sizeof(ccn_nof_size(...))`. Callers
 * use the result to bound context buffers, so it must never round down.
 */
#define ccn_sizeof_size(_size_)                                                                    \
    ((((_size_) + sizeof(cc_unit) - 1) / sizeof(cc_unit)) * sizeof(cc_unit))

#endif /* _CCK_CCN_H_ */
