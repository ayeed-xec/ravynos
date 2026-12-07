/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The ravynOS Authors */

/* The constant-time helpers the kernel calls through <corecrypto/cc.h>. */

#include <corecrypto/cc.h>
#include <corecrypto/ccglue.h>

#if defined(__STDC_HOSTED__) && __STDC_HOSTED__
/* Declared here rather than through <stdlib.h>, which a kernel target lacks. */
extern void abort(void) __attribute__((noreturn));
#endif

/*
 * cc_abort's message sink. Weak on purpose: a platform may define it, and a
 * build that does not link one still links the library.
 */
__attribute__((weak)) void cc_platform_log(const char *msg);

void cc_clear(size_t len, void *dst)
{
    volatile unsigned char *p = (volatile unsigned char *)dst;

    while (len--) {
        *p++ = 0;
    }
}

int cc_cmp_safe(size_t num, const void *s1, const void *s2)
{
    const volatile unsigned char *a = (const volatile unsigned char *)s1;
    const volatile unsigned char *b = (const volatile unsigned char *)s2;
    unsigned char diff = 0;

    for (size_t i = 0; i < num; i++) {
        diff |= (unsigned char)(a[i] ^ b[i]);
    }
    /* 1 when any byte differed, never a branch on the difference itself. */
    return (diff | (unsigned char)(0u - (unsigned int)diff)) >> 7 & 1u;
}

void cc_abort(const char *msg)
{
    /*
     * The message goes to a platform that defines this weak hook -- the kernel's
     * panic path can. A build without one drops it: a kernel library has no
     * stdio, and requiring a console to link would break every small suite.
     */
    if (cc_platform_log != NULL) {
        cc_platform_log(msg != NULL ? msg : "internal error");
    }
#if defined(__STDC_HOSTED__) && __STDC_HOSTED__
    abort();
#else
    __builtin_trap();
#endif
}
