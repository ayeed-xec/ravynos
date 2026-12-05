// SPDX-License-Identifier: BSD-2-Clause
// Copyright (c) 2026 The ravynOS Authors
#include "acpi.h"
#include "boot_args.h"
#include "cmdline.h"
#include "dtree.h"
#include "efi.h"
#include "kernelimg.h"
#include "memmap.h"
#include "util.h"
#include "video.h"

struct efi_boot_services *gBS;
struct efi_system_table *gST;

static void rv_fail(const char *where, efi_status status)
{
    rv_serial_puts("RVLOADER ERR ");
    rv_serial_puts(where);
    rv_serial_puts(" ");
    rv_serial_hex64((uint64_t)status);
    rv_serial_puts("\n");
}

#define RV_MAX_PATH 128
#define RV_BELOW_4G 0xffffffffull

__attribute__((noreturn)) static void rv_halt(void)
{
    for (;;)
#if defined(__x86_64__)
        __asm__ volatile("cli; hlt");
#else
        __asm__ volatile("wfi");
#endif
}

static int rv_to_utf16(efi_char16 *dst, efi_uintn cap, const char *src)
{
    efi_uintn i = 0;
    for (; src[i] != '\0'; i++) {
        if (i + 1 >= cap)
            return -1;
        dst[i] = (efi_char16)(uint8_t)src[i];
    }
    dst[i] = 0;
    return 0;
}

static int rv_open_file(struct efi_simple_file_system_protocol *sfs, const char *path,
                        void **file_out)
{
    efi_char16 wpath[RV_MAX_PATH];
    if (rv_to_utf16(wpath, RV_MAX_PATH, path) != 0)
        return -1;
    void *root = 0;
    if (sfs->open_volume(sfs, &root) != EFI_SUCCESS)
        return -1;
    struct efi_file_protocol *rootf = root;
    if (rootf->open(root, file_out, wpath, EFI_FILE_MODE_READ, 0) != EFI_SUCCESS) {
        rootf->close(root);
        return -1;
    }
    rootf->close(root);
    return 0;
}

static int rv_read_all(void *file, uint8_t **data_out, uint64_t *size_out)
{
    struct efi_file_protocol *f = file;
    uint64_t end = 0;
    // SetPosition() with all bits set moves to the end of the file.
    if (f->set_position(f, UINT64_MAX) != EFI_SUCCESS)
        return -1;
    if (f->get_position(f, &end) != EFI_SUCCESS)
        return -1;
    if (f->set_position(f, 0) != EFI_SUCCESS)
        return -1;
    if (end == 0)
        return -1;
    uint8_t *buf = 0;
    if (gBS->allocate_pool(EfiBootServicesData, end, (void **)&buf) != EFI_SUCCESS)
        return -1;
    efi_uintn remaining = (efi_uintn)end;
    uint8_t *cursor = buf;
    while (remaining) {
        efi_uintn chunk = remaining;
        if (f->read(f, &chunk, cursor) != EFI_SUCCESS) {
            gBS->free_pool(buf);
            return -1;
        }
        if (chunk == 0)
            break;
        cursor += chunk;
        remaining -= chunk;
    }
    if (remaining) {
        gBS->free_pool(buf);
        return -1;
    }
    *data_out = buf;
    *size_out = end;
    return 0;
}

static efi_status rv_alloc_copy(struct rv_kernel_image *image, const uint8_t *data)
{
    if (image->segment_count == 0)
        return EFI_LOAD_ERROR;
    uint64_t page_start = UINT64_MAX;
    uint64_t page_end = 0;
    for (uint32_t i = 0; i < image->segment_count; i++) {
        struct rv_segment *seg = &image->segments[i];
        if (seg->paddr + seg->mem_size < seg->paddr)
            return EFI_LOAD_ERROR;
        uint64_t start = seg->paddr & ~(uint64_t)(EFI_PAGE_SIZE - 1);
        uint64_t end =
            (seg->paddr + seg->mem_size + EFI_PAGE_SIZE - 1) & ~(uint64_t)(EFI_PAGE_SIZE - 1);
        if (start < page_start)
            page_start = start;
        if (end > page_end)
            page_end = end;
    }
    uint64_t pages = (page_end - page_start) / EFI_PAGE_SIZE;
    uint64_t addr = page_start;
    efi_status status = gBS->allocate_pages(EFI_ALLOCATE_ADDRESS, EfiLoaderCode, pages, &addr);
    if (status != EFI_SUCCESS)
        return status;
    rv_memset((void *)page_start, 0, page_end - page_start);
    for (uint32_t i = 0; i < image->segment_count; i++) {
        struct rv_segment *seg = &image->segments[i];
        rv_memcpy((void *)seg->paddr, data + seg->file_offset, seg->file_size);
    }
    return EFI_SUCCESS;
}

static const char rv_default_command_line[] = "rvynos w1-harness debug=0x14e";

// The command line the kernel boots with: the firmware's LoadOptions when it
// passed any, else the `boot-args` line of \rvynos.cfg on the boot volume, else
// the built-in one (S04). W1 closed here: the line is the operator's, not a
// constant.
static char rv_command_line[RV_BOOT_LINE_LENGTH];
static char rv_config_text[4096];
static uint32_t rv_config_len;

static int rv_read_config(struct efi_simple_file_system_protocol *sfs)
{
    static const char paths[] = "\\rvynos.cfg\0\\RVYNOS.CFG\0";
    for (const char *p = paths; *p != 0; p += rv_strlen(p) + 1) {
        void *file = 0;
        if (rv_open_file(sfs, p, &file) != 0)
            continue;
        struct efi_file_protocol *f = file;
        uint64_t size = sizeof(rv_config_text);
        if (f->read(f, &size, rv_config_text) != EFI_SUCCESS) {
            f->close(file);
            return -1;
        }
        f->close(file);
        rv_config_len = (uint32_t)size;
        rv_serial_puts("RVLOADER config ");
        rv_serial_puts(p);
        rv_serial_puts(" size=");
        rv_serial_hex16(rv_config_len);
        rv_serial_puts("\n");
        return 0;
    }
    return -1;
}

static void rv_set_command_line(const struct efi_loaded_image_protocol *loaded)
{
    int from_firmware =
        rv_cmdline_from_utf16((const uint16_t *)loaded->load_options, loaded->load_options_size,
                              rv_command_line, RV_BOOT_LINE_LENGTH, rv_default_command_line);
    if (!from_firmware && rv_config_len != 0)
        rv_cmdline_from_config(rv_config_text, rv_config_len, rv_command_line, RV_BOOT_LINE_LENGTH);
    rv_serial_puts("RVLOADER cmdline ");
    rv_serial_puts(rv_command_line);
    rv_serial_puts("\n");
}

// XNU finds a node's children through the "name" property and treats a node
// with no properties as a leaf (Kernel/xnu/pexpert/gen/device_tree.c:138-228),
// so every node below carries at least one property. Only facts the loader
// knows go in: no /memory node, because x86_64 XNU takes memory from
// boot_args.MemoryMap, and no timebase, because the loader cannot read one.
static efi_status rv_build_device_tree(struct rv_boot_args *ba, uint64_t addr, uint32_t capacity)
{
    static struct rv_dt dt;
    rv_dt_init(&dt);
    int root = rv_dt_root(&dt, "/");
    int chosen = rv_dt_node(&dt, root, "chosen");
    int cpus = rv_dt_node(&dt, root, "cpus");
    int cpu = rv_dt_node(&dt, cpus, "cpu@0");
    if (root < 0 || chosen < 0 || cpus < 0 || cpu < 0)
        return EFI_BAD_BUFFER_SIZE;
    if (rv_dt_string(&dt, root, "compatible", "ravynos,vm") != 0 ||
        rv_dt_string(&dt, chosen, "boot-args", rv_command_line) != 0 ||
        rv_dt_string(&dt, chosen, "firmware-vendor", "ravynOS") != 0 ||
        rv_dt_u32(&dt, cpu, "reg", 0) != 0 || rv_dt_string(&dt, cpu, "device-type", "cpu") != 0)
        return EFI_BAD_BUFFER_SIZE;

    uint32_t size = rv_dt_size(&dt);
    if (size == 0 || size > capacity)
        return EFI_BAD_BUFFER_SIZE;
    rv_memset((void *)addr, 0, capacity);
    if (rv_dt_build(&dt, (void *)addr, capacity) != size)
        return EFI_BAD_BUFFER_SIZE;
#if defined(__aarch64__)
    // S04: the kernel reads the tree through its own virtual base.
    ba->deviceTreeP = ba->virtBase + (addr - ba->physBase);
#else
    ba->deviceTreeP = (uint32_t)addr;
#endif
    ba->deviceTreeLength = size;
    return EFI_SUCCESS;
}

// S04/BUG-25: every byte the kernel reads from the loader (boot_args, device
// tree, memory map) lives in one arena the loader owns, and ksize covers it,
// so XNU never hands that memory back out. The arena sits directly above the
// kernel image, page aligned and below 4 GB.
#define RV_LOADER_ARENA_PAGES 17u

static efi_status rv_build_boot_args(struct rv_kernel_image *image, uint64_t *bootargs_out,
                                     struct rv_memory_map *map)
{
    uint32_t kaddr, ksize, system_table;
    if (rv_boot_args_range(image, &kaddr, &ksize) != 0)
        return EFI_BAD_BUFFER_SIZE;
    if (rv_phys32((uint64_t)(uintptr_t)gST, &system_table) != 0)
        return EFI_UNSUPPORTED;

    uint64_t arena = (image->end_paddr + EFI_PAGE_SIZE - 1) & ~(uint64_t)(EFI_PAGE_SIZE - 1);
    uint64_t arena_size = (uint64_t)RV_LOADER_ARENA_PAGES * EFI_PAGE_SIZE;
    if (arena + arena_size > UINT32_MAX)
        return EFI_BAD_BUFFER_SIZE;
        // EDK2 refuses a fixed-address allocation of runtime services data, and
        // arm64 XNU keeps the arena with topOfKernelData/ksize rather than by
        // memory type, so loader data is safe there. x86_64 XNU folds loader data
        // into usable memory (i386_vm_init.c:506), so its arena must be a type it
        // never hands out.
#if defined(__aarch64__)
    enum efi_memory_type arena_type = EfiLoaderData;
#else
    enum efi_memory_type arena_type = EfiRuntimeServicesData;
#endif
    efi_status status =
        gBS->allocate_pages(EFI_ALLOCATE_ADDRESS, arena_type, RV_LOADER_ARENA_PAGES, &arena);
    if (status != EFI_SUCCESS)
        return status;
    rv_memset((void *)arena, 0, arena_size);

    uint64_t ba_addr = arena;
    struct rv_boot_args *ba = (struct rv_boot_args *)ba_addr;
#if !defined(__aarch64__)
    ba->Version = RV_BOOT_ARGS_VERSION;
    ba->Revision = RV_BOOT_ARGS_REVISION;
    ba->efiMode = RV_BOOT_ARGS_EFIMODE64;
    ba->debugMode = 0;
    ba->flags = 0;
    for (uint32_t i = 0; i < sizeof(rv_command_line) && i < RV_BOOT_LINE_LENGTH; i++)
        ba->CommandLine[i] = rv_command_line[i];
    ba->kaddr = kaddr;
    ba->ksize = (uint32_t)(arena + arena_size - kaddr);
    ba->efiSystemTable = system_table;
    ba->kslide = 0;
    // The loader now owns the arena, so it is also the kernel's boot memory:
    // bootMemStart/bootMemSize describe it and PhysicalMemorySize is filled
    // from the memory map once ExitBootServices returns.
    ba->bootMemStart = arena;
    ba->bootMemSize = arena_size;
    // S04: the PCI configuration window is the ECAM range the firmware's ACPI
    // MCFG table describes; a firmware that describes none leaves it zero.
    struct rv_pci_window pci = {0, 0, 0};
    if (rv_acpi_pci_window(gST, &pci) != 0) {
        ba->pciConfigSpaceBaseAddress = pci.base;
        ba->pciConfigSpaceStartBusNumber = pci.start_bus;
        ba->pciConfigSpaceEndBusNumber = pci.end_bus;
    }
    rv_serial_puts("RVLOADER pci ");
    rv_serial_hex64(pci.base);
    rv_serial_puts(" ");
    rv_serial_hex16(pci.start_bus);
    rv_serial_puts(" ");
    rv_serial_hex16(pci.end_bus);
    rv_serial_puts("\n");
#else
    ba->Version = RV_BOOT_ARGS_VERSION;
    ba->Revision = RV_BOOT_ARGS_REVISION;
    for (uint32_t i = 0; i < sizeof(rv_command_line) && i < RV_BOOT_LINE_LENGTH; i++)
        ba->CommandLine[i] = rv_command_line[i];
    ba->physBase = image->base_paddr;
    ba->virtBase = image->base_vaddr;
    ba->topOfKernelData = arena + arena_size;
#endif

    // S04: boot_args.Video is the firmware's GOP mode, read while boot services
    // and the protocol are still there.
    rv_video_init(gBS, ba);

    status = rv_build_device_tree(ba, arena + EFI_PAGE_SIZE, 4 * EFI_PAGE_SIZE);
    if (status != EFI_SUCCESS)
        return status;

    // The memory map is written after ExitBootServices, into the rest of the
    // arena, so it is inside ksize like the rest of the loader's data. The
    // arena is fixed, so the map cannot grow past it.
    map->buf = (struct efi_memory_descriptor *)(uintptr_t)(arena + 5 * EFI_PAGE_SIZE);
    map->capacity = (RV_LOADER_ARENA_PAGES - 5) * EFI_PAGE_SIZE;
    map->fixed = 1;
    *bootargs_out = ba_addr;
    return EFI_SUCCESS;
}

#if defined(__aarch64__)
// S04 (arm64): clean every byte the kernel and the loader wrote to the point of
// coherency and invalidate the I-cache before the hand-off turns the MMU and
// caches off; after that nothing can write back.
static void rv_arm64_flush(uint64_t start, uint64_t end)
{
    uint64_t ctr;
    __asm__ volatile("mrs %0, ctr_el0" : "=r"(ctr));
    uint64_t line = 4ull << ((ctr >> 16) & 0xf);
    for (uint64_t addr = start & ~(line - 1); addr < end; addr += line)
        __asm__ volatile("dc civac, %0" ::"r"(addr) : "memory");
    __asm__ volatile("dsb ish" ::: "memory");
    __asm__ volatile("ic iallu" ::: "memory");
    __asm__ volatile("dsb ish" ::: "memory");
    __asm__ volatile("isb" ::: "memory");
}
#endif

#if defined(__x86_64__)
extern const uint8_t rv_handoff32[];
extern const uint8_t rv_handoff32_end[];
typedef void (*rv_handoff32_fn)(uint64_t entry, uint64_t bootargs, uint64_t base);

// The 64-to-32-bit switch runs in compatibility mode, where only the low
// 32 bits of an address exist, and the firmware may have loaded this image
// above 4 GB; so the switch runs from its own copy on a page below 4 GB.
static efi_status rv_place_handoff32(uint64_t *page_out)
{
    uint64_t size = (uint64_t)(rv_handoff32_end - rv_handoff32);
    if (size > EFI_PAGE_SIZE)
        return EFI_BAD_BUFFER_SIZE;
    uint64_t page = RV_BELOW_4G;
    efi_status status = gBS->allocate_pages(EFI_ALLOCATE_MAX_ADDRESS, EfiLoaderCode, 1, &page);
    if (status != EFI_SUCCESS)
        return status;
    rv_memcpy((void *)page, rv_handoff32, size);
    *page_out = page;
    return EFI_SUCCESS;
}
#endif

static int rv_parse_any(const uint8_t *data, uint64_t size, struct rv_kernel_image *image)
{
    if (rv_parse_elf(data, size, image) == 0)
        return 0;
    return rv_parse_macho(data, size, image);
}

efi_status efi_main(efi_handle image_handle, struct efi_system_table *system_table)
{
    gST = system_table;
    gBS = system_table->boot_services;

    rv_serial_init();
    rv_serial_puts("RVLOADER start\n");
    gBS->set_watchdog_timer(0, 0, 0, 0);

    struct efi_loaded_image_protocol *loaded = 0;
    if (gBS->handle_protocol(image_handle, EFI_LOADED_IMAGE_PROTOCOL_GUID, (void **)&loaded) !=
        EFI_SUCCESS) {
        rv_fail("loaded-image", EFI_NOT_FOUND);
        return EFI_LOAD_ERROR;
    }

    struct efi_simple_file_system_protocol *sfs = 0;
    if (gBS->handle_protocol(loaded->device_handle, EFI_SIMPLE_FILE_SYSTEM_PROTOCOL_GUID,
                             (void **)&sfs) != EFI_SUCCESS) {
        rv_fail("filesystem", EFI_NOT_FOUND);
        return EFI_LOAD_ERROR;
    }
    rv_read_config(sfs);
    rv_set_command_line(loaded);

    static const char paths[] = "\\ravynos\\kernel\0\\ravynos\\kernel.elf\0"
                                "\\kernel.elf\0\\kernel";
    void *file = 0;
    const char *opened = 0;
    for (const char *p = paths; *p != 0; p += rv_strlen(p) + 1) {
        if (rv_open_file(sfs, p, &file) == 0) {
            opened = p;
            break;
        }
    }
    if (!file) {
        rv_fail("kernel-not-found", EFI_NOT_FOUND);
        return EFI_LOAD_ERROR;
    }
    rv_serial_puts("RVLOADER kernel ");
    rv_serial_puts(opened);
    rv_serial_puts("\n");

    uint8_t *data = 0;
    uint64_t size = 0;
    int read_status = rv_read_all(file, &data, &size);
    ((struct efi_file_protocol *)file)->close(file);
    if (read_status != 0) {
        rv_fail("read", EFI_LOAD_ERROR);
        return EFI_LOAD_ERROR;
    }

    struct rv_kernel_image image;
    rv_memset(&image, 0, sizeof(image));
    if (rv_parse_any(data, size, &image) != 0) {
        rv_fail("parse", EFI_UNSUPPORTED);
        return EFI_LOAD_ERROR;
    }
    rv_serial_puts("RVLOADER parsed kind=");
    rv_serial_hex16((uint32_t)image.kind);
    rv_serial_puts(" entry=");
    rv_serial_hex64(image.entry_paddr);
    rv_serial_puts(" base=");
    rv_serial_hex64(image.base_paddr);
    rv_serial_puts("\n");
    if (image.from_fileset) {
        rv_serial_puts("RVLOADER fileset com.apple.kernel\n");
        rv_serial_puts("RVLOADER fileset kexts=");
        rv_serial_hex16(image.fileset_kexts);
        rv_serial_puts("\n");
    }
    // Refuse what boot_args cannot describe before copying anything.
    uint32_t kaddr, ksize;
    if (rv_boot_args_range(&image, &kaddr, &ksize) != 0) {
        rv_fail("boot-args-range", EFI_BAD_BUFFER_SIZE);
        return EFI_LOAD_ERROR;
    }

    efi_status status = rv_alloc_copy(&image, data);
    // Release the file image before the arena claims the pages just past the
    // kernel; the pool block from reading the file often lands there.
    gBS->free_pool(data);
    if (status != EFI_SUCCESS) {
        rv_fail("alloc-copy", status);
        return status;
    }

#if defined(__x86_64__)
    uint64_t handoff32 = 0;
    if (image.kind == RV_KERNEL_MACHO) {
        status = rv_place_handoff32(&handoff32);
        if (status != EFI_SUCCESS) {
            rv_fail("handoff32", status);
            return status;
        }
        rv_serial_puts("RVLOADER image=");
        rv_serial_hex64((uint64_t)(uintptr_t)loaded->image_base);
        rv_serial_puts(" handoff32=");
        rv_serial_hex64(handoff32);
        rv_serial_puts("\n");
    }
#endif

    uint64_t bootargs = 0;
    struct rv_memory_map map;
    rv_memset(&map, 0, sizeof(map));
    status = rv_build_boot_args(&image, &bootargs, &map);
    if (status != EFI_SUCCESS) {
        rv_fail("boot-args", status);
        return status;
    }

    status = rv_exit_boot_services(gBS, image_handle, &map);
    if (status != EFI_SUCCESS) {
        rv_fail("exit-boot-services", status);
        if (map.exit_called)
            rv_halt();
        return status;
    }

#if !defined(__aarch64__)
    struct rv_boot_args *ba = (struct rv_boot_args *)bootargs;
    ba->MemoryMap = (uint32_t)(uintptr_t)map.buf;
    ba->MemoryMapSize = (uint32_t)map.size;
    ba->MemoryMapDescriptorSize = (uint32_t)map.descriptor_size;
    ba->MemoryMapDescriptorVersion = map.descriptor_version;
    ba->PhysicalMemorySize = rv_physical_memory_size(&map);
#else
    struct rv_boot_args *ba = (struct rv_boot_args *)bootargs;
    // arm_vm_init.c takes the memory window as [physBase, physBase + memSize).
    ba->memSize = rv_physical_memory_top(&map) - ba->physBase;
    ba->memSizeActual = ba->memSize;
#endif

    rv_serial_puts("RVLOADER ebs-ok entry=");
    rv_serial_hex64(image.entry_paddr);
    rv_serial_puts(" bootargs=");
    rv_serial_hex64(bootargs);
    rv_serial_puts("\n");

#if defined(__x86_64__)
    if (image.kind == RV_KERNEL_MACHO)
        ((rv_handoff32_fn)handoff32)(image.entry_paddr, bootargs, handoff32);
#elif defined(__aarch64__)
    rv_arm64_flush(image.base_paddr, bootargs + (uint64_t)RV_LOADER_ARENA_PAGES * EFI_PAGE_SIZE);
    if (image.kind == RV_KERNEL_MACHO)
        rv_macho_handoff(image.entry_paddr, bootargs);
#endif
    rv_elf_handoff(image.entry_paddr, bootargs);
    rv_halt();
}
