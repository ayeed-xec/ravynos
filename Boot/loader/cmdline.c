// SPDX-License-Identifier: BSD-2-Clause
// Copyright (c) 2026 The ravynOS Authors
#include "cmdline.h"

static int is_space(uint16_t c)
{
    return c == ' ' || c == '\t';
}

int rv_cmdline_from_utf16(const uint16_t *opts, uint64_t bytes, char *out, uint32_t cap,
                          const char *fallback)
{
    if (cap == 0)
        return 0;
    uint32_t n = opts ? (uint32_t)(bytes / sizeof(*opts)) : 0;
    uint32_t i = 0;
    while (i < n && is_space(opts[i]))
        i++;
    uint32_t k = 0;
    for (; k + 1 < cap && i < n && opts[i] != 0; k++, i++)
        out[k] = (opts[i] >= 0x20 && opts[i] < 0x7f) ? (char)opts[i] : ' ';
    out[k] = 0;
    if (k > 0)
        return 1;
    for (k = 0; k + 1 < cap && fallback[k] != 0; k++)
        out[k] = fallback[k];
    out[k] = 0;
    return 0;
}
