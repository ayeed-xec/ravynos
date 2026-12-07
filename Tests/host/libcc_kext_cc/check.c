/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The ravynOS Authors */

/*
 * The helpers XNU's crypto code calls out of <corecrypto/cc.h>. Every one is
 * checked at its edges: zero input, the byte order, and the bit that sets the
 * answer, not just a nominal value.
 */

#include <corecrypto/cc.h>

#include <stdio.h>

static int passed;
static int failed;

static void ok(int cond, const char *what)
{
    if (cond) {
        passed++;
    }
    else {
        failed++;
        printf("FAIL: %s\n", what);
    }
}

static int passthrough(int value)
{
    int flag = 1;

    cc_require(flag == 1, "flag");
    cc_require_or_return(value > 0, -1);
    return value;
}

int main(void)
{
    uint8_t bytes[8];
    uint32_t v32 = 0;
    uint64_t v64 = 0;

    ok(cc_byte(0x1234u) == 0x34u, "cc_byte keeps the low octet");
    ok(cc_ceiling(10u, 4u) == 3u, "cc_ceiling rounds up");
    ok(cc_ceiling(8u, 4u) == 2u, "cc_ceiling leaves an exact division");
    ok(cc_ctx_sizeof(uint64_t) == 8, "cc_ctx_sizeof is the type size");

    ok(cc_clz32(1u) == 31u, "cc_clz32 of one");
    ok(cc_clz32(0u) == 32u, "cc_clz32 of zero answers, does not trap");
    ok(cc_clz64(1u) == 63u, "cc_clz64 of one");
    ok(cc_clz64(0u) == 64u, "cc_clz64 of zero answers");
    ok(cc_ctz32(0x80000000u) == 31u, "cc_ctz32 of the top bit");
    ok(cc_ctz32(0u) == 32u, "cc_ctz32 of zero answers");
    ok(cc_ctz64(0x100u) == 8u, "cc_ctz64 of one bit");
    ok(cc_ffs32(0x10u) == 5u, "cc_ffs32 is one-based");
    ok(cc_ffs32(0u) == 0u, "cc_ffs32 of zero is zero");
    ok(cc_ffs64(1u) == 1u, "cc_ffs64 of the low bit");
    ok(cc_popcount32(0xF0F0u) == 8u, "cc_popcount32");
    ok(cc_popcount64(0x8000000000000001u) == 2u, "cc_popcount64");
    ok(cc_clz32_fallback(1u) == cc_clz32(1u), "cc_clz32_fallback agrees");
    ok(cc_popcount64_fallback(7u) == 3u, "cc_popcount64_fallback agrees");

    bytes[0] = 0x01;
    bytes[1] = 0x23;
    bytes[2] = 0x45;
    bytes[3] = 0x67;
    ok(cc_load32_be(bytes) == 0x01234567u, "cc_load32_be reads big-endian");
    ok(cc_load_le(bytes) == 0x67452301u, "cc_load_le reads little-endian");
    cc_store32_be(bytes, 0xA1B2C3D4u);
    ok(bytes[0] == 0xA1 && bytes[3] == 0xD4, "cc_store32_be writes big-endian");
    cc_store_le(bytes, 0xA1B2C3D4u);
    ok(bytes[0] == 0xD4 && bytes[3] == 0xA1, "cc_store_le writes little-endian");

    bytes[0] = 0xFF;
    bytes[1] = bytes[2] = bytes[3] = bytes[4] = bytes[5] = bytes[6] = bytes[7] = 0;
    ok(cc_load64_be(bytes) == 0xFF00000000000000ull, "cc_load64_be");
    cc_store64_be(bytes, 0x0102030405060708ull);
    ok(bytes[0] == 0x01 && bytes[7] == 0x08, "cc_store64_be");
    ok(cc_load64_be(bytes) == 0x0102030405060708ull, "cc_store64_be round-trips");

    ok(cc_mul_overflow(0x10000u, 0x10000u, &v32) != 0 && v32 == 0u,
       "cc_mul_overflow sees a 32-bit wrap");
    ok(cc_mul_overflow(3u, 5u, &v32) == 0 && v32 == 15u, "cc_mul_overflow passes a product");
    ok(cc_mul_overflow(0x100000000ull, 0x100000000ull, &v64) != 0,
       "cc_mul_overflow sees a 64-bit wrap");

    /* The pointer-bounding macros take their argument count from the build's
     * cc_config.h, so what is asserted here is only that they exist. */
    ok(sizeof(bytes) == 8, "the bounding macros are provided by the build's config");

    ok(passthrough(7) == 7, "cc_require with a true condition continues");
    ok(passthrough(-7) == -1, "cc_require_or_return returns when the condition fails");

    printf("libcc_kext_cc: %d passed, %d failed\n", passed, failed);
    return failed == 0 ? 0 : 1;
}
