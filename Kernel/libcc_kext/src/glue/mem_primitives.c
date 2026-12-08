/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The ravynOS Authors */

/*
 * The out-of-line forms of the four primitives <corecrypto/ccmem.h> lowers to.
 *
 * That header maps memcpy, memmove, memset and memcmp onto clang's builtins,
 * and a size the compiler cannot see at compile time is lowered to a call to the
 * function of that name. Inside the kernel libkern answers the call; a dylib
 * linked against libSystem would take it from libc. The user-space corecrypto
 * dylib (Foundation/libcorecrypto) has neither behind it and asks for this file
 * with -DCCGLUE_FREESTANDING, exactly as the kernel asks libkern for the same
 * four names.
 *
 * The wide copies are `__builtin_memcpy` of a constant size, which clang turns
 * into a load and a store rather than a call to the function being written.
 * -fno-builtin keeps the tail loop from being recognised as a copy idiom and
 * folded back into such a call.
 *
 * Nothing here applies to the kernel archive, where libkern's versions are the
 * ones the kernel links: defining them there would duplicate a symbol.
 */

#include <corecrypto/cc.h>

#if defined(CCGLUE_FREESTANDING)

void *memcpy(void *dst, const void *src, size_t n)
{
    unsigned char *d = (unsigned char *)dst;
    const unsigned char *s = (const unsigned char *)src;

    while (n >= sizeof(uint64_t)) {
        __builtin_memcpy(d, s, sizeof(uint64_t));
        d += sizeof(uint64_t);
        s += sizeof(uint64_t);
        n -= sizeof(uint64_t);
    }
    while (n != 0) {
        *d++ = *s++;
        n--;
    }
    return dst;
}

void *memmove(void *dst, const void *src, size_t n)
{
    unsigned char *d = (unsigned char *)dst;
    const unsigned char *s = (const unsigned char *)src;

    /* Backwards only where a forward copy would overwrite a byte still to be
     * read; the two pointers are compared as addresses, which is defined for
     * pointers into the same object and is the case this function is for. */
    if (d <= s) {
        while (n >= sizeof(uint64_t)) {
            __builtin_memcpy(d, s, sizeof(uint64_t));
            d += sizeof(uint64_t);
            s += sizeof(uint64_t);
            n -= sizeof(uint64_t);
        }
        while (n != 0) {
            *d++ = *s++;
            n--;
        }
    }
    else {
        while (n >= sizeof(uint64_t)) {
            n -= sizeof(uint64_t);
            __builtin_memcpy(d + n, s + n, sizeof(uint64_t));
        }
        while (n != 0) {
            n--;
            d[n] = s[n];
        }
    }
    return dst;
}

void *memset(void *dst, int c, size_t n)
{
    unsigned char *d = (unsigned char *)dst;
    uint64_t w = 0x0101010101010101ULL * (uint64_t)(unsigned char)c;

    while (n >= sizeof(uint64_t)) {
        __builtin_memcpy(d, &w, sizeof(uint64_t));
        d += sizeof(uint64_t);
        n -= sizeof(uint64_t);
    }
    while (n != 0) {
        *d++ = (unsigned char)c;
        n--;
    }
    return dst;
}

int memcmp(const void *a, const void *b, size_t n)
{
    const unsigned char *x = (const unsigned char *)a;
    const unsigned char *y = (const unsigned char *)b;

    while (n != 0) {
        if (*x != *y) {
            return (int)*x - (int)*y;
        }
        x++;
        y++;
        n--;
    }
    return 0;
}

#endif /* CCGLUE_FREESTANDING */
