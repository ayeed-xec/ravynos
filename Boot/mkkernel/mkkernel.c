// SPDX-License-Identifier: BSD-2-Clause
// Copyright (c) 2026 The ravynOS Authors
//
// mkkernel: give an x86_64 test kernel linked by ld64.lld the shape of an XNU
// kernel link (S04): every segment moved to a fixed image base in the high
// half, and an LC_UNIXTHREAD entry in place of LC_MAIN. ld64.lld (18 and 21)
// accepts -image_base and -static but implements neither, and Apple ld64 only
// arrives with WP1.4a.
//
// Moving segments is sound only for code that holds no absolute address of
// its own: Boot/build.sh refuses C objects with an absolute relocation, and
// the 32-bit entry code uses its absolute references as physical addresses,
// which do not move. A linked image no longer records either, so mkkernel
// cannot check this itself.
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MH_MAGIC_64 0xfeedfacfu
#define CPU_TYPE_X86_64 0x01000007u
#define MH_EXECUTE 2u
#define MACH_HEADER_SIZE 32u

#define LC_SEGMENT_64 0x19u
#define LC_SYMTAB 0x2u
#define LC_UNIXTHREAD 0x5u
#define LC_DYLD_INFO 0x22u
#define LC_DYLD_INFO_ONLY 0x80000022u
#define LC_DYLD_CHAINED_FIXUPS 0x80000034u
#define LC_MAIN 0x80000028u

#define SEGMENT_CMD_SIZE 72u
#define SECTION_SIZE 80u
#define NLIST_SIZE 16u
#define N_STAB 0xe0u
#define N_TYPE 0x0eu
#define N_SECT 0x0eu

#define X86_THREAD_STATE64 4u
#define X86_THREAD_STATE64_COUNT 42u
#define X86_THREAD_STATE64_RIP 16u
#define UNIXTHREAD_CMD_SIZE (16u + X86_THREAD_STATE64_COUNT * 4u)

static const char *in_path;
static uint8_t *img;
static size_t img_len;

static void die(const char *msg)
{
    fprintf(stderr, "mkkernel: %s: %s\n", in_path, msg);
    exit(1);
}

static uint32_t rd32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static uint64_t rd64(const uint8_t *p)
{
    return (uint64_t)rd32(p) | ((uint64_t)rd32(p + 4) << 32);
}

static void wr32(uint8_t *p, uint32_t v)
{
    for (int i = 0; i < 4; i++)
        p[i] = (uint8_t)(v >> (8 * i));
}

static void wr64(uint8_t *p, uint64_t v)
{
    wr32(p, (uint32_t)v);
    wr32(p + 4, (uint32_t)(v >> 32));
}

static int range_ok(uint64_t off, uint64_t len)
{
    return off <= img_len && len <= img_len - off;
}

static void read_input(void)
{
    FILE *f = fopen(in_path, "rb");
    if (!f)
        die("cannot open");
    if (fseek(f, 0, SEEK_END) != 0)
        die("cannot seek");
    long n = ftell(f);
    if (n <= 0 || fseek(f, 0, SEEK_SET) != 0)
        die("cannot size");
    img_len = (size_t)n;
    img = malloc(img_len);
    if (!img || fread(img, 1, img_len, f) != img_len)
        die("cannot read");
    fclose(f);
}

int main(int argc, char **argv)
{
    if (argc != 4) {
        fprintf(stderr, "usage: mkkernel <in-macho> <out-macho> <image-base>\n");
        return 2;
    }
    in_path = argv[1];
    char *end = 0;
    uint64_t base = strtoull(argv[3], &end, 16);
    if (*argv[3] == '\0' || *end != '\0' || (base & 0xfff) != 0)
        die("image base must be a page-aligned hex address");
    read_input();

    if (img_len < MACH_HEADER_SIZE || rd32(img) != MH_MAGIC_64)
        die("not a 64-bit Mach-O file");
    if (rd32(img + 4) != CPU_TYPE_X86_64 || rd32(img + 12) != MH_EXECUTE)
        die("not an x86_64 MH_EXECUTE image");
    uint32_t ncmds = rd32(img + 16);
    uint32_t sizeofcmds = rd32(img + 20);
    if (!range_ok(MACH_HEADER_SIZE, sizeofcmds))
        die("load commands run past the end");

    uint64_t text_vmaddr = 0;
    int have_text = 0;
    uint64_t first_section_off = UINT64_MAX;
    uint64_t main_off = 0;
    uint32_t main_size = 0;
    uint64_t symtab_off = 0;
    uint64_t off = MACH_HEADER_SIZE;
    for (uint32_t i = 0; i < ncmds; i++) {
        if (off + 8 > MACH_HEADER_SIZE + (uint64_t)sizeofcmds)
            die("load command past sizeofcmds");
        uint32_t cmd = rd32(img + off);
        uint32_t cmdsize = rd32(img + off + 4);
        if (cmdsize < 8 || off + cmdsize > MACH_HEADER_SIZE + (uint64_t)sizeofcmds)
            die("bad load command size");
        if (cmd == LC_SEGMENT_64) {
            if (cmdsize < SEGMENT_CMD_SIZE)
                die("short LC_SEGMENT_64");
            uint32_t nsects = rd32(img + off + 64);
            if ((uint64_t)nsects * SECTION_SIZE > cmdsize - SEGMENT_CMD_SIZE)
                die("LC_SEGMENT_64 sections past the command");
            if (memcmp(img + off + 8, "__TEXT\0", 7) == 0) {
                text_vmaddr = rd64(img + off + 24);
                have_text = 1;
                for (uint32_t s = 0; s < nsects; s++) {
                    const uint8_t *sect = img + off + SEGMENT_CMD_SIZE + s * SECTION_SIZE;
                    uint32_t sect_off = rd32(sect + 48);
                    if (rd64(sect + 40) != 0 && sect_off != 0 && sect_off < first_section_off)
                        first_section_off = sect_off;
                }
            }
        }
        else if (cmd == LC_MAIN) {
            main_off = off;
            main_size = cmdsize;
        }
        else if (cmd == LC_SYMTAB) {
            symtab_off = off;
        }
        else if (cmd == LC_DYLD_CHAINED_FIXUPS) {
            die("chained fixups cannot be moved; link with -no_fixup_chains");
        }
        else if (cmd == LC_DYLD_INFO || cmd == LC_DYLD_INFO_ONLY) {
            if (rd32(img + off + 12) || rd32(img + off + 20) || rd32(img + off + 28) ||
                rd32(img + off + 36))
                die("the image needs dyld rebases or binds; link with -no_pie");
        }
        off += cmdsize;
    }
    if (!have_text || !main_off || main_size < 24)
        die("needs __TEXT and LC_MAIN");
    uint64_t delta = base - text_vmaddr;
    uint64_t entry = base + rd64(img + main_off + 8);

    // The command area grows by the difference between the two entry
    // commands; it has to fit in the header padding before the first section.
    uint32_t new_sizeofcmds = sizeofcmds - main_size + UNIXTHREAD_CMD_SIZE;
    if (first_section_off == UINT64_MAX ||
        MACH_HEADER_SIZE + (uint64_t)new_sizeofcmds > first_section_off)
        die("no header room for LC_UNIXTHREAD; link with a larger -headerpad");

    uint8_t *cmds = calloc(1, new_sizeofcmds);
    if (!cmds)
        die("out of memory");
    uint64_t main_rel = main_off - MACH_HEADER_SIZE;
    memcpy(cmds, img + MACH_HEADER_SIZE, main_rel);
    memcpy(cmds + main_rel, img + main_off + main_size, sizeofcmds - main_rel - main_size);
    uint8_t *thread = cmds + sizeofcmds - main_size;
    wr32(thread, LC_UNIXTHREAD);
    wr32(thread + 4, UNIXTHREAD_CMD_SIZE);
    wr32(thread + 8, X86_THREAD_STATE64);
    wr32(thread + 12, X86_THREAD_STATE64_COUNT);
    wr64(thread + 16 + X86_THREAD_STATE64_RIP * 8, entry);
    memcpy(img + MACH_HEADER_SIZE, cmds, new_sizeofcmds);
    free(cmds);
    wr32(img + 20, new_sizeofcmds);
    if (symtab_off > main_off)
        symtab_off -= main_size;

    off = MACH_HEADER_SIZE;
    for (uint32_t i = 0; i < ncmds; i++) {
        uint8_t *lc = img + off;
        if (rd32(lc) == LC_SEGMENT_64) {
            wr64(lc + 24, rd64(lc + 24) + delta);
            uint32_t nsects = rd32(lc + 64);
            for (uint32_t s = 0; s < nsects; s++) {
                uint8_t *sect = lc + SEGMENT_CMD_SIZE + s * SECTION_SIZE;
                wr64(sect + 32, rd64(sect + 32) + delta);
            }
        }
        off += rd32(lc + 4);
    }

    if (symtab_off) {
        uint32_t symoff = rd32(img + symtab_off + 8);
        uint32_t nsyms = rd32(img + symtab_off + 12);
        if (!range_ok(symoff, (uint64_t)nsyms * NLIST_SIZE))
            die("symbol table outside the file");
        for (uint32_t i = 0; i < nsyms; i++) {
            uint8_t *sym = img + symoff + (uint64_t)i * NLIST_SIZE;
            if ((sym[4] & N_STAB) == 0 && (sym[4] & N_TYPE) == N_SECT)
                wr64(sym + 8, rd64(sym + 8) + delta);
        }
    }

    FILE *out = fopen(argv[2], "wb");
    if (!out || fwrite(img, 1, img_len, out) != img_len || fclose(out) != 0) {
        fprintf(stderr, "mkkernel: %s: cannot write\n", argv[2]);
        return 1;
    }
    printf("mkkernel=%s base=0x%llx entry=0x%llx\n", argv[2], (unsigned long long)base,
           (unsigned long long)entry);
    return 0;
}
