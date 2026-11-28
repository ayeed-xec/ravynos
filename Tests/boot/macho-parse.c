// SPDX-License-Identifier: BSD-2-Clause
// Copyright (c) 2026 The ravynOS Authors
//
// Host-side tests for rv_parse_macho(): the loader must refuse a Mach-O image
// whose header or segments it cannot load correctly (BUG-02, BUG-24), not
// accept it and hand the kernel a bad address. Each malformed image below is
// well-formed enough to pass every check the old parser had.
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "kernelimg.h"

#define BUF_SIZE 8192

static uint8_t buf[BUF_SIZE];

static void put32(size_t off, uint32_t v)
{
    buf[off + 0] = (uint8_t)(v & 0xff);
    buf[off + 1] = (uint8_t)((v >> 8) & 0xff);
    buf[off + 2] = (uint8_t)((v >> 16) & 0xff);
    buf[off + 3] = (uint8_t)((v >> 24) & 0xff);
}

static void put64(size_t off, uint64_t v)
{
    put32(off, (uint32_t)(v & 0xffffffffu));
    put32(off + 4, (uint32_t)(v >> 32));
}

static void put_name(size_t off, const char *name)
{
    memset(buf + off, 0, 16);
    memcpy(buf + off, name, strlen(name));
}

// build() lays out a 64-bit little-endian Mach-O executable: seg_count
// __TEXT-shaped segments, then LC_MAIN. Every segment carries the same vmsize
// and filesize so a case can bend one field and leave the rest valid.
static void build(uint32_t filetype, uint32_t seg_count, uint64_t vmsize, uint64_t filesize)
{
    const size_t hdr = 32;
    const size_t seg_cmd = 72;
    const size_t main_cmd = 24;
    size_t off;

    memset(buf, 0, sizeof(buf));
    put32(0, 0xfeedfacfu);
    put32(4, RV_MACHO_CPU_HOST);
    put32(8, 3);
    put32(12, filetype);
    put32(16, seg_count + 1);
    put32(20, (uint32_t)(seg_count * seg_cmd + main_cmd));
    put32(24, 0);
    put32(28, 0);

    off = hdr;
    for (uint32_t i = 0; i < seg_count; i++) {
        put32(off + 0, 0x19);
        put32(off + 4, (uint32_t)seg_cmd);
        put_name(off + 8, "__TEXT");
        put64(off + 24, 0xffffff8000000000ull + (uint64_t)i * 0x1000ull);
        put64(off + 32, vmsize);
        put64(off + 40, 0);
        put64(off + 48, filesize);
        put32(off + 56, 7);
        put32(off + 60, 5);
        put32(off + 64, 0);
        put32(off + 68, 0);
        off += seg_cmd;
    }

    put32(off + 0, 0x80000028u);
    put32(off + 4, (uint32_t)main_cmd);
    put64(off + 8, 0);
    put64(off + 16, 0);
}

static int passed;
static int failed;

static void check(int cond, const char *name)
{
    if (cond) {
        passed++;
        printf("ok: %s\n", name);
    }
    else {
        failed++;
        printf("FAIL: %s\n", name);
    }
}

int main(void)
{
    struct rv_kernel_image image;

    // The control: one segment and LC_MAIN, which the parser must accept and
    // turn into the physical range the loader maps.
    build(RV_MACHO_FILETYPE_EXEC, 1, 0x1000, 0x1000);
    memset(&image, 0, sizeof(image));
    check(rv_parse_macho(buf, sizeof(buf), &image) == 0, "a valid Mach-O is accepted");
    check(image.segment_count == 1 && image.entry_paddr == 0 && image.base_paddr == 0 &&
              image.end_paddr == 0x1000,
          "the valid image maps one segment and enters at its base");

    // MH_OBJECT is not something a boot loader can read in place.
    build(1, 1, 0x1000, 0x1000);
    check(rv_parse_macho(buf, sizeof(buf), &image) < 0, "a non-executable filetype is refused");

    // filesize > vmsize: the segment would claim bytes outside its mapping.
    build(RV_MACHO_FILETYPE_EXEC, 1, 0x1000, 0x2000);
    check(rv_parse_macho(buf, sizeof(buf), &image) < 0,
          "a segment larger on disk than in memory is refused");

    // One segment past the fixed table must be refused, not written past it.
    build(RV_MACHO_FILETYPE_EXEC, RV_MAX_SEGMENTS + 1, 0x1000, 0);
    check(rv_parse_macho(buf, sizeof(buf), &image) < 0, "a 33rd segment is refused");

    // A truncated command area: sizeofcmds would run past the buffer.
    build(RV_MACHO_FILETYPE_EXEC, 1, 0x1000, 0x1000);
    put32(20, 0xffffu);
    check(rv_parse_macho(buf, sizeof(buf), &image) < 0, "a sizeofcmds past the end is refused");

    printf("macho parse tests: %d passed, %d failed\n", passed, failed);
    return failed == 0 ? 0 : 1;
}
