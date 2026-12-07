/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The ravynOS Authors */

/*
 * The platform surface Apple's libcc_kext used to supply inside the kernel:
 * the hardware random source, the CPU feature probes, the cleared allocator
 * and the console. See <corecrypto/ccglue.h> for the contract.
 *
 * Everything here is written so the same translation unit builds for the host
 * suites and for the kernel: the only host-specific parts are the CPU probes,
 * which are selected by the target architecture and report "not present"
 * rather than guessing on an architecture that does not have them.
 */

#include <corecrypto/ccglue.h>

#include <corecrypto/ccmem.h>

static void *(*glue_alloc)(size_t size);
static void (*glue_putc)(int c);

void cc_glue_set_allocator(void *(*alloc)(size_t size))
{
    glue_alloc = alloc;
}

void cc_glue_set_console(void (*putc_fn)(int c))
{
    glue_putc = putc_fn;
}

#if defined(__x86_64__) && (defined(__GNUC__) || defined(__clang__))

static bool rdrand64(uint64_t *out)
{
    unsigned char ok = 0;

    __asm__ __volatile__("rdrand %0; setc %1" : "=r"(*out), "=qm"(ok) : : "cc");
    return ok != 0;
}

static bool cpuid_hypervisor(void)
{
    uint32_t eax = 1, ebx = 0, ecx = 0, edx = 0;

    __asm__ __volatile__("cpuid" : "+a"(eax), "=b"(ebx), "=c"(ecx), "=d"(edx));
    return ((ecx >> 31) & 1u) != 0;
}

#elif defined(__aarch64__) && (defined(__GNUC__) || defined(__clang__))

static bool rdrand64(uint64_t *out)
{
    /* RNDR is optional on ARMv8.5; report "absent" rather than emulate it. */
    (void)out;
    return false;
}

static bool cpuid_hypervisor(void)
{
    return false;
}

#endif

bool cc_rdrand(uint64_t *rand)
{
#if defined(__x86_64__) || defined(__aarch64__)
    return rdrand64(rand);
#else
    (void)rand;
    return false;
#endif
}

void cc_rand_generate(void *out, size_t len)
{
    uint8_t *p = (uint8_t *)out;

    while (len != 0) {
        uint64_t v = 0;
        size_t n = len < sizeof v ? len : sizeof v;

        if (!cc_rdrand(&v)) {
            /* Fail closed: an empty fill would hand out predictable keys. */
            cc_abort("cc_rand_generate: no hardware random source");
        }
        memcpy(p, &v, n);
        cc_clear(sizeof v, &v);
        p += n;
        len -= n;
    }
}

const char *cc_current_arch(void)
{
#if defined(__x86_64__)
    return "x86_64";
#elif defined(__aarch64__)
    return "arm64";
#else
    return "unknown";
#endif
}

bool cc_is_vmm_present(void)
{
#if defined(__x86_64__) || defined(__aarch64__)
    return cpuid_hypervisor();
#else
    return false;
#endif
}

bool cc_dit_supported(void)
{
#if defined(__aarch64__) && (defined(__GNUC__) || defined(__clang__))
    uint64_t pfr0;

    __asm__ __volatile__("mrs %0, s3_3_c4_c2_5" : "=r"(pfr0));
    return ((pfr0 >> 24) & 0xfu) != 0;
#else
    return false;
#endif
}

void *cc_malloc_clear(size_t size)
{
    if (glue_alloc == NULL) {
        cc_abort("cc_malloc_clear: no allocator installed");
    }
    return glue_alloc(size);
}

void cc_print(const char *label, size_t count, const uint8_t *s)
{
    static const char hex[] = "0123456789abcdef";
    size_t i;

    if (glue_putc == NULL) {
        return;
    }
    while (*label != '\0') {
        glue_putc((unsigned char)*label++);
    }
    glue_putc(':');
    glue_putc(' ');
    for (i = 0; i < count; i++) {
        glue_putc((unsigned char)hex[s[i] >> 4]);
        glue_putc((unsigned char)hex[s[i] & 0xfu]);
    }
}

#if !defined(__STDC_HOSTED__) || !__STDC_HOSTED__
/*
 * cc_abort's message sink, for the freestanding kernel build. A hosted build
 * has stdio and no console to install, so it leaves the weak hook undefined.
 */
bool cc_glue_puts(const char *s)
{
    if (glue_putc == NULL || s == NULL) {
        return false;
    }
    while (*s != '\0') {
        glue_putc((unsigned char)*s++);
    }
    return true;
}

void cc_platform_log(const char *msg)
{
    (void)cc_glue_puts(msg);
}
#endif
