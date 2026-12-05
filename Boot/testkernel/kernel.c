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

// The x86_64 boot_args carry the firmware memory map; the arm64 layout does
// not, so these helpers exist only for the x86_64 kernel.
#if !defined(__aarch64__)
static const struct efi_memory_descriptor *rv_descriptor(const struct rv_boot_args *ba, uint32_t i)
{
    const uint8_t *base = (const uint8_t *)(uintptr_t)ba->MemoryMap;
    return (const void *)(base + (uint64_t)i * ba->MemoryMapDescriptorSize);
}

// XNU allocates from kaddr + ksize on and trusts the map for the rest, so the
// map must show the kernel's pages as the loader's, and the loader's own arena
// as runtime services data. Loader and boot-services types are folded into
// usable memory by i386_vm_init.c; runtime services data is skipped there.
static int rv_map_covers(const struct rv_boot_args *ba, uint64_t start, uint64_t end)
{
    uint32_t entries = ba->MemoryMapSize / ba->MemoryMapDescriptorSize;
    while (start < end) {
        uint32_t i = 0;
        for (; i < entries; i++) {
            const struct efi_memory_descriptor *d = rv_descriptor(ba, i);
            uint64_t d_end = d->physical_start + d->number_of_pages * EFI_PAGE_SIZE;
            if ((d->type == EfiLoaderCode || d->type == EfiLoaderData ||
                 d->type == EfiRuntimeServicesCode || d->type == EfiRuntimeServicesData) &&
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
#endif

static void rv_panic(const char *reason, struct rv_boot_args *ba);

// XNU's own walker: a node is {nProperties, nChildren}, each property is a
// 32-byte name, a 32-bit length and a value padded to a longword
// (Kernel/xnu/pexpert/pexpert/device_tree.h:78-93).
static uint32_t rv_dt_word(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static int rv_same(const char *a, const char *b)
{
    while (*a != '\0' && *a == *b) {
        a++;
        b++;
    }
    return *a == *b;
}

static const uint8_t *rv_dt_prop(const uint8_t *node, const char *name, uint32_t *length)
{
    uint32_t count = rv_dt_word(node);
    const uint8_t *p = node + 8;
    for (uint32_t i = 0; i < count; i++) {
        uint32_t len = rv_dt_word(p + 32);
        if (rv_same((const char *)p, name)) {
            if (length != 0)
                *length = len;
            return p + 36;
        }
        p += 36u + ((len + 3u) & ~3u);
    }
    return 0;
}

static const uint8_t *rv_dt_skip(const uint8_t *node)
{
    uint32_t props = rv_dt_word(node);
    uint32_t children = rv_dt_word(node + 4);
    const uint8_t *p = node + 8;
    for (uint32_t i = 0; i < props; i++) {
        uint32_t len = rv_dt_word(p + 32);
        p += 36u + ((len + 3u) & ~3u);
    }
    for (uint32_t i = 0; i < children; i++)
        p = rv_dt_skip(p);
    return p;
}

static const uint8_t *rv_dt_children(const uint8_t *node)
{
    uint32_t props = rv_dt_word(node);
    const uint8_t *p = node + 8;
    for (uint32_t i = 0; i < props; i++) {
        uint32_t len = rv_dt_word(p + 32);
        p += 36u + ((len + 3u) & ~3u);
    }
    return p;
}

static const uint8_t *rv_dt_child(const uint8_t *node, const char *name)
{
    uint32_t children = rv_dt_word(node + 4);
    const uint8_t *p = rv_dt_children(node);
    for (uint32_t i = 0; i < children; i++) {
        uint32_t len = 0;
        const uint8_t *child = rv_dt_prop(p, "name", &len);
        if (child != 0 && len != 0 && rv_same((const char *)child, name))
            return p;
        p = rv_dt_skip(p);
    }
    return 0;
}

static void rv_dt_count(const uint8_t *node, uint32_t *nodes, uint32_t *props)
{
    uint32_t children = rv_dt_word(node + 4);
    const uint8_t *first_child = rv_dt_children(node);
    *nodes += 1;
    for (const uint8_t *p = node + 8; p < first_child; (*props)++)
        p += 36u + ((rv_dt_word(p + 32) + 3u) & ~3u);
    for (uint32_t i = 0; i < children; i++) {
        rv_dt_count(first_child, nodes, props);
        first_child = rv_dt_skip(first_child);
    }
}

static void rv_dt_check(struct rv_boot_args *ba)
{
    if (ba->deviceTreeP == 0 || ba->deviceTreeLength < 12)
        rv_panic("dt-missing", ba);
    // The tree is loader memory below 4 GB. The x86_64 Mach-O kernel reads it
    // through the high-half offset it was linked at; the ELF kernels run
    // identity. The arm64 loader already hands over a virtual address
    // (virtBase + offset, Boot/loader/main.c), so the Mach-O kernel runs with
    // the MMU off at its physical address and removes that slide.
    uint64_t tree_pa = ba->deviceTreeP;
#if defined(RV_KERNEL_VBASE) && defined(__aarch64__)
    tree_pa -= RV_KERNEL_VBASE;
#elif defined(RV_KERNEL_VBASE)
    tree_pa += RV_KERNEL_VBASE;
#endif
    const uint8_t *tree = (const uint8_t *)(uintptr_t)tree_pa;
    uint32_t len = 0;
    const uint8_t *name = rv_dt_prop(tree, "name", &len);
    if (name == 0 || len < 2 || ((const char *)name)[0] != '/')
        rv_panic("dt-root-name-bad", ba);
    const uint8_t *chosen = rv_dt_child(tree, "chosen");
    const uint8_t *args = chosen != 0 ? rv_dt_prop(chosen, "boot-args", &len) : 0;
    if (args == 0 || !rv_same((const char *)args, ba->CommandLine))
        rv_panic("dt-chosen-boot-args-bad", ba);
    const uint8_t *cpus = rv_dt_child(tree, "cpus");
    const uint8_t *cpu = cpus != 0 ? rv_dt_child(cpus, "cpu@0") : 0;
    const uint8_t *reg = cpu != 0 ? rv_dt_prop(cpu, "reg", &len) : 0;
    if (reg == 0 || len != 4 || rv_dt_word(reg) != 0)
        rv_panic("dt-cpu-reg-bad", ba);
    uint32_t nodes = 0;
    uint32_t props = 0;
    rv_dt_count(tree, &nodes, &props);
    rv_serial_puts("RVTEST dt-ok nodes=");
    rv_serial_hex16(nodes);
    rv_serial_puts(" props=");
    rv_serial_hex16(props);
    rv_serial_puts("\n");
}

// clang's arm64 Apple __builtin_return_address emits xpaci, which a QEMU CPU
// model without pointer authentication takes as UNDEFINED. The test kernel
// signs no return address, so on the Mach-O arm64 build the value is x30 at
// the point of the read (each use is the first statement of its function).
#if defined(__aarch64__) && defined(__APPLE__)
#define RV_RETURN_ADDRESS() rv_x30()
static __attribute__((always_inline)) inline void *rv_x30(void)
{
    void *lr;
    __asm__ volatile("mov %0, x30" : "=r"(lr));
    return lr;
}
#else
#define RV_RETURN_ADDRESS() __builtin_return_address(0)
#endif

#if defined(RV_KERNEL_VBASE) && !defined(__aarch64__)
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
    rv_frames[rv_frame_count++] = RV_RETURN_ADDRESS();

    rv_serial_puts("RVPANIC BEGIN magic=");
    rv_serial_hex16(RV_PANIC_MAGIC);
    rv_serial_puts(" rev=1\n");
    rv_serial_puts("RVPSTR ");
    rv_print(reason);
    rv_serial_puts("RVBA ptr=");
    rv_serial_hex64((uint64_t)ba);
    rv_serial_puts(" version=");
    rv_serial_hex16(ba->Version);
#if defined(__aarch64__)
    rv_serial_puts(" physBase=");
    rv_serial_hex16((uint32_t)ba->physBase);
    rv_serial_puts(" memSize=");
    rv_serial_hex16((uint32_t)ba->memSize);
    rv_serial_puts(" dt=");
    rv_serial_hex16((uint32_t)ba->deviceTreeP);
    rv_serial_puts(" dtlen=");
    rv_serial_hex16(ba->deviceTreeLength);
    rv_serial_puts("\n");
#else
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
#endif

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
    rv_frames[rv_frame_count++] = RV_RETURN_ADDRESS();
    rv_panic("probe-reached", ba);
}

__attribute__((noinline)) static void probe_layer2(struct rv_boot_args *ba)
{
    rv_frames[rv_frame_count++] = RV_RETURN_ADDRESS();
    probe_layer3(ba);
}

__attribute__((noinline)) static void probe_layer1(struct rv_boot_args *ba)
{
    rv_frames[rv_frame_count++] = RV_RETURN_ADDRESS();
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
    if (ba->Revision != RV_BOOT_ARGS_REVISION)
        rv_panic("bootargs-revision-bad", ba);
    // The line the loader took from the firmware or from \rvynos.cfg, as the
    // kernel sees it: the smoke sets one and reads this back (S04).
    rv_print("RVTEST cmdline");
    rv_print(ba->CommandLine);
    rv_print("\n");
#if defined(__aarch64__)
    if (ba->physBase == 0 || ba->memSize == 0)
        rv_panic("bootargs-mem-empty", ba);
    if (ba->topOfKernelData <= ba->physBase || ba->topOfKernelData > ba->physBase + ba->memSize)
        rv_panic("bootargs-topofkerneldata-bad", ba);
    if (ba->deviceTreeP == 0 || ba->deviceTreeLength == 0)
        rv_panic("bootargs-dt-missing", ba);
    if (ba->memSizeActual > ba->memSize)
        rv_panic("bootargs-memsizeactual-bad", ba);
    if (ba->bootFlags != 0)
        rv_panic("bootargs-bootflags-set", ba);
    // S04: hand-off enters at EL1 with the MMU and caches off. Read it here,
    // because the loader can only promise it.
    uint64_t el, sctlr;
    __asm__ volatile("mrs %0, CurrentEL" : "=r"(el));
    __asm__ volatile("mrs %0, sctlr_el1" : "=r"(sctlr));
    if ((el & 0xc) != (1u << 2))
        rv_panic("bootargs-not-el1", ba);
    if ((sctlr & 0x1005) != 0)
        rv_panic("bootargs-mmu-or-caches-on", ba);
    // WP1.2, the EL2 hand-off: CNTHCTL_EL2.EL1PCTEN (bit 0) gates EL1 reads of
    // CNTPCT_EL0 (Arm ARM D13.2.37), so a trap, not this panic, means the
    // hand-off left it clear. Two reads that move forward prove the counter is
    // live; QEMU TCG may not advance it between adjacent reads.
    uint64_t t0, t1 = 0;
    __asm__ volatile("mrs %0, cntpct_el0" : "=r"(t0));
    for (uint32_t i = 0; i < 1000000; i++) {
        __asm__ volatile("mrs %0, cntpct_el0" : "=r"(t1));
        if (t1 > t0)
            break;
    }
    if (t1 <= t0)
        rv_panic("bootargs-cntpct-stuck", ba);
    // WP1.2: CPTR_EL2.TFP (bit 10) and CPACR_EL1.FPEN gate FP/SIMD at EL1. A
    // trap would not reach a panic, so run one instruction and read the value.
    // The kernel is built -mgeneral-regs-only, which also tells the assembler
    // there is no FP, so the block names the base architecture it needs.
    uint64_t fp;
    __asm__ volatile(".arch armv8-a\n\tfmov d0, #1.0\n\tfmov %0, d0" : "=r"(fp));
    if (fp != 0x3ff0000000000000ull)
        rv_panic("bootargs-fp-not-run", ba);
    rv_print(
        "RVTEST fields=revision-version-physbase-memsize-topofkerneldata-dt-el1-mmuoff-cnt-fp");
#else
    if (ba->efiMode != RV_BOOT_ARGS_EFIMODE64)
        rv_panic("bootargs-efimode-bad", ba);
    if (ba->MemoryMap == 0 || ba->MemoryMapSize == 0 || ba->MemoryMapDescriptorSize == 0)
        rv_panic("bootargs-mmap-empty", ba);
    if (ba->kaddr == 0 || ba->ksize == 0)
        rv_panic("bootargs-kaddr-empty", ba);
    if (!rv_map_covers(ba, ba->kaddr, (uint64_t)ba->kaddr + ba->ksize))
        rv_panic("bootargs-mmap-misses-kernel", ba);
    if (ba->PhysicalMemorySize == 0)
        rv_panic("bootargs-physmem-zero", ba);
    // BUG-25: the loader's own data (boot_args, device tree, memory map) must
    // sit inside the range ksize describes, or XNU can hand it out again.
    if (ba->bootMemStart < ba->kaddr ||
        ba->bootMemStart + ba->bootMemSize > (uint64_t)ba->kaddr + ba->ksize)
        rv_panic("bootargs-bootmem-outside-ksize", ba);
    if (ba->bootMemStart > (uintptr_t)ba || (uintptr_t)ba >= ba->bootMemStart + ba->bootMemSize)
        rv_panic("bootargs-not-in-bootmem", ba);
    if (ba->deviceTreeP < ba->bootMemStart ||
        (uint64_t)ba->deviceTreeP + ba->deviceTreeLength > ba->bootMemStart + ba->bootMemSize)
        rv_panic("bootargs-dt-outside-bootmem", ba);
    if ((uint64_t)ba->MemoryMap < ba->bootMemStart ||
        (uint64_t)ba->MemoryMap + ba->MemoryMapSize > ba->bootMemStart + ba->bootMemSize)
        rv_panic("bootargs-mmap-outside-bootmem", ba);
    if (ba->pciConfigSpaceBaseAddress == 0 &&
        (ba->pciConfigSpaceStartBusNumber != 0 || ba->pciConfigSpaceEndBusNumber != 0))
        rv_panic("bootargs-pci-bus-without-base", ba);
    if (ba->pciConfigSpaceBaseAddress != 0 &&
        ba->pciConfigSpaceStartBusNumber > ba->pciConfigSpaceEndBusNumber)
        rv_panic("bootargs-pci-bus-order", ba);
#if defined(__x86_64__)
    // S04: the firmware QEMU q35 emulates describes its ECAM window in MCFG, and
    // x86_64 XNU reaches the boot device through config space, so a smoke that
    // finds no window means the loader did not read the table.
    if (ba->pciConfigSpaceBaseAddress == 0)
        rv_panic("bootargs-pci-window-missing", ba);
#endif
    rv_print("RVTEST fields=revision-version-efimode-mmap-kaddr-ksize-physmem-bootmem-pci");
#endif
    // S04: a Video the loader recorded must describe pixels the kernel can
    // index. A firmware with no graphics output leaves it empty, which is what
    // the headless smoke boots with (-vga none); a real GOP mode must be whole.
    if (ba->Video.v_width != 0 || ba->Video.v_height != 0) {
        if (ba->Video.v_display != RV_GRAPHICS_MODE)
            rv_panic("bootargs-video-display-bad", ba);
        if (ba->Video.v_baseAddr == 0 || ba->Video.v_depth % 8 != 0)
            rv_panic("bootargs-video-mode-bad", ba);
        if (ba->Video.v_rowBytes < (uint64_t)ba->Video.v_width * (ba->Video.v_depth / 8))
            rv_panic("bootargs-video-row-bad", ba);
#if !defined(__aarch64__)
        // x86_64 carries the mode twice, once per layout; they must agree.
        if (ba->VideoV1.v_baseAddr != ba->Video.v_baseAddr ||
            ba->VideoV1.v_display != ba->Video.v_display ||
            ba->VideoV1.v_rowBytes != ba->Video.v_rowBytes ||
            ba->VideoV1.v_width != ba->Video.v_width ||
            ba->VideoV1.v_height != ba->Video.v_height || ba->VideoV1.v_depth != ba->Video.v_depth)
            rv_panic("bootargs-video-layout-bad", ba);
#endif
    }
#if defined(RV_KERNEL_VBASE)
    // The arm64 Mach-O kernel runs identity with the MMU off, so &kmain there
    // resolves to the physical address; the loader's virtBase is the link
    // base it placed the image at (S04).
#if defined(__aarch64__)
    if (ba->virtBase < RV_KERNEL_VBASE)
#else
    if ((uintptr_t)&kmain < RV_KERNEL_VBASE)
#endif
        rv_panic("kernel-not-high-half", ba);
#endif
#if defined(RV_KERNEL_VBASE) && !defined(__aarch64__)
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
    // kaddr is the physical address of the lowest segment (S04), which for
    // this kernel is where mkkernel placed its image.
    if (ba->kaddr != RV_IMAGE_PA)
        rv_panic("bootargs-kaddr-not-image-base", ba);
#endif
    rv_dt_check(ba);
    rv_print("RVTEST handoff-ok");
    probe_layer1(ba);
    rv_panic("fell-off-end", ba);
}
