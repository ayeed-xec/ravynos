// SPDX-License-Identifier: BSD-2-Clause
// Copyright (c) 2026 The ravynOS Authors
#include "boot_args.h"
#include "efi.h"
#include "util.h"
#include <stdint.h>

#define RV_PANIC_MAGIC 0x52564e50u

void *rv_frames[8];
uint32_t rv_frame_count;

static void rv_print(const char *s)
{
    rv_serial_puts(s);
    rv_serial_puts("\n");
}

static const struct efi_memory_descriptor *rv_descriptor(const struct rv_boot_args *ba, uint32_t i)
{
    const uint8_t *base = (const uint8_t *)(uintptr_t)ba->MemoryMap;
    return (const void *)(base + (uint64_t)i * ba->MemoryMapDescriptorSize);
}

// XNU allocates from kaddr + ksize on and trusts the map for the rest, so the
// map must show the kernel's pages as the loader's, not as free memory.
static int rv_map_covers(const struct rv_boot_args *ba, uint64_t start, uint64_t end)
{
    uint32_t entries = ba->MemoryMapSize / ba->MemoryMapDescriptorSize;
    while (start < end) {
        uint32_t i = 0;
        for (; i < entries; i++) {
            const struct efi_memory_descriptor *d = rv_descriptor(ba, i);
            uint64_t d_end = d->physical_start + d->number_of_pages * EFI_PAGE_SIZE;
            if ((d->type == EfiLoaderCode || d->type == EfiLoaderData) &&
                d->physical_start <= start && start < d_end) {
                start = d_end;
                break;
            }
        }
        if (i == entries)
            return 0;
    }
    return 1;
}

#if defined(RV_KERNEL_VBASE)
#define RV_CR0_PG 0x80000000u
#define RV_CR4_PAE 0x00000020u
#define RV_CR4_PCIDE 0x00020000u
#define RV_EFER_LME 0x00000100u

// Control registers as the loader left them, saved by start-macho.S.
extern __attribute__((visibility("hidden"))) uint32_t rv_entry_cr0;
extern __attribute__((visibility("hidden"))) uint32_t rv_entry_cr4;
extern __attribute__((visibility("hidden"))) uint32_t rv_entry_efer;

// Segment selectors and GDTR as the loader left them, saved by start-macho.S
// before it loads its own.
extern __attribute__((visibility("hidden"))) uint16_t rv_entry_ds;
extern __attribute__((visibility("hidden"))) uint16_t rv_entry_es;
extern __attribute__((visibility("hidden"))) uint16_t rv_entry_fs;
extern __attribute__((visibility("hidden"))) uint16_t rv_entry_gs;
extern __attribute__((visibility("hidden"))) uint16_t rv_entry_ss;
struct __attribute__((packed)) rv_gdtr32 {
    uint16_t limit;
    uint32_t base;
};
extern __attribute__((visibility("hidden"))) struct rv_gdtr32 rv_entry_gdtr;

// S04 step 5: each data selector names a flat descriptor in the loader's GDT,
// base 0, 4 GB limit (0xfffff pages), present, writable data, 32-bit. The GDT
// lies below 4 GB, which start-macho.S keeps mapped at 0.
static int rv_entry_flat_data(uint16_t sel)
{
    uint32_t index = sel & ~7u;
    if ((sel & 4) != 0 || index == 0 || index + 7 > rv_entry_gdtr.limit)
        return 0;
    uint64_t d = *(const volatile uint64_t *)((uintptr_t)rv_entry_gdtr.base + index);
    uint64_t base = ((d >> 16) & 0xffffff) | ((d >> 56) << 24);
    uint64_t limit = (d & 0xffff) | ((d >> 32) & 0xf0000);
    uint32_t access = (uint32_t)(d >> 40) & 0xff;
    uint32_t flags = (uint32_t)(d >> 52) & 0xf;
    // 0x92: present, ring 0, writable data, either value of the accessed bit;
    // 0xc: 4 KB granularity and 32-bit.
    return base == 0 && limit == 0xfffff && (access & 0xfe) == 0x92 && (flags & 0xc) == 0xc;
}
#endif

__attribute__((noinline)) static void rv_panic(const char *reason, struct rv_boot_args *ba)
{
    rv_frames[rv_frame_count++] = __builtin_return_address(0);

    rv_serial_puts("RVPANIC BEGIN magic=");
    rv_serial_hex16(RV_PANIC_MAGIC);
    rv_serial_puts(" rev=1\n");
    rv_serial_puts("RVPSTR ");
    rv_print(reason);
    rv_serial_puts("RVBA ptr=");
    rv_serial_hex64((uint64_t)ba);
    rv_serial_puts(" version=");
    rv_serial_hex16(ba->Version);
    rv_serial_puts(" efiMode=");
    rv_serial_hex16(ba->efiMode);
    rv_serial_puts(" mmap_size=");
    rv_serial_hex16(ba->MemoryMapSize);
    rv_serial_puts(" mmap_dsize=");
    rv_serial_hex16(ba->MemoryMapDescriptorSize);
    rv_serial_puts(" kaddr=");
    rv_serial_hex16(ba->kaddr);
    rv_serial_puts(" ksize=");
    rv_serial_hex16(ba->ksize);
    rv_serial_puts("\n");

    uint32_t entries = 0;
    uint64_t conventional_pages = 0;
    if (ba->MemoryMapDescriptorSize && ba->MemoryMap) {
        entries = ba->MemoryMapSize / ba->MemoryMapDescriptorSize;
        for (uint32_t i = 0; i < entries; i++) {
            const struct efi_memory_descriptor *d = rv_descriptor(ba, i);
            if (d->type == EfiConventionalMemory)
                conventional_pages += d->number_of_pages;
        }
    }
    rv_serial_puts("RVMEM entries=");
    rv_serial_hex16(entries);
    rv_serial_puts(" conventional_pages=");
    rv_serial_hex16((uint32_t)conventional_pages);
    rv_serial_puts("\n");

    for (uint32_t i = 0; i < rv_frame_count; i++) {
        rv_serial_puts("RVFRAME ");
        rv_serial_hex64((uint64_t)rv_frames[i]);
        rv_serial_puts("\n");
    }
    rv_print("RVPANIC END");

    for (;;)
#if defined(__x86_64__)
        __asm__ volatile("cli; hlt");
#elif defined(__riscv)
        __asm__ volatile("wfi");
#else
        __asm__ volatile("wfe");
#endif
}

__attribute__((noinline)) static void probe_layer3(struct rv_boot_args *ba)
{
    rv_frames[rv_frame_count++] = __builtin_return_address(0);
    rv_panic("probe-reached", ba);
}

__attribute__((noinline)) static void probe_layer2(struct rv_boot_args *ba)
{
    rv_frames[rv_frame_count++] = __builtin_return_address(0);
    probe_layer3(ba);
}

__attribute__((noinline)) static void probe_layer1(struct rv_boot_args *ba)
{
    rv_frames[rv_frame_count++] = __builtin_return_address(0);
    probe_layer2(ba);
}

void kmain(struct rv_boot_args *ba)
{
    rv_serial_init();
    rv_print("RVTEST boot");
    if (ba == 0)
        rv_panic("bootargs-null", ba);
    if (ba->Version != RV_BOOT_ARGS_VERSION)
        rv_panic("bootargs-version-bad", ba);
    if (ba->efiMode != RV_BOOT_ARGS_EFIMODE64)
        rv_panic("bootargs-efimode-bad", ba);
    if (ba->MemoryMap == 0 || ba->MemoryMapSize == 0 || ba->MemoryMapDescriptorSize == 0)
        rv_panic("bootargs-mmap-empty", ba);
    if (ba->kaddr == 0 || ba->ksize == 0)
        rv_panic("bootargs-kaddr-empty", ba);
    if (!rv_map_covers(ba, ba->kaddr, (uint64_t)ba->kaddr + ba->ksize))
        rv_panic("bootargs-mmap-misses-kernel", ba);
#if defined(RV_KERNEL_VBASE)
    if (rv_entry_cr0 & RV_CR0_PG)
        rv_panic("entry-paging-on", ba);
    if (rv_entry_efer & RV_EFER_LME)
        rv_panic("entry-efer-lme-set", ba);
    if (rv_entry_cr4 & (RV_CR4_PAE | RV_CR4_PCIDE))
        rv_panic("entry-cr4-pae-or-pcide-set", ba);
    if (!rv_entry_flat_data(rv_entry_ds))
        rv_panic("entry-ds-not-flat-data", ba);
    if (!rv_entry_flat_data(rv_entry_es))
        rv_panic("entry-es-not-flat-data", ba);
    if (!rv_entry_flat_data(rv_entry_fs))
        rv_panic("entry-fs-not-flat-data", ba);
    if (!rv_entry_flat_data(rv_entry_gs))
        rv_panic("entry-gs-not-flat-data", ba);
    if (!rv_entry_flat_data(rv_entry_ss))
        rv_panic("entry-ss-not-flat-data", ba);
    if ((uintptr_t)&kmain < RV_KERNEL_VBASE)
        rv_panic("kernel-not-high-half", ba);
    // kaddr is the physical address of the lowest segment (S04), which for
    // this kernel is where mkkernel placed its image.
    if (ba->kaddr != RV_IMAGE_PA)
        rv_panic("bootargs-kaddr-not-image-base", ba);
#endif
    rv_print("RVTEST handoff-ok");
    probe_layer1(ba);
    rv_panic("fell-off-end", ba);
}
