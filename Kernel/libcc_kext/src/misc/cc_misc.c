/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The ravynOS Authors */

/* The constant-time helpers the kernel calls through <corecrypto/cc.h>. */

#include <corecrypto/cc.h>
#include <stdio.h>
#include <stdlib.h>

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
    fprintf(stderr, "corecrypto: %s\n", msg ? msg : "internal error");
    abort();
}
