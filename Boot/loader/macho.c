// SPDX-License-Identifier: BSD-2-Clause
// Copyright (c) 2026 The ravynOS Authors
#include "kernelimg.h"

#define RV_MACHO_MAGIC64 0xfeedfacf
#define RV_LC_SEGMENT64 0x19
#define RV_LC_UNIXTHREAD 0x5
#define RV_LC_MAIN 0x80000028
// mtw 0x35 | LC_REQ_DYLD: a member of a kernel collection (S04, WP1.10).
#define RV_LC_FILESET_ENTRY 0x80000035
#define RV_MACHO_FILETYPE_BUNDLE 0x8u
#define RV_MACHO_FILETYPE_KEXT_BUNDLE 0xbu
#define RV_MACHO_FILETYPE_FILESET 0xcu

#define RV_SEGNAME_TEXT "__TEXT"

static uint32_t rd32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static uint64_t rd64(const uint8_t *p)
{
    return (uint64_t)rd32(p) | ((uint64_t)rd32(p + 4) << 32);
}

#define RV_X86_THREAD_STATE64 4u
#define RV_X86_THREAD_STATE64_COUNT 42u
#define RV_X86_THREAD_STATE64_RIP 16
// mach/arm/thread_status.h: ARM_THREAD_STATE64, 68 words; pc is word 32.
#define RV_ARM_THREAD_STATE64 6u
#define RV_ARM_THREAD_STATE64_COUNT 68u
#define RV_ARM_THREAD_STATE64_PC 32

// macho_phys() applies S04's VA-to-PA rule to [vaddr, vaddr + size): 0 on
// success, -1 when the range breaks the rule, -2 when this architecture has no
// rule yet.
static int macho_phys(uint64_t vaddr, uint64_t size, uint64_t *paddr)
{
#if defined(__x86_64__)
    // PA = VA - 0xffffff8000000000 (MakeInc.def). The kernel is entered in
    // 32-bit mode and boot_args carries kaddr and ksize as 32-bit fields, so
    // the whole image must also lie below 4 GB.
    return rv_kernel_slide(vaddr, size, RV_KERNEL_BASE_X86_64, paddr);
#elif defined(__aarch64__)
    // PA = VA - 0xfffffe0000000000 (MakeInc.def's ARM64_LINK_ADDR sits at
    // 0xfffffe0007004000, so the mach header lands at 0x7004000). The loader
    // still reports kaddr and ksize in 32-bit fields, so the image stays below
    // 4 GB.
    return rv_kernel_slide(vaddr, size, RV_KERNEL_BASE_ARM64, paddr);
#else
    // riscv64 has no rule yet (WP1.2): the other arches' bases would load the
    // kernel at the wrong physical address.
    (void)vaddr;
    (void)size;
    (void)paddr;
    return -2;
#endif
}

static int segname_is_text(const uint8_t *seg)
{
    const uint8_t *name = seg + 8;
    for (int i = 0; i < 7; i++) {
        if (name[i] != (uint8_t)RV_SEGNAME_TEXT[i])
            return 0;
    }
    return name[7] == 0;
}

static int segname_is_pagezero(const uint8_t *seg)
{
    static const char pagezero[] = "__PAGEZERO";
    const uint8_t *name = seg + 8;
    for (int i = 0; i < 10; i++) {
        if (name[i] != (uint8_t)pagezero[i])
            return 0;
    }
    return name[10] == 0;
}

// Parse a Mach-O image whose mach header sits at hdr inside base. A member's
// segments carry file offsets that are absolute in the collection file, not in
// the member (kt-dump.cpp reads a member's section offsets that way), so the
// offsets stay absolute here and only the header and its commands move.
static int parse_image(const uint8_t *base, uint64_t size, uint64_t hdr,
                       struct rv_kernel_image *image)
{
    if (hdr > size || size - hdr < 32)
        return -1;
    const uint8_t *data = base + hdr;
    if (rd32(data) != RV_MACHO_MAGIC64)
        return -1;
    if (rd32(data + 4) != RV_MACHO_CPU_HOST)
        return -1;
    if (rd32(data + 12) != RV_MACHO_FILETYPE_EXEC)
        return -1;

    uint32_t ncmds = rd32(data + 16);
    uint32_t sizeofcmds = rd32(data + 20);
    if (ncmds == 0 || sizeofcmds == 0)
        return -1;
    // Load commands live in [32, 32 + sizeofcmds) after the header; the bytes
    // after them are segment contents, so the walk must not run into them.
    uint64_t cmds_end = 32ull + sizeofcmds;
    if (hdr + cmds_end > size)
        return -1;

    uint64_t min_addr = UINT64_MAX;
    uint64_t min_vaddr = UINT64_MAX;
    uint64_t max_addr = 0;
    uint64_t entry_vaddr = 0;
    uint64_t text_vaddr = 0;
    int have_entry = 0;
    int have_text = 0;
    uint64_t offset = 32;

    for (uint32_t i = 0; i < ncmds; i++) {
        if (cmds_end - offset < 8)
            return -1;
        uint32_t cmd = rd32(data + offset);
        uint32_t cmdsize = rd32(data + offset + 4);
        if (cmdsize < 8 || cmdsize > cmds_end - offset)
            return -1;

        if (cmd == RV_LC_SEGMENT64) {
            // A segment_command_64 is 72 bytes; a shorter one cannot be
            // read, and skipping it would drop a segment from the image.
            if (cmdsize < 72)
                return -1;
            if (segname_is_pagezero(data + offset)) {
                offset += cmdsize;
                continue;
            }
            uint64_t vmaddr = rd64(data + offset + 24);
            uint64_t memsize = rd64(data + offset + 32);
            uint64_t fileoff = rd64(data + offset + 40);
            uint64_t filesize = rd64(data + offset + 48);
            if (memsize == 0) {
                offset += cmdsize;
                continue;
            }
            if (filesize > memsize)
                return -1;
            // A skipped segment would leave a hole in the image and the entry
            // point could land in it; refuse instead (macho.c, BUG-02).
            if (image->segment_count >= RV_MAX_SEGMENTS)
                return -1;
            if (fileoff > size || filesize > size - fileoff)
                return -1;
            uint64_t paddr = 0;
            int rule = macho_phys(vmaddr, memsize, &paddr);
            if (rule != 0)
                return rule;
            // Two segments copied to the same pages would overwrite each other.
            for (uint32_t j = 0; j < image->segment_count; j++) {
                const struct rv_segment *other = &image->segments[j];
                if (paddr < other->paddr + other->mem_size && other->paddr < paddr + memsize)
                    return -1;
            }
            if (!have_text && segname_is_text(data + offset)) {
                text_vaddr = vmaddr;
                have_text = 1;
            }
            if (paddr < min_addr)
                min_addr = paddr;
            if (vmaddr < min_vaddr)
                min_vaddr = vmaddr;
            if (paddr + memsize > max_addr)
                max_addr = paddr + memsize;
            struct rv_segment *seg = &image->segments[image->segment_count++];
            seg->paddr = paddr;
            seg->file_offset = fileoff;
            seg->file_size = filesize;
            seg->mem_size = memsize;
        }
        else if (cmd == RV_LC_UNIXTHREAD) {
            // S04: the kernel's entry is LC_UNIXTHREAD's pc. A thread state of
            // another flavor or size is refused, not skipped, so that a later
            // entry command cannot stand in for it.
            if (have_entry)
                return -1;
#if defined(__x86_64__)
            if (cmdsize < 16 + RV_X86_THREAD_STATE64_COUNT * 4 ||
                rd32(data + offset + 8) != RV_X86_THREAD_STATE64 ||
                rd32(data + offset + 12) != RV_X86_THREAD_STATE64_COUNT)
                return -1;
            entry_vaddr = rd64(data + offset + 16 + RV_X86_THREAD_STATE64_RIP * 8);
#elif !defined(__riscv)
            if (cmdsize < 16 + RV_ARM_THREAD_STATE64_COUNT * 4 ||
                rd32(data + offset + 8) != RV_ARM_THREAD_STATE64 ||
                rd32(data + offset + 12) != RV_ARM_THREAD_STATE64_COUNT)
                return -1;
            entry_vaddr = rd64(data + offset + 16 + RV_ARM_THREAD_STATE64_PC * 8);
#else
            return -1;
#endif
            have_entry = 1;
        }
        else if (cmd == RV_LC_MAIN) {
            // S04 allows LC_MAIN only for the arm64 test kernel; the x86_64
            // kernel and test kernel enter through LC_UNIXTHREAD.
#if defined(__x86_64__)
            (void)text_vaddr;
            return -1;
#else
            if (have_entry || cmdsize < 24 || !have_text)
                return -1;
            entry_vaddr = text_vaddr + rd64(data + offset + 8);
            have_entry = 1;
#endif
        }
        offset += cmdsize;
    }

    if (image->segment_count == 0 || !have_entry)
        return -1;

    uint64_t entry_paddr = 0;
    int rule = macho_phys(entry_vaddr, 1, &entry_paddr);
    if (rule != 0)
        return rule;
    // The entry must be in bytes the file provides, not in a gap between
    // segments or a segment's zero-filled tail, which the loader only zeroes.
    int entry_loaded = 0;
    for (uint32_t i = 0; i < image->segment_count; i++) {
        const struct rv_segment *seg = &image->segments[i];
        if (entry_paddr >= seg->paddr && entry_paddr - seg->paddr < seg->file_size)
            entry_loaded = 1;
    }
    if (!entry_loaded)
        return -1;

    image->kind = RV_KERNEL_MACHO;
    image->entry_paddr = entry_paddr;
    image->base_paddr = min_addr;
    image->base_vaddr = min_vaddr;
    image->end_paddr = max_addr;
    return 0;
}

int rv_parse_macho(const uint8_t *data, uint64_t size, struct rv_kernel_image *image)
{
    if (size < 32 || rd32(data) != RV_MACHO_MAGIC64)
        return -1;
    uint32_t filetype = rd32(data + 12);
    if (filetype == RV_MACHO_FILETYPE_EXEC)
        return parse_image(data, size, 0, image);
    if (filetype != RV_MACHO_FILETYPE_FILESET)
        return -1;
    if (rd32(data + 4) != RV_MACHO_CPU_HOST)
        return -1;
    // A kernel collection (S04, WP1.10) is a container whose members are whole
    // Mach-O images; its own segments only place their bytes in the file. The
    // kernel is the member whose entry id is com.apple.kernel.
    uint32_t ncmds = rd32(data + 16);
    uint32_t sizeofcmds = rd32(data + 20);
    if (ncmds == 0 || sizeofcmds == 0 || 32ull + sizeofcmds > size)
        return -1;
    uint64_t cmds_end = 32ull + sizeofcmds;
    uint64_t offset = 32;
    uint32_t kexts = 0;
    uint64_t kernel_off = 0;
    int have_kernel = 0;
    for (uint32_t i = 0; i < ncmds; i++) {
        if (cmds_end - offset < 8)
            return -1;
        uint32_t cmd = rd32(data + offset);
        uint32_t cmdsize = rd32(data + offset + 4);
        if (cmdsize < 8 || cmdsize > cmds_end - offset)
            return -1;
        if (cmd == RV_LC_FILESET_ENTRY) {
            // fileset_entry_command: fileoff at 16, entry_id.offset at 24.
            if (cmdsize < 32)
                return -1;
            uint64_t fileoff = rd64(data + offset + 16);
            uint32_t id_off = rd32(data + offset + 24);
            if (id_off < 32 || id_off >= cmdsize)
                return -1;
            const uint8_t *id = data + offset + id_off;
            uint64_t id_len = cmdsize - id_off;
            static const char kernel_id[] = "com.apple.kernel";
            uint64_t want = sizeof(kernel_id);
            uint64_t k = 0;
            while (id_len >= want && k < want && id[k] == (uint8_t)kernel_id[k])
                k++;
            if (fileoff >= size || size - fileoff < 32)
                return -1;
            uint32_t type = rd32(data + fileoff + 12);
            if (k == want) {
                // A collection inside a collection is refused, not walked twice,
                // and the kernel is named once.
                if (type != RV_MACHO_FILETYPE_EXEC || have_kernel)
                    return -1;
                have_kernel = 1;
                kernel_off = fileoff;
            }
            else {
                // The other members are kexts: a whole image of a filetype a
                // collection holds, at an offset inside the collection. One that
                // is not means the file is not what `rv kernelcache` wrote.
                if (type != RV_MACHO_FILETYPE_EXEC && type != RV_MACHO_FILETYPE_BUNDLE &&
                    type != RV_MACHO_FILETYPE_KEXT_BUNDLE)
                    return -1;
                kexts++;
            }
        }
        offset += cmdsize;
    }
    if (!have_kernel)
        return -1;
    int ret = parse_image(data, size, kernel_off, image);
    if (ret == 0) {
        image->from_fileset = 1;
        image->fileset_kexts = kexts;
    }
    return ret;
}
