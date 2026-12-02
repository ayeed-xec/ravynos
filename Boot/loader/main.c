// SPDX-License-Identifier: BSD-2-Clause
// Copyright (c) 2026 The ravynOS Authors
#include "boot_args.h"
#include "dtree.h"
#include "efi.h"
#include "kernelimg.h"
#include "memmap.h"
#include "util.h"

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

static const char rv_command_line[] = "rvynos w1-harness debug=0x14e";

// XNU finds a node's children through the "name" property and treats a node
// with no properties as a leaf (Kernel/xnu/pexpert/gen/device_tree.c:138-228),
// so every node below carries at least one property. Only facts the loader
// knows go in: no /memory node, because x86_64 XNU takes memory from
// boot_args.MemoryMap, and no timebase, because the loader cannot read one.
static efi_status rv_build_device_tree(struct rv_boot_args *ba)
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
    if (size == 0)
        return EFI_BAD_BUFFER_SIZE;
    uint64_t pages = (size + EFI_PAGE_SIZE - 1) / EFI_PAGE_SIZE;
    uint64_t addr = RV_BELOW_4G;
    efi_status status = gBS->allocate_pages(EFI_ALLOCATE_MAX_ADDRESS, EfiLoaderData, pages, &addr);
    if (status != EFI_SUCCESS)
        return status;
    rv_memset((void *)addr, 0, pages * EFI_PAGE_SIZE);
    if (rv_dt_build(&dt, (void *)addr, (uint32_t)(pages * EFI_PAGE_SIZE)) != size)
        return EFI_BAD_BUFFER_SIZE;
    ba->deviceTreeP = (uint32_t)addr;
    ba->deviceTreeLength = size;
    return EFI_SUCCESS;
}

static efi_status rv_build_boot_args(struct rv_kernel_image *image, uint64_t *bootargs_out)
{
    uint32_t kaddr, ksize, system_table;
    if (rv_boot_args_range(image, &kaddr, &ksize) != 0)
        return EFI_BAD_BUFFER_SIZE;
    if (rv_phys32((uint64_t)(uintptr_t)gST, &system_table) != 0)
        return EFI_UNSUPPORTED;

    uint64_t ba_addr = RV_BELOW_4G;
    efi_status status =
        gBS->allocate_pages(EFI_ALLOCATE_MAX_ADDRESS, EfiRuntimeServicesData, 1, &ba_addr);
    if (status != EFI_SUCCESS)
        return status;
    rv_memset((void *)ba_addr, 0, EFI_PAGE_SIZE);

    struct rv_boot_args *ba = (struct rv_boot_args *)ba_addr;
    ba->Version = RV_BOOT_ARGS_VERSION;
    ba->Revision = RV_BOOT_ARGS_REVISION;
    ba->efiMode = RV_BOOT_ARGS_EFIMODE64;
    ba->debugMode = 0;
    ba->flags = 0;
    for (uint32_t i = 0; i < sizeof(rv_command_line) && i < RV_BOOT_LINE_LENGTH; i++)
        ba->CommandLine[i] = rv_command_line[i];
    ba->kaddr = kaddr;
    ba->ksize = ksize;
    ba->efiSystemTable = system_table;
    ba->kslide = 0;

    efi_status dt_status = rv_build_device_tree(ba);
    if (dt_status != EFI_SUCCESS)
        return dt_status;

    *bootargs_out = ba_addr;
    return EFI_SUCCESS;
}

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
    // Refuse what boot_args cannot describe before copying anything.
    uint32_t kaddr, ksize;
    if (rv_boot_args_range(&image, &kaddr, &ksize) != 0) {
        rv_fail("boot-args-range", EFI_BAD_BUFFER_SIZE);
        return EFI_LOAD_ERROR;
    }

    efi_status status = rv_alloc_copy(&image, data);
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
    status = rv_build_boot_args(&image, &bootargs);
    if (status != EFI_SUCCESS) {
        rv_fail("boot-args", status);
        return status;
    }

    struct rv_memory_map map;
    rv_memset(&map, 0, sizeof(map));
    status = rv_exit_boot_services(gBS, image_handle, &map);
    if (status != EFI_SUCCESS) {
        rv_fail("exit-boot-services", status);
        if (map.exit_called)
            rv_halt();
        return status;
    }

    struct rv_boot_args *ba = (struct rv_boot_args *)bootargs;
    ba->MemoryMap = (uint32_t)(uintptr_t)map.buf;
    ba->MemoryMapSize = (uint32_t)map.size;
    ba->MemoryMapDescriptorSize = (uint32_t)map.descriptor_size;
    ba->MemoryMapDescriptorVersion = map.descriptor_version;

    rv_serial_puts("RVLOADER ebs-ok entry=");
    rv_serial_hex64(image.entry_paddr);
    rv_serial_puts(" bootargs=");
    rv_serial_hex64(bootargs);
    rv_serial_puts("\n");

#if defined(__x86_64__)
    if (image.kind == RV_KERNEL_MACHO)
        ((rv_handoff32_fn)handoff32)(image.entry_paddr, bootargs, handoff32);
#else
    if (image.kind == RV_KERNEL_MACHO)
        rv_macho_handoff(image.entry_paddr, bootargs);
#endif
    rv_elf_handoff(image.entry_paddr, bootargs);
    rv_halt();
}
