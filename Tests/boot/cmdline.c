// SPDX-License-Identifier: BSD-2-Clause
// Copyright (c) 2026 The ravynOS Authors
//
// Host-side tests for rv_cmdline_from_utf16(): the boot firmware hands the
// loader its arguments as UTF-16 in LoadOptions, and boot_args.CommandLine is a
// fixed ASCII buffer, so the conversion is proven here rather than only inside a
// QEMU smoke, where OVMF boots the image with no LoadOptions at all.
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "cmdline.h"

static int failures;

static void check(int ok, const char *what)
{
    if (!ok) {
        printf("not ok: %s\n", what);
        failures++;
    }
    else {
        printf("ok: %s\n", what);
    }
}

int main(void)
{
    char out[32];
    static const char fallback[] = "rvynos debug=0x14e";
    static const uint16_t args[] = {'r', 'v', 'p', 'r', 'o', 'b', 'e', '=', '1', 0};
    static const uint16_t spaced[] = {' ', ' ', 'a', '=', 'b', 0};
    static const uint16_t odd[] = {'a', 0x00e9, 'b', 0};
    static const uint16_t no_nul[] = {'x', 'y', 'z', 'w'};
    static const uint16_t empty[] = {0};

    check(rv_cmdline_from_utf16(0, 0, out, sizeof(out), fallback) == 0,
          "no LoadOptions uses the fallback");
    check(strcmp(out, fallback) == 0, "the fallback is the built-in line");
    check(rv_cmdline_from_utf16(args, sizeof(args), out, sizeof(out), fallback) == 1,
          "arguments in LoadOptions are used");
    check(strcmp(out, "rvprobe=1") == 0, "the arguments are copied as ASCII");
    check(rv_cmdline_from_utf16(spaced, sizeof(spaced), out, sizeof(out), fallback) == 1,
          "leading spaces are dropped");
    check(strcmp(out, "a=b") == 0, "the line starts at the first argument");
    check(rv_cmdline_from_utf16(odd, sizeof(odd), out, sizeof(out), fallback) == 1,
          "a non-ASCII character is not fatal");
    check(strcmp(out, "a b") == 0, "a non-ASCII character becomes a space");
    check(rv_cmdline_from_utf16(empty, sizeof(empty), out, sizeof(out), fallback) == 0,
          "a NUL-only LoadOptions uses the fallback");
    check(strcmp(out, fallback) == 0, "a NUL-only LoadOptions keeps the built-in line");
    check(rv_cmdline_from_utf16(no_nul, sizeof(no_nul), out, 3, fallback) == 1,
          "a line with no NUL still converts");
    check(strcmp(out, "xy") == 0, "the buffer is capped and stays terminated");
    check(rv_cmdline_from_utf16(args, sizeof(args), out, 6, fallback) == 1,
          "a short buffer is filled");
    check(strcmp(out, "rvpro") == 0, "a short buffer keeps cap - 1 characters");

    if (failures) {
        printf("cmdline tests: %d failed\n", failures);
        return 1;
    }
    printf("cmdline tests: 14 passed, 0 failed\n");
    return 0;
}
