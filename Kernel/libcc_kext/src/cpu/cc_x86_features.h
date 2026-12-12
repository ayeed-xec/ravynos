/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The ravynOS Authors */

/*
 * x86 feature bits, read with CPUID inline.
 *
 * __builtin_cpu_supports would be shorter, but on GCC it reads __cpu_model,
 * which libgcc fills from a constructor (__cpu_indicator_init). A kernel runs
 * no constructors and links no libgcc, so the builtin links against symbols
 * XNU does not export. These helpers are the same leaf bits the builtin reads;
 * the AVX ones also ask XGETBV whether the OS enabled the state the code uses.
 *
 * Every helper is static inline and callers cache the answer: CPUID is not
 * cheap, and these run on dispatch paths.
 */
#ifndef CC_CPU_X86_FEATURES_H
#define CC_CPU_X86_FEATURES_H

#include <stdint.h>

#if defined(__x86_64__) || defined(__i386__)

static inline void cc_x86_cpuid(uint32_t leaf, uint32_t sub, uint32_t out[4])
{
    uint32_t a = leaf;
    uint32_t b = 0;
    uint32_t c = sub;
    uint32_t d = 0;

    __asm__ __volatile__("cpuid" : "+a"(a), "=b"(b), "+c"(c), "=d"(d));
    out[0] = a;
    out[1] = b;
    out[2] = c;
    out[3] = d;
}

static inline uint32_t cc_x86_max_leaf(void)
{
    uint32_t out[4];

    cc_x86_cpuid(0, 0, out);
    return out[0];
}

static inline int cc_x86_leaf1_bit(unsigned bit)
{
    uint32_t out[4];

    if (cc_x86_max_leaf() < 1) {
        return 0;
    }
    cc_x86_cpuid(1, 0, out);
    return (out[2] & (1u << bit)) != 0;
}

static inline int cc_x86_leaf7_bit(unsigned reg, unsigned bit)
{
    uint32_t out[4];

    if (cc_x86_max_leaf() < 7) {
        return 0;
    }
    cc_x86_cpuid(7, 0, out);
    return (out[reg] & (1u << bit)) != 0;
}

/* XCR0 bits 1:2 (SSE, AVX) and 5:7 (opmask, ZMM hi256, hi16 ZMM). */
static inline int cc_x86_os_avx(void)
{
    uint32_t lo = 0;
    uint32_t hi = 0;
    uint64_t xcr0;

    if (!cc_x86_leaf1_bit(27) || !cc_x86_leaf1_bit(28)) {
        return 0;
    }
    __asm__ __volatile__("xgetbv" : "=a"(lo), "=d"(hi) : "c"(0));
    xcr0 = ((uint64_t)hi << 32) | lo;
    return (xcr0 & 0x6) == 0x6;
}

static inline int cc_x86_os_avx512(void)
{
    uint32_t lo = 0;
    uint32_t hi = 0;
    uint64_t xcr0;

    if (!cc_x86_leaf1_bit(27) || !cc_x86_leaf1_bit(28)) {
        return 0;
    }
    __asm__ __volatile__("xgetbv" : "=a"(lo), "=d"(hi) : "c"(0));
    xcr0 = ((uint64_t)hi << 32) | lo;
    return (xcr0 & 0xe6) == 0xe6;
}

static inline int cc_x86_has_aes(void)
{
    return cc_x86_leaf1_bit(25);
}

static inline int cc_x86_has_pclmul(void)
{
    return cc_x86_leaf1_bit(1);
}

static inline int cc_x86_has_ssse3(void)
{
    return cc_x86_leaf1_bit(9);
}

static inline int cc_x86_has_sha(void)
{
    return cc_x86_leaf7_bit(1, 29);
}

static inline int cc_x86_has_avx2(void)
{
    return cc_x86_leaf7_bit(1, 5) && cc_x86_os_avx();
}

static inline int cc_x86_has_avx512f(void)
{
    return cc_x86_leaf7_bit(1, 16) && cc_x86_os_avx512();
}

static inline int cc_x86_has_avx512bw(void)
{
    return cc_x86_leaf7_bit(1, 30) && cc_x86_os_avx512();
}

static inline int cc_x86_has_avx512vl(void)
{
    return cc_x86_leaf7_bit(1, 31) && cc_x86_os_avx512();
}

static inline int cc_x86_has_vaes(void)
{
    return cc_x86_leaf7_bit(2, 9);
}

static inline int cc_x86_has_vpclmul(void)
{
    return cc_x86_leaf7_bit(2, 10) && cc_x86_os_avx();
}

#endif /* __x86_64__ || __i386__ */

#endif /* CC_CPU_X86_FEATURES_H */
