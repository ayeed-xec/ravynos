// SPDX-License-Identifier: BSD-2-Clause
// Copyright (c) 2026 The ravynOS Authors
//
// Host-side tests for rv_parse_elf(): every offset and size in the image is
// attacker-shaped input to a loader that copies with no MMU between it and
// firmware memory, so an image whose ranges wrap, overlap or leave what
// boot_args can describe must be refused before rv_alloc_copy() runs.
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "kernelimg.h"

#define IMAGE_SIZE 8192
#define PHDR_OFF 64u
#define PHDR_SIZE 56u
#define PT_LOAD 1u
#define EM_X86_64 62u

// The image starts one program header into the buffer, so a phoff that wraps
// to just before the image still points at memory the test owns.
static uint8_t mem[PHDR_SIZE + IMAGE_SIZE];
static uint8_t *const img = mem + PHDR_SIZE;

static void put16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)(v & 0xff);
    p[1] = (uint8_t)(v >> 8);
}

static void put32(uint8_t *p, uint32_t v)
{
    put16(p, (uint16_t)(v & 0xffffu));
    put16(p + 2, (uint16_t)(v >> 16));
}

static void put64(uint8_t *p, uint64_t v)
{
    put32(p, (uint32_t)(v & 0xffffffffu));
    put32(p + 4, (uint32_t)(v >> 32));
}

// build() lays out an x86_64 ELF64 executable whose program headers follow the
// ELF header, phnum of them, initially zero; load() fills one as PT_LOAD.
static void build(uint16_t phnum, uint64_t entry)
{
    memset(mem, 0, sizeof(mem));
    img[0] = 0x7f;
    img[1] = 'E';
    img[2] = 'L';
    img[3] = 'F';
    img[4] = 2;
    img[5] = 1;
    img[6] = 1;
    put16(img + 16, 2);
    put16(img + 18, EM_X86_64);
    put32(img + 20, 1);
    put64(img + 24, entry);
    put64(img + 32, PHDR_OFF);
    put16(img + 52, 64);
    put16(img + 54, PHDR_SIZE);
    put16(img + 56, phnum);
}

static void load_at(uint8_t *ph, uint64_t offset, uint64_t paddr, uint64_t filesz,
                    uint64_t memsz)
{
    put32(ph + 0, PT_LOAD);
    put32(ph + 4, 7);
    put64(ph + 8, offset);
    put64(ph + 16, paddr);
    put64(ph + 24, paddr);
    put64(ph + 32, filesz);
    put64(ph + 40, memsz);
    put64(ph + 48, 0x1000);
}

static void load(uint16_t i, uint64_t offset, uint64_t paddr, uint64_t filesz, uint64_t memsz)
{
    load_at(img + PHDR_OFF + (size_t)i * PHDR_SIZE, offset, paddr, filesz, memsz);
}

static int parse(struct rv_kernel_image *image)
{
    memset(image, 0, sizeof(*image));
    return rv_parse_elf(img, IMAGE_SIZE, image);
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

    // The control: two adjacent segments, the shape of the x86_64 test kernel.
    build(2, 0x100000);
    load(0, 0x1000, 0x100000, 0x800, 0x1000);
    load(1, 0x1800, 0x101000, 0x800, 0x2000);
    check(parse(&image) == 0 && image.segment_count == 2 && image.base_paddr == 0x100000 &&
              image.end_paddr == 0x103000,
          "a valid ELF is accepted and spans both segments");

    // phoff + phnum * phentsize wraps to 0 and passed the old bound, after
    // which the parser read a program header from before the image.
    build(1, 0x100000);
    put64(img + 32, 0ull - PHDR_SIZE);
    load_at(mem, 0x1000, 0x100000, 0x1000, 0x1000);
    check(parse(&image) < 0, "a program header table whose end wraps is refused");

    // p_offset + p_filesz wraps to 0x100: the copy would read 2^64 - 0x100
    // bytes past the start of the file buffer.
    build(1, 0x100000);
    load(0, 0xffffffffffffff00ull, 0x100000, 0x200, 0x1000);
    check(parse(&image) < 0, "a segment whose file range wraps is refused");

    // The second segment's end wraps past 2^64; the old maximum ignored it, so
    // the image passed with a segment that rv_alloc_copy() would clear from
    // 0xfffffffffffff000 on.
    build(2, 0x100000);
    load(0, 0x1000, 0x100000, 0x1000, 0x1000);
    load(1, 0x1000, 0xfffffffffffff000ull, 0x1000, 0x2000);
    check(parse(&image) < 0, "a segment whose memory range wraps is refused");

    // Segments 0x800 apart but 0x1000 long: the second copy overwrites the
    // first.
    build(2, 0x100000);
    load(0, 0x1000, 0x100000, 0x1000, 0x1000);
    load(1, 0x1000, 0x100800, 0x800, 0x1000);
    check(parse(&image) < 0, "overlapping segments are refused");

    // boot_args carries kaddr and ksize as 32-bit fields, so an image ending
    // above 4 GB would be reported truncated to the kernel.
    build(1, 0xfffff000ull);
    load(0, 0x1000, 0xfffff000ull, 0x1000, 0x2000);
    check(parse(&image) < 0, "a segment that ends above 4 GB is refused");

    printf("elf parse tests: %d passed, %d failed\n", passed, failed);
    return failed == 0 ? 0 : 1;
}
