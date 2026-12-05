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

#define BUF_SIZE 32768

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

#define KERNEL_BASE 0xffffff8000000000ull
#define LC_MAIN_SIZE 24u
#define LC_UNIXTHREAD_SIZE 184u

// build() lays out a 64-bit little-endian Mach-O executable: seg_count
// __TEXT-shaped segments from vmaddr on, then LC_UNIXTHREAD entering at rip,
// or at vmaddr when rip is 0 (S04: the x86_64 kernel's entry command).
// Every segment carries the same vmsize and filesize so a case can bend one
// field and leave the rest valid. to_lc_main() swaps the entry command for
// LC_MAIN.
static void put_thread(size_t off, uint64_t rip, uint64_t gs);

static void build(uint32_t filetype, uint32_t seg_count, uint64_t vmaddr, uint64_t vmsize,
                  uint64_t filesize, uint64_t rip)
{
    const size_t hdr = 32;
    const size_t seg_cmd = 72;
    const size_t entry_cmd = LC_UNIXTHREAD_SIZE;
    size_t off;

    if (rip == 0)
        rip = vmaddr;

    memset(buf, 0, sizeof(buf));
    put32(0, 0xfeedfacfu);
    put32(4, RV_MACHO_CPU_HOST);
    put32(8, 3);
    put32(12, filetype);
    put32(16, seg_count + 1);
    put32(20, (uint32_t)(seg_count * seg_cmd + entry_cmd));
    put32(24, 0);
    put32(28, 0);

    off = hdr;
    for (uint32_t i = 0; i < seg_count; i++) {
        put32(off + 0, 0x19);
        put32(off + 4, (uint32_t)seg_cmd);
        put_name(off + 8, "__TEXT");
        put64(off + 24, vmaddr + (uint64_t)i * 0x1000ull);
        put64(off + 32, vmsize);
        put64(off + 40, 0);
        put64(off + 48, filesize);
        put32(off + 56, 7);
        put32(off + 60, 5);
        put32(off + 64, 0);
        put32(off + 68, 0);
        off += seg_cmd;
    }

    // x86_THREAD_STATE64: flavor 4, 42 words; rip is register 16, and gs
    // (register 20, where the parser read the entry until BUG-02 was fixed)
    // holds another in-image address, so a wrong index shows.
    put_thread(off, rip, vmaddr);
}

static void put_thread(size_t off, uint64_t rip, uint64_t gs)
{
    put32(off + 0, 0x5);
    put32(off + 4, LC_UNIXTHREAD_SIZE);
    put32(off + 8, 4);
    put32(off + 12, 42);
    put64(off + 16 + 16 * 8, rip);
    put64(off + 16 + 20 * 8, gs);
}

// Replaces the LC_UNIXTHREAD after seg_count segments with LC_MAIN.
static void to_lc_main(uint32_t seg_count, uint64_t entryoff)
{
    size_t off = 32 + (size_t)seg_count * 72;
    memset(buf + off, 0, LC_UNIXTHREAD_SIZE);
    put32(off + 0, 0x80000028u);
    put32(off + 4, LC_MAIN_SIZE);
    put64(off + 8, entryoff);
    put32(20, (uint32_t)(seg_count * 72 + LC_MAIN_SIZE));
}

// A kernel collection (S04, WP1.10) holds whole Mach-O members; the member's
// segments carry file offsets that are absolute in the collection, as kt-dump
// reads them. FILESET_SEG_DATA is where every member's one segment sits.
#define FILESET_SEG_DATA 0x2000u

static void build_member(size_t off, uint32_t filetype, uint64_t vmaddr)
{
    const size_t seg_cmd = 72;

    memset(buf + off, 0, 32 + seg_cmd + LC_UNIXTHREAD_SIZE);
    put32(off + 0, 0xfeedfacfu);
    put32(off + 4, RV_MACHO_CPU_HOST);
    put32(off + 8, 3);
    put32(off + 12, filetype);
    put32(off + 16, 2);
    put32(off + 20, (uint32_t)(seg_cmd + LC_UNIXTHREAD_SIZE));
    put32(off + 32 + 0, 0x19);
    put32(off + 32 + 4, (uint32_t)seg_cmd);
    put_name(off + 32 + 8, "__TEXT");
    put64(off + 32 + 24, vmaddr);
    put64(off + 32 + 32, 0x1000);
    put64(off + 32 + 40, FILESET_SEG_DATA);
    put64(off + 32 + 48, 0x1000);
    put32(off + 32 + 56, 7);
    put32(off + 32 + 60, 5);
    put_thread(off + 32 + seg_cmd, vmaddr, vmaddr);
}

// put_fileset_entry writes one LC_FILESET_ENTRY naming id at fileoff, and
// returns its cmdsize (the id padded to 8 bytes).
static size_t put_fileset_entry(size_t off, const char *id, uint64_t fileoff)
{
    const size_t idlen = strlen(id) + 1;
    const size_t cmdsize = 32 + ((idlen + 7) & ~(size_t)7);

    put32(off + 0, 0x80000035u);
    put32(off + 4, (uint32_t)cmdsize);
    put64(off + 8, 0);
    put64(off + 16, fileoff);
    put32(off + 24, 32);
    put32(off + 28, (uint32_t)(cmdsize - 32));
    memcpy(buf + off + 32, id, idlen);
    return cmdsize;
}

// build_fileset lays out a collection: when with_kext, a com.apple.kext member
// at 0x1000 that the walk must skip, then an entry named kernel_id pointing at
// the member at kernel_off, whose filetype is member_type.
static void build_fileset(int with_kext, const char *kernel_id, uint64_t kernel_off,
                          uint32_t member_type)
{
    size_t cmds = 0;

    build_member(0x1000, RV_MACHO_FILETYPE_EXEC, KERNEL_BASE);
    build_member(0x1400, member_type, KERNEL_BASE + 0x200000);
    memset(buf, 0, 32);
    put32(0, 0xfeedfacfu);
    put32(4, RV_MACHO_CPU_HOST);
    put32(8, 3);
    put32(12, RV_MACHO_FILETYPE_FILESET);
    put32(16, with_kext ? 1u : 0u);
    if (with_kext) {
        cmds += put_fileset_entry(32, "com.apple.kext", 0x1000);
        put32(16, 2);
    }
    cmds += put_fileset_entry(32 + cmds, kernel_id, kernel_off);
    put32(20, (uint32_t)cmds);
}

// Each case parses into a cleared image, so segments left by an earlier
// case cannot make a later one fail.
static int parse(struct rv_kernel_image *image)
{
    memset(image, 0, sizeof(*image));
    return rv_parse_macho(buf, sizeof(buf), image);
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

    // The control: one segment and LC_UNIXTHREAD, which the parser must
    // accept and turn into the physical range the loader maps.
    build(RV_MACHO_FILETYPE_EXEC, 1, KERNEL_BASE, 0x1000, 0x1000, 0);
    check(parse(&image) == 0, "a valid Mach-O is accepted");
    check(image.segment_count == 1 && image.entry_paddr == 0 && image.base_paddr == 0 &&
              image.end_paddr == 0x1000,
          "the valid image maps one segment and enters at its base");

    // MH_OBJECT is not something a boot loader can read in place.
    build(1, 1, KERNEL_BASE, 0x1000, 0x1000, 0);
    check(parse(&image) < 0, "a non-executable filetype is refused");

    // filesize > vmsize: the segment would claim bytes outside its mapping.
    build(RV_MACHO_FILETYPE_EXEC, 1, KERNEL_BASE, 0x1000, 0x2000, 0);
    check(parse(&image) < 0, "a segment larger on disk than in memory is refused");

    // A full segment table is accepted; one segment past it must be refused,
    // not written past the table.
    build(RV_MACHO_FILETYPE_EXEC, RV_MAX_SEGMENTS, KERNEL_BASE, 0x1000, 0x1000, 0);
    check(parse(&image) == 0 && image.segment_count == RV_MAX_SEGMENTS, "32 segments are accepted");
    build(RV_MACHO_FILETYPE_EXEC, RV_MAX_SEGMENTS + 1, KERNEL_BASE, 0x1000, 0x1000, 0);
    check(parse(&image) < 0, "a 33rd segment is refused");

    // A truncated command area: sizeofcmds would run past the buffer.
    build(RV_MACHO_FILETYPE_EXEC, 1, KERNEL_BASE, 0x1000, 0x1000, 0);
    put32(20, 0xffffu);
    check(parse(&image) < 0, "a sizeofcmds past the end is refused");

    // sizeofcmds covers only the segment; LC_MAIN after it is segment
    // contents, which the old walk, bounded by the file size, read as a
    // command.
    build(RV_MACHO_FILETYPE_EXEC, 1, KERNEL_BASE, 0x1000, 0x1000, 0);
    put32(20, 72);
    check(parse(&image) < 0, "a load command past sizeofcmds is refused");

    // The second segment command shortened to 64 bytes, the LC_UNIXTHREAD
    // after it moved up: the old parser skipped the short segment and booted
    // an image without it.
    build(RV_MACHO_FILETYPE_EXEC, 2, KERNEL_BASE + 0x200000, 0x1000, 0x1000,
          KERNEL_BASE + 0x200010);
    memmove(buf + 32 + 72 + 64, buf + 32 + 2 * 72, LC_UNIXTHREAD_SIZE);
    put32(32 + 72 + 4, 64);
    put32(20, 72 + 64 + LC_UNIXTHREAD_SIZE);
    check(parse(&image) < 0, "a segment command shorter than 72 bytes is refused");

    // The kernel's own contract (S04): LC_UNIXTHREAD, linked in the high half
    // at 0xffffff8000200000, loaded at PA = VA - 0xffffff8000000000.
    build(RV_MACHO_FILETYPE_EXEC, 2, KERNEL_BASE + 0x200000, 0x1000, 0x1000,
          KERNEL_BASE + 0x201010);
    check(parse(&image) == 0 && image.entry_paddr == 0x201010 && image.base_paddr == 0x200000 &&
              image.end_paddr == 0x202000,
          "a high-half LC_UNIXTHREAD kernel enters at rip, at its physical address");

    // Below the kernel base the S04 rule gives no physical address; the old
    // parser loaded such a segment identity-mapped.
    build(RV_MACHO_FILETYPE_EXEC, 1, 0x400000, 0x1000, 0x1000, 0);
    check(parse(&image) < 0, "a segment below the x86_64 kernel base is refused");

    // kaddr, ksize and the 32-bit entry cannot reach past 4 GB.
    build(RV_MACHO_FILETYPE_EXEC, 1, KERNEL_BASE + 0xfffff800ull, 0x1000, 0x1000, 0);
    check(parse(&image) < 0, "a segment that ends above 4 GB physical is refused");

    // Only x86_THREAD_STATE64 carries rip at register 16; any other count
    // means another layout.
    build(RV_MACHO_FILETYPE_EXEC, 1, KERNEL_BASE + 0x200000, 0x1000, 0x1000,
          KERNEL_BASE + 0x200010);
    put32(32 + 72 + 12, 41);
    check(parse(&image) < 0, "an LC_UNIXTHREAD that is not x86_THREAD_STATE64 is refused");

    // Segments 0x1000 apart but 0x2000 long: the copy of one would land on
    // the other.
    build(RV_MACHO_FILETYPE_EXEC, 2, KERNEL_BASE + 0x200000, 0x2000, 0x1000,
          KERNEL_BASE + 0x200010);
    check(parse(&image) < 0, "overlapping segments are refused");

    // Segments 0x800 long, 0x1000 apart: rip in the gap between them.
    build(RV_MACHO_FILETYPE_EXEC, 2, KERNEL_BASE + 0x200000, 0x800, 0x800, KERNEL_BASE + 0x200c00);
    check(parse(&image) < 0, "an entry point between segments is refused");

    // rip in the second half of a segment that the file fills only halfway.
    build(RV_MACHO_FILETYPE_EXEC, 1, KERNEL_BASE + 0x200000, 0x2000, 0x1000,
          KERNEL_BASE + 0x201800);
    check(parse(&image) < 0, "an entry point in a segment's zero-filled tail is refused");

    // fileoff + filesize past the end of the file: the copy would read past
    // the buffer the loader holds the kernel in.
    build(RV_MACHO_FILETYPE_EXEC, 1, KERNEL_BASE, 0x1000, 0x1000, 0);
    put64(32 + 40, BUF_SIZE - 0x800);
    check(parse(&image) < 0, "a segment whose file range ends past the file is refused");
    build(RV_MACHO_FILETYPE_EXEC, 1, KERNEL_BASE, 0x1000, 0x1000, 0);
    put64(32 + 40, 0xffffffffffffff00ull);
    check(parse(&image) < 0, "a segment whose file range wraps is refused");

    // An image for another CPU cannot run here.
    build(RV_MACHO_FILETYPE_EXEC, 1, KERNEL_BASE, 0x1000, 0x1000, 0);
    put32(4, RV_MACHO_CPU_HOST ^ 0x1u);
    check(parse(&image) < 0, "a Mach-O for another cputype is refused");

    // No load commands. The command walk would refuse these too (no segment,
    // or no room for a command), so these cases pin the result, not the line.
    build(RV_MACHO_FILETYPE_EXEC, 1, KERNEL_BASE, 0x1000, 0x1000, 0);
    put32(16, 0);
    check(parse(&image) < 0, "ncmds 0 is refused");
    build(RV_MACHO_FILETYPE_EXEC, 1, KERNEL_BASE, 0x1000, 0x1000, 0);
    put32(20, 0);
    check(parse(&image) < 0, "sizeofcmds 0 is refused");

    // S04 allows LC_MAIN only for the arm64 test kernel: an x86_64 image
    // entering through LC_MAIN is refused, with __TEXT before it or not.
    build(RV_MACHO_FILETYPE_EXEC, 1, KERNEL_BASE, 0x1000, 0x1000, 0);
    to_lc_main(1, 0);
    check(parse(&image) < 0, "x86_64: an LC_MAIN entry is refused");
    build(RV_MACHO_FILETYPE_EXEC, 1, KERNEL_BASE, 0x1000, 0x1000, 0);
    to_lc_main(1, KERNEL_BASE);
    {
        uint8_t seg[72];
        memcpy(seg, buf + 32, 72);
        memmove(buf + 32, buf + 32 + 72, LC_MAIN_SIZE);
        memcpy(buf + 32 + LC_MAIN_SIZE, seg, 72);
    }
    check(parse(&image) < 0, "an LC_MAIN before __TEXT is refused");

    // A thread state the parser cannot read is refused, not skipped: here a
    // valid LC_UNIXTHREAD follows it, which the old parser entered through.
    build(RV_MACHO_FILETYPE_EXEC, 1, KERNEL_BASE + 0x200000, 0x1000, 0x1000,
          KERNEL_BASE + 0x200010);
    put32(16, 3);
    put32(20, 72 + 2 * LC_UNIXTHREAD_SIZE);
    put32(32 + 72 + 12, 41);
    put_thread(32 + 72 + LC_UNIXTHREAD_SIZE, KERNEL_BASE + 0x200020, KERNEL_BASE + 0x200000);
    check(parse(&image) < 0, "an LC_UNIXTHREAD with the wrong count is refused, not skipped");
    put32(32 + 72 + 12, 42);
    put32(32 + 72 + 8, 1);
    check(parse(&image) < 0, "an LC_UNIXTHREAD with the wrong flavor is refused, not skipped");
    put32(32 + 72 + 8, 4);
    check(parse(&image) < 0, "two LC_UNIXTHREAD commands are refused");

    // __PAGEZERO (VA 0, no file bytes) is skipped, not loaded at PA 0 or
    // refused for lying below the kernel base.
    build(RV_MACHO_FILETYPE_EXEC, 2, KERNEL_BASE, 0x1000, 0x1000, 0);
    put_name(32 + 8, "__PAGEZERO");
    put64(32 + 24, 0);
    put64(32 + 32, 0x100000000ull);
    put64(32 + 48, 0);
    put_name(32 + 72 + 8, "__TEXT");
    put64(32 + 72 + 24, KERNEL_BASE);
    check(parse(&image) == 0 && image.segment_count == 1 && image.base_paddr == 0,
          "__PAGEZERO is skipped");

    // S04's arm64 rule, checked where the host test can reach it: the arm64
    // base is VM_MIN_KERNEL_ADDRESS, so the kernel's link address
    // (MakeInc.def ARM64_LINK_ADDR 0xfffffe0007004000) slides to PA 0x7004000.
    uint64_t pa = 0;
    check(rv_kernel_slide(0xfffffe0007004000ull, 0x1000, RV_KERNEL_BASE_ARM64, &pa) == 0 &&
              pa == 0x7004000ull,
          "arm64: the kernel link address slides to PA 0x7004000");
    check(rv_kernel_slide(0xfffffdfffffff000ull, 0x1000, RV_KERNEL_BASE_ARM64, &pa) == -1,
          "arm64: an address below VM_MIN_KERNEL_ADDRESS is refused");
    check(rv_kernel_slide(0xfffffe0100000000ull, 0x1000, RV_KERNEL_BASE_ARM64, &pa) == -1,
          "arm64: an image at or above 4 GB is refused");

    // WP1.10: a kernel collection. The entry before the kernel is a kext the
    // walk must skip; the kernel's own segments give the range to load.
    build_fileset(1, "com.apple.kernel", 0x1400, RV_MACHO_FILETYPE_EXEC);
    check(parse(&image) == 0 && image.segment_count == 1 && image.base_paddr == 0x200000 &&
              image.entry_paddr == 0x200000 && image.end_paddr == 0x201000,
          "a kernel collection is parsed through its com.apple.kernel member");
    check(image.fileset_kexts == 1, "the kext member beside the kernel is counted");

    // A member that is not a filetype a collection holds (6 is MH_DYLIB) means
    // the file is not what the writer produced.
    build_fileset(1, "com.apple.kernel", 0x1400, RV_MACHO_FILETYPE_EXEC);
    put32(0x1000 + 12, 6);
    check(parse(&image) < 0, "a collection member that is an MH_DYLIB is refused");

    // The entry id is compared whole: com.apple.kernel.dfu is another member.
    build_fileset(0, "com.apple.kernel.dfu", 0x1400, RV_MACHO_FILETYPE_EXEC);
    check(parse(&image) < 0,
          "an entry id that only starts with com.apple.kernel is not the kernel");

    // No kernel member at all, a collection inside a collection, and an entry
    // pointing past the file are each refused rather than guessed at.
    build_fileset(0, "com.apple.kext", 0x1400, RV_MACHO_FILETYPE_EXEC);
    check(parse(&image) < 0, "a collection with no kernel member is refused");
    build_fileset(0, "com.apple.kernel", 0x1400, RV_MACHO_FILETYPE_FILESET);
    check(parse(&image) < 0, "a collection nested in a collection is refused");
    build_fileset(0, "com.apple.kernel", 0x4000, RV_MACHO_FILETYPE_EXEC);
    check(parse(&image) < 0, "a kernel entry pointing past the file is refused");

    // A member's segment offsets are absolute in the collection, so a member
    // whose segment runs past the file is refused on the collection's size.
    build_fileset(0, "com.apple.kernel", 0x1400, RV_MACHO_FILETYPE_EXEC);
    put64(0x1400 + 32 + 40, BUF_SIZE - 0x10);
    put64(0x1400 + 32 + 48, 0x1000);
    check(parse(&image) < 0, "a member segment that runs past the file is refused");

    printf("macho parse tests: %d passed, %d failed\n", passed, failed);
    return failed == 0 ? 0 : 1;
}
