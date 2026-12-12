/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The ravynOS Authors */

/*
 * Fill the architecture feature word once, from the probe that matches the
 * target this translation unit was compiled for. See src/cpu/cc_cpu.h.
 *
 * The seam is idempotent and lock-free, the same pattern as ccaes_impl(): a
 * racing thread computes the same word and writes the same pointer.
 */

#include "cc_cpu.h"

#if defined(__linux__) && !defined(__KERNEL__)
#include <stdlib.h>
#endif

#if defined(__aarch64__) && defined(__linux__) && !defined(__KERNEL__)
#include <sys/auxv.h>
#endif

#if defined(__riscv) && __riscv_xlen == 64 && defined(__linux__) && !defined(__KERNEL__)
#if defined(__has_include)
#if __has_include(<sys/hwprobe.h>)
#define CC_CPU_HAVE_HWPROBE 1
#include <sys/hwprobe.h>
#endif
#endif
#endif

#if defined(__x86_64__) || defined(__i386__)
static uint32_t probe_x86(void)
{
    uint32_t have = 0;

    __builtin_cpu_init();
    if (__builtin_cpu_supports("aes")) {
        have |= CC_CPU_AES;
    }
    if (__builtin_cpu_supports("pclmul")) {
        have |= CC_CPU_CLMUL;
    }
    if (__builtin_cpu_supports("sha")) {
        have |= CC_CPU_SHA_NI;
    }
    if (__builtin_cpu_supports("avx2")) {
        have |= CC_CPU_AVX2;
    }
    if (__builtin_cpu_supports("vaes") && __builtin_cpu_supports("avx512f") &&
        __builtin_cpu_supports("avx512bw") && __builtin_cpu_supports("avx512vl")) {
        have |= CC_CPU_VAES;
    }
    if (__builtin_cpu_supports("vpclmulqdq")) {
        have |= CC_CPU_VPCLMUL;
    }
    return have;
}
#endif

#if defined(__aarch64__)
static uint32_t probe_arm64(void)
{
    uint32_t have = 0;

#if defined(__linux__) && !defined(__KERNEL__)
    unsigned long hwcap = getauxval(AT_HWCAP);

#ifdef HWCAP_AES
    if ((hwcap & HWCAP_AES) != 0) {
        have |= CC_CPU_ARM_AES;
    }
#endif
#ifdef HWCAP_PMULL
    if ((hwcap & HWCAP_PMULL) != 0) {
        have |= CC_CPU_ARM_PMULL;
    }
#endif
#ifdef HWCAP_SHA2
    if ((hwcap & HWCAP_SHA2) != 0) {
        have |= CC_CPU_ARM_SHA2;
    }
#endif
#ifdef HWCAP_SHA1
    if ((hwcap & HWCAP_SHA1) != 0) {
        have |= CC_CPU_ARM_SHA1;
    }
#endif
#ifdef HWCAP_SHA3
    if ((hwcap & HWCAP_SHA3) != 0) {
        have |= CC_CPU_ARM_SHA3;
    }
#endif
#ifdef HWCAP_ASIMD
    if ((hwcap & HWCAP_ASIMD) != 0) {
        have |= CC_CPU_ARM_NEON;
    }
#endif
#elif (defined(__KERNEL__) || (defined(__STDC_HOSTED__) && !__STDC_HOSTED__))
    /*
     * Kernel or freestanding build: read the ID registers directly. EL0 on a
     * hosted non-Linux target may not, so that case reports nothing instead.
     */
    uint64_t isar0;
    uint64_t pfr0;
    uint64_t aes;

    __asm__ __volatile__("mrs %0, s3_0_c0_c6_0" : "=r"(isar0));
    __asm__ __volatile__("mrs %0, s3_0_c0_c4_0" : "=r"(pfr0));

    aes = (isar0 >> 4) & 0xfu;
    if (aes != 0) {
        have |= CC_CPU_ARM_AES;
    }
    if (aes >= 2) {
        have |= CC_CPU_ARM_PMULL;
    }
    if (((isar0 >> 12) & 0xfu) != 0) {
        have |= CC_CPU_ARM_SHA2;
    }
    if (((isar0 >> 8) & 0xfu) != 0) {
        have |= CC_CPU_ARM_SHA1;
    }
    if (((isar0 >> 16) & 0xfu) != 0) {
        have |= CC_CPU_ARM_SHA3;
    }
    if (((pfr0 >> 20) & 0xfu) != 0xfu) {
        have |= CC_CPU_ARM_NEON;
    }
#endif

    return have;
}
#endif

#if defined(__riscv) && __riscv_xlen == 64
static uint32_t probe_riscv64(void)
{
    uint32_t have = 0;
    int probed = 0;

#if defined(CC_CPU_HAVE_HWPROBE)
    struct riscv_hwprobe pair;

    pair.key = RISCV_HWPROBE_KEY_IMA_EXT_0;
    pair.value = 0;
    probed = __riscv_hwprobe(&pair, 1, 0, NULL, 0) == 0 && pair.key == RISCV_HWPROBE_KEY_IMA_EXT_0;
    if (probed) {
        if ((pair.value & RISCV_HWPROBE_IMA_V) != 0) {
            have |= CC_CPU_RV_V;
        }
        if ((pair.value & RISCV_HWPROBE_EXT_ZKNH) != 0) {
            have |= CC_CPU_RV_ZKNH;
        }
        if ((pair.value &
             (RISCV_HWPROBE_EXT_ZKND | RISCV_HWPROBE_EXT_ZKNE | RISCV_HWPROBE_EXT_ZKNH)) ==
            (RISCV_HWPROBE_EXT_ZKND | RISCV_HWPROBE_EXT_ZKNE | RISCV_HWPROBE_EXT_ZKNH)) {
            have |= CC_CPU_RV_ZKN;
        }
    }
#endif

    if (!probed) {
        /*
         * No riscv_hwprobe, or a kernel that predates it: fall back to what the
         * compiler was told to target, the best answer available at runtime.
         */
#if defined(__riscv_vector) || defined(__riscv_v)
        have |= CC_CPU_RV_V;
#endif
#if defined(__riscv_zknh)
        have |= CC_CPU_RV_ZKNH;
#endif
#if defined(__riscv_zknd) && defined(__riscv_zkne) && defined(__riscv_zknh)
        have |= CC_CPU_RV_ZKN;
#endif
#if defined(__riscv_zvbc)
        have |= CC_CPU_RV_ZVBC;
#endif
    }

    return have;
}
#endif

static uint32_t probe_arch(void)
{
#if defined(__x86_64__) || defined(__i386__)
    return probe_x86();
#elif defined(__aarch64__)
    return probe_arm64();
#elif defined(__riscv) && __riscv_xlen == 64
    return probe_riscv64();
#else
    return 0;
#endif
}

const struct cc_cpu *cc_cpu_features(void)
{
    static const struct cc_cpu *selected;
    static struct cc_cpu features;

    if (selected == 0) {
        uint32_t have = probe_arch();

#if defined(__linux__) && !defined(__KERNEL__)
        /*
         * Hosted-only escape hatch: CC_NO_ACCEL=1 forces the scalar oracles so
         * an accelerator disagreement can be bisected at runtime.
         */
        const char *force = getenv("CC_NO_ACCEL");

        if (force != NULL && force[0] != '\0' && !(force[0] == '0' && force[1] == '\0')) {
            have = 0;
        }
#endif

        features.have = have;
        selected = &features;
    }
    return selected;
}

bool cc_cpu_has(uint32_t feature)
{
    return (cc_cpu_features()->have & feature) != 0;
}
