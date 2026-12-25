// SPDX-License-Identifier: BSD-2-Clause
// Copyright (c) 2026 The ravynOS Authors
#include "acpi.h"
#if defined(__aarch64__)
#include "adt-arm64.h"
#endif
#include "boot_args.h"
#include "cmdline.h"
#include "dtree.h"
#include "efi.h"
#include "kernelimg.h"
#include "memmap.h"
#include "placement.h"
#include "rng.h"
#include "runtime.h"
#include "tsc.h"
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

#if defined(__x86_64__) || defined(__aarch64__)
// Size of a file open for reading, leaving it at offset 0.
static int rv_file_size(void *file, uint64_t *size_out)
{
    struct efi_file_protocol *f = file;
    uint64_t end = 0;
    if (f->set_position(f, UINT64_MAX) != EFI_SUCCESS)
        return -1;
    if (f->get_position(f, &end) != EFI_SUCCESS)
        return -1;
    if (f->set_position(f, 0) != EFI_SUCCESS)
        return -1;
    if (end == 0)
        return -1;
    *size_out = end;
    return 0;
}
#endif

// Reads a whole file into memory the caller already owns: no pool block the
// firmware could place inside the range the arena is about to take.
static int rv_read_into(void *file, void *dst, uint64_t size)
{
    struct efi_file_protocol *f = file;
    efi_uintn remaining = (efi_uintn)size;
    uint8_t *cursor = dst;
    while (remaining) {
        efi_uintn chunk = remaining;
        if (f->read(f, &chunk, cursor) != EFI_SUCCESS)
            return -1;
        if (chunk == 0)
            return -1;
        cursor += chunk;
        remaining -= chunk;
    }
    return 0;
}

// The static trust cache region xnu's load_static_trust_cache() reads
// (bsd/kern/kern_trustcache.c): a trust_cache_offsets_t, {uint32_t num_caches,
// uint32_t offsets[num_caches]} packed (bsd/sys/trust_caches.h), then the
// modules. The loader carries one module, the RVTC image, right after it.
#define RV_TRUST_CACHE_OFFSETS_BYTES 8u
// RVTC v1 holds at most 4096 entries: 64 + 4096 * 32 + 64 bytes.
#define RV_TRUST_CACHE_MAX_BYTES 131200u

// The image is read whole as soon as the file is open, so the handle is closed
// on every path, and copied into the arena once it is laid out.
static uint8_t rv_trust_cache_image[RV_TRUST_CACHE_MAX_BYTES];

// Fills the trust cache region at dst: the offsets table, then the image.
static void rv_place_trust_cache(void *dst, uint64_t size)
{
    uint32_t *offsets = dst;
    offsets[0] = 1;
    offsets[1] = RV_TRUST_CACHE_OFFSETS_BYTES;
    rv_memcpy((uint8_t *)dst + RV_TRUST_CACHE_OFFSETS_BYTES, rv_trust_cache_image, size);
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

static void rv_put(const char *key, uint64_t value)
{
    rv_serial_puts(key);
    rv_serial_hex64(value);
}

#define RV_PAGE_MASK ((uint64_t)EFI_PAGE_SIZE - 1)

// The page-aligned span the image's segments cover.
static int rv_image_span(const struct rv_kernel_image *image, uint64_t *start_out,
                         uint64_t *end_out)
{
    if (image->segment_count == 0)
        return -1;
    uint64_t page_start = UINT64_MAX;
    uint64_t page_end = 0;
    for (uint32_t i = 0; i < image->segment_count; i++) {
        const struct rv_segment *seg = &image->segments[i];
        if (seg->paddr + seg->mem_size < seg->paddr ||
            seg->paddr + seg->mem_size > UINT64_MAX - RV_PAGE_MASK)
            return -1;
        uint64_t start = seg->paddr & ~RV_PAGE_MASK;
        uint64_t end = (seg->paddr + seg->mem_size + RV_PAGE_MASK) & ~RV_PAGE_MASK;
        if (start < page_start)
            page_start = start;
        if (end > page_end)
            page_end = end;
    }
    *start_out = page_start;
    *end_out = page_end;
    return 0;
}

/*
 * Where everything goes (Docs/BootArgs.md, "Placement").
 *
 * Direct: the firmware gives the loader the kernel's own pages and the image
 * and the arena are written where the kernel will find them. That is how the
 * ELF test kernels and the arm64 and riscv64 kernels are loaded.
 *
 * Staged: an x86_64 Mach-O kernel runs at the address it was linked for
 * (kslide 0), and the firmware may still be using part of that range for its
 * own boot-services data. The loader then builds the image and the arena in
 * memory of its own and the hand-off code moves them into place once boot
 * services are gone and paging is off (handoff.S).
 */
struct rv_plan {
    struct rv_kernel_image image;
    uint64_t image_start;
    uint64_t image_end;
    struct rv_arena arena;
    int staged;
    uint64_t stage; // staged: where [image_start, arena.end) is built
};

// The address to write to for something the kernel will read at `final`.
static void *rv_at(const struct rv_plan *plan, uint64_t final)
{
    if (plan->staged)
        return (void *)(uintptr_t)(final - plan->image_start + plan->stage);
    return (void *)(uintptr_t) final;
}

static void rv_copy_segments(const struct rv_plan *plan, const uint8_t *data)
{
    rv_memset(rv_at(plan, plan->image_start), 0, plan->image_end - plan->image_start);
    for (uint32_t i = 0; i < plan->image.segment_count; i++) {
        const struct rv_segment *seg = &plan->image.segments[i];
        rv_memcpy(rv_at(plan, seg->paddr), data + seg->file_offset, seg->file_size);
    }
}

// A copy of the firmware's memory map as it stands, in pool memory the caller
// frees. Nothing here outlives boot services.
static efi_status rv_snapshot(struct rv_memory_map *snap)
{
    for (int attempt = 0; attempt < 4; attempt++) {
        efi_uintn size = 0, key = 0, descriptor_size = 0;
        uint32_t version = 0;
        efi_status status = gBS->get_memory_map(&size, 0, &key, &descriptor_size, &version);
        if (status != EFI_BUFFER_TOO_SMALL || descriptor_size == 0)
            return EFI_LOAD_ERROR;
        // The pool allocation below may split a descriptor or two.
        size += 16 * descriptor_size;
        void *buf = 0;
        status = gBS->allocate_pool(EfiLoaderData, size, &buf);
        if (status != EFI_SUCCESS)
            return status;
        rv_memset(snap, 0, sizeof(*snap));
        snap->buf = buf;
        snap->capacity = size;
        snap->fixed = 1;
        status = rv_memory_map_read(gBS, snap);
        if (status == EFI_SUCCESS)
            return EFI_SUCCESS;
        gBS->free_pool(buf);
        if (status != EFI_BUFFER_TOO_SMALL)
            return status;
    }
    return EFI_BUFFER_TOO_SMALL;
}

/*
 * The memory map on serial, for whoever has to decide where a kernel can go
 * (X1): one line per run of adjacent descriptors with the same type and
 * attributes, at most RV_MMAP_DUMP_LINES of them, and a closing line that
 * says how many descriptors and runs there were, so a truncated dump shows.
 */
#define RV_MMAP_DUMP_LINES 192u

static void rv_dump_memory_map(const struct rv_memory_map *map)
{
    efi_uintn count = rv_memory_map_count(map);
    uint32_t runs = 0;
    uint32_t printed = 0;
    for (efi_uintn i = 0; i < count;) {
        const struct efi_memory_descriptor *d = rv_memory_map_at(map, i);
        uint64_t pages = d->number_of_pages;
        efi_uintn j = i + 1;
        for (; j < count; j++) {
            const struct efi_memory_descriptor *n = rv_memory_map_at(map, j);
            if (n->type != d->type || n->attribute != d->attribute ||
                n->physical_start != d->physical_start + pages * EFI_PAGE_SIZE)
                break;
            pages += n->number_of_pages;
        }
        runs++;
        if (printed < RV_MMAP_DUMP_LINES) {
            rv_serial_puts("RVLOADER mmap type=");
            rv_serial_hex16(d->type);
            rv_put(" start=", d->physical_start);
            rv_put(" pages=", pages);
            rv_put(" attr=", d->attribute);
            rv_serial_puts("\n");
            printed++;
        }
        i = j;
    }
    rv_serial_puts("RVLOADER mmap-end descriptors=");
    rv_serial_hex16((uint32_t)count);
    rv_serial_puts(" runs=");
    rv_serial_hex16(runs);
    rv_serial_puts(" printed=");
    rv_serial_hex16(printed);
    rv_serial_puts(" descriptor-size=");
    rv_serial_hex16((uint32_t)map->descriptor_size);
    rv_serial_puts("\n");
}

/*
 * The device tree (Docs/BootArgs.md, "Device tree"). XNU finds a node's
 * children through the "name" property and treats a node with no properties
 * as a leaf (Kernel/xnu/pexpert/gen/device_tree.c), so every node carries at
 * least that one; the builder adds it. Only facts the loader knows go in.
 *
 * The builder works in storage that is part of the loader image, so building
 * the tree allocates nothing and cannot disturb the memory the kernel is
 * about to be placed in. The hand-off arena is sized from the finished tree;
 * a tree that outgrows the storage is refused, never truncated.
 */
#define RV_DT_STORAGE_WORDS 8192u
#define RV_DT_MAX_NODES 64u
static uint64_t rv_dt_storage[RV_DT_STORAGE_WORDS];

struct rv_tree {
    struct rv_dt dt;
    int root;
    int options;
    int chosen;
    int memory_map;
    int runtime_services;
    int platform;
};

// A blank CHRP v2 NVRAM bank for /chosen/nvram-proxy-data. IONVRAM's CHRP
// handler parses the bank header and the common and system partitions from it
// (IONVRAMCHRPHandler.cpp:415), and without an image it would walk its
// variable regions from a null base. xnu checks each header's checksum and
// the adler32 over everything from the generation field to the bank's end.
#define RV_NVRAM_BANK_SIZE 0x2000u
#define RV_NVRAM_COMMON_SIZE 0x1000u
static uint8_t rv_nvram_bank[RV_NVRAM_BANK_SIZE];

static void rv_nvram_partition(uint8_t *p, uint16_t blocks, const char *name)
{
    uint16_t sum;
    uint32_t i;
    p[0] = 0x5a;
    p[1] = 0;
    p[2] = (uint8_t)blocks;
    p[3] = (uint8_t)(blocks >> 8);
    rv_memset(p + 4, 0, 12);
    for (i = 0; name[i] != '\0' && i < 12; i++)
        p[4 + i] = (uint8_t)name[i];
    sum = p[0];
    for (i = 2; i < 16; i++)
        sum = (uint16_t)(sum + p[i]);
    while (sum > 0xff)
        sum = (uint16_t)((sum & 0xff) + (sum >> 8));
    p[1] = (uint8_t)sum;
}

static uint32_t rv_adler32(const uint8_t *p, uint32_t length)
{
    uint32_t low = 1, high = 0, i;
    for (i = 0; i < length; i++) {
        low = (low + p[i]) % 65521u;
        high = (high + low) % 65521u;
    }
    return (high << 16) | low;
}

static void rv_nvram_blank(void)
{
    const uint16_t bank_blocks = RV_NVRAM_BANK_SIZE / 16u;
    const uint16_t common_blocks = (uint16_t)((16u + RV_NVRAM_COMMON_SIZE) / 16u);
    const uint16_t system_blocks = (uint16_t)(bank_blocks - 2u - common_blocks);
    uint32_t adler;

    rv_memset(rv_nvram_bank, 0, sizeof(rv_nvram_bank));
    rv_nvram_partition(rv_nvram_bank, 2u, "2nvram");
    rv_nvram_partition(rv_nvram_bank + 0x20, common_blocks, "2common");
    rv_nvram_partition(rv_nvram_bank + 0x20 + 16u + RV_NVRAM_COMMON_SIZE, system_blocks, "2system");
    rv_nvram_bank[20] = 1; // generation
    adler = rv_adler32(rv_nvram_bank + 20, RV_NVRAM_BANK_SIZE - 20);
    rv_nvram_bank[16] = (uint8_t)adler;
    rv_nvram_bank[17] = (uint8_t)(adler >> 8);
    rv_nvram_bank[18] = (uint8_t)(adler >> 16);
    rv_nvram_bank[19] = (uint8_t)(adler >> 24);
}

static int rv_tree_begin(struct rv_tree *tree)
{
    rv_dt_init(&tree->dt, rv_dt_storage, sizeof(rv_dt_storage), RV_DT_MAX_NODES);
    tree->root = rv_dt_root(&tree->dt, "/");
    tree->options = rv_dt_node(&tree->dt, tree->root, "options");
    tree->chosen = rv_dt_node(&tree->dt, tree->root, "chosen");
    tree->memory_map = -1;
    tree->runtime_services = -1;
    tree->platform = -1;
    if (tree->root < 0 || tree->options < 0 || tree->chosen < 0)
        return -1;
#if defined(__x86_64__)
    static const char compatible_acpi[] = "ACPI\0ravynos,vm";
    static const char compatible_plain[] = "ravynos,vm";
    int acpi = rv_acpi_present(gST);
    if (rv_dt_prop(&tree->dt, tree->root, "compatible", acpi ? compatible_acpi : compatible_plain,
                   acpi ? sizeof(compatible_acpi) : sizeof(compatible_plain)) != 0)
        return -1;
#elif !defined(__aarch64__)
    // (arm64 names the root once it knows whether the firmware described an
    // RVVIRT machine: rv_tree_arm64.)
    if (rv_dt_string(&tree->dt, tree->root, "compatible", "ravynos,vm") != 0)
        return -1;
#endif
    if (rv_dt_string(&tree->dt, tree->chosen, "boot-args", rv_command_line) != 0)
        return -1;
    // NVRAM geometry and contents for IONVRAM's CHRP handler (IONVRAM.cpp:1304
    // reads these from /chosen). Open Firmware Macs pass them from boot; the
    // blank bank gives the handler an empty variable store.
    rv_nvram_blank();
    if (rv_dt_u32(&tree->dt, tree->chosen, "nvram-bank-size", RV_NVRAM_BANK_SIZE) != 0 ||
        rv_dt_u32(&tree->dt, tree->chosen, "nvram-bank-count", 1u) != 0 ||
        rv_dt_u32(&tree->dt, tree->chosen, "nvram-current-bank", 0u) != 0 ||
        rv_dt_prop(&tree->dt, tree->chosen, "nvram-proxy-data", rv_nvram_bank,
                   sizeof(rv_nvram_bank)) != 0)
        return -1;
    return 0;
}

#if defined(__aarch64__)
// EFI_DTB_TABLE_GUID b1b621d5-f19c-41a5-830b-d9152c69aae0, as stored.
static const uint8_t rv_dtb_guid[16] = {0xd5, 0x21, 0xb6, 0xb1, 0x9c, 0xf1, 0xa5, 0x41,
                                        0x83, 0x0b, 0xd9, 0x15, 0x2c, 0x69, 0xaa, 0xe0};

static const void *rv_firmware_dtb(void)
{
    const struct efi_configuration_table *tables = gST->configuration_table;
    efi_uintn count = tables != 0 ? gST->number_of_table_entries : 0;
    for (efi_uintn i = 0; i < count; i++) {
        uint32_t same = 1;
        for (uint32_t b = 0; b < 16; b++)
            same &= tables[i].guid[b] == rv_dtb_guid[b];
        if (same)
            return tables[i].table;
    }
    return 0;
}

static int rv_boot_args_have(const char *word)
{
    uint64_t n = rv_strlen(word);
    for (uint64_t i = 0; rv_command_line[i] != 0; i++) {
        if (i != 0 && rv_command_line[i - 1] != ' ')
            continue;
        uint64_t k = 0;
        while (k < n && rv_command_line[i + k] == word[k])
            k++;
        if (k == n)
            return 1;
    }
    return 0;
}

/*
 * The RVVIRT Apple device tree (design-arm64-board.md 4.3) when the firmware
 * publishes QEMU virt's FDT (it does with -machine virt,acpi=off). Without
 * one the tree keeps the minimal shape the arm64 test kernels check.
 * *rvvirt says which was built.
 */
static int rv_tree_arm64(struct rv_tree *tree, int *rvvirt)
{
    struct rv_dt *dt = &tree->dt;
    const void *blob = rv_firmware_dtb();
    *rvvirt = 0;
    if (blob == 0) {
        rv_serial_puts("RVLOADER fdt none\n");
        return rv_dt_string(dt, tree->root, "compatible", "ravynos,vm");
    }
    struct rv_fdt fdt;
    // The table holds the blob and nothing says how big it may be; the
    // header's totalsize bounds every read, so 16 MiB is only a ceiling.
    if (rv_fdt_open(&fdt, blob, 16ull << 20) != 0) {
        rv_serial_puts("RVLOADER ERR fdt header\n");
        return -1;
    }
    static struct rv_arm64_platform platform;
    int err = rv_arm64_platform_from_fdt(&fdt, &platform);
    if (err == RV_ARM64_FDT_SMP)
        rv_serial_puts("RVLOADER ERR the RVVIRT board boots one CPU only (QEMU -smp 1)\n");
    if (err != RV_ARM64_FDT_OK) {
        rv_serial_puts("RVLOADER ERR fdt platform=");
        rv_serial_hex16((uint32_t)err);
        rv_serial_puts("\n");
        return -1;
    }
    // Four independent draws fill the 256 bytes arm64 xnu asks for. Each
    // must find a firmware or CPU source, as the one x86_64 draw must: a
    // failed draw leaves its 64 bytes zero, and QEMU's /chosen rng-seed only
    // covers the first 32 bytes, so it is mixed in but never stands in for
    // a draw.
    static uint8_t seed[RV_ADT_SEED_LENGTH];
    uint32_t sources = 0;
    int draw_failed = 0;
    for (uint32_t at = 0; at < RV_ADT_SEED_LENGTH; at += RV_RANDOM_SEED_LENGTH) {
        uint32_t draw = rv_random_seed(gBS, seed + at);
        if (draw == 0)
            draw_failed = 1;
        sources |= draw;
    }
    for (uint32_t i = 0; i < platform.fdt_seed_len; i++)
        seed[i] ^= platform.fdt_seed[i];
    if (platform.fdt_seed_len != 0)
        sources |= 0x100u; // QEMU's /chosen rng-seed, mixed in
    rv_serial_puts("RVLOADER random-seed sources=");
    rv_serial_hex16(sources);
    rv_serial_puts("\n");
    if (draw_failed) {
        rv_serial_puts("RVLOADER ERR random-seed\n");
        return -1;
    }
    uint64_t cntfrq = 0;
    __asm__ volatile("mrs %0, cntfrq_el0" : "=r"(cntfrq));
    int debug_enabled = rv_boot_args_have("debug=");
    if (rv_adt_arm64_build(dt, tree->root, tree->chosen, &platform, (uint32_t)cntfrq, seed,
                           debug_enabled) != 0)
        return -1;
    // /chosen/memory-map: {physical address, length} as two 64-bit words
    // (DTMemoryMapRange); filled in once the arena is laid out.
    static const uint64_t no_range[2] = {0, 0};
    tree->memory_map = rv_dt_node(dt, tree->chosen, "memory-map");
    if (tree->memory_map < 0 ||
        rv_dt_prop(dt, tree->memory_map, "DeviceTree", no_range, sizeof(no_range)) != 0)
        return -1;
    rv_put("RVLOADER adt rvvirt soc-base=", platform.soc_base);
    rv_put(" gicd=", platform.gicd);
    rv_put(" uart=", platform.uart);
    rv_put(" cntfrq=", cntfrq);
    rv_serial_puts(debug_enabled ? " debug-enabled=1\n" : " debug-enabled=0\n");
    *rvvirt = 1;
    return 0;
}
#endif

static int rv_tree_cpus(struct rv_tree *tree)
{
#if defined(__x86_64__)
    // XNU takes the processors from the MADT and has no use for a firmware DT.
    (void)tree;
    return 0;
#else
    int cpus = rv_dt_node(&tree->dt, tree->root, "cpus");
    int cpu = rv_dt_node(&tree->dt, cpus, "cpu@0");
    if (cpus < 0 || cpu < 0)
        return -1;
    if (rv_dt_u32(&tree->dt, cpu, "reg", 0) != 0 ||
        rv_dt_string(&tree->dt, cpu, "device_type", "cpu") != 0)
        return -1;
    return 0;
#endif
}

#if defined(__x86_64__)
/*
 * What the loader has to read from the firmware while boot services still
 * run, for the x86_64 tree: the firmware's identity, its configuration tables
 * (ACPI, SMBIOS and the rest), a random seed, and the plan for measuring the
 * time-stamp counter.
 */
#define RV_MAX_CONFIG_TABLES 32u
#define RV_VENDOR_CHARS 64u

struct rv_firmware {
    efi_char16 vendor[RV_VENDOR_CHARS];
    uint32_t vendor_bytes; // with the terminating NUL
    uint32_t revision;
    uint32_t table_count;
    struct efi_configuration_table tables[RV_MAX_CONFIG_TABLES];
    uint8_t seed[RV_RANDOM_SEED_LENGTH];
    uint64_t initial_tsc;
    struct rv_tsc_plan tsc;
};

static void rv_firmware_read(struct rv_firmware *fw)
{
    uint32_t n = 0;
    if (gST->firmware_vendor != 0)
        for (; n + 1 < RV_VENDOR_CHARS && gST->firmware_vendor[n] != 0; n++)
            fw->vendor[n] = gST->firmware_vendor[n];
    fw->vendor[n] = 0;
    fw->vendor_bytes = (n + 1) * (uint32_t)sizeof(efi_char16);
    fw->revision = gST->firmware_revision;

    const struct efi_configuration_table *tables = gST->configuration_table;
    efi_uintn count = tables != 0 ? gST->number_of_table_entries : 0;
    fw->table_count = 0;
    for (efi_uintn i = 0; i < count && fw->table_count < RV_MAX_CONFIG_TABLES; i++)
        fw->tables[fw->table_count++] = tables[i];
    rv_serial_puts("RVLOADER firmware revision=");
    rv_serial_hex16(fw->revision);
    rv_serial_puts(" tables=");
    rv_serial_hex16((uint32_t)count);
    rv_serial_puts(" recorded=");
    rv_serial_hex16(fw->table_count);
    rv_serial_puts("\n");
}

// A GUID the way the registry writes it: three little-endian fields, then
// eight bytes in order.
static void rv_guid_string(const uint8_t *guid, char *out)
{
    static const char digits[] = "0123456789ABCDEF";
    static const uint8_t order[16] = {3, 2, 1, 0, 5, 4, 7, 6, 8, 9, 10, 11, 12, 13, 14, 15};
    uint32_t o = 0;
    for (uint32_t i = 0; i < 16; i++) {
        if (i == 4 || i == 6 || i == 8 || i == 10)
            out[o++] = '-';
        out[o++] = digits[guid[order[i]] >> 4];
        out[o++] = digits[guid[order[i]] & 0xf];
    }
    out[o] = '\0';
}

// The names boot loaders for XNU give the tables an operating system looks
// for first.
static const char *rv_table_alias(const char *guid)
{
    static const char *const known[][2] = {
        {"8868E871-E4F1-11D3-BC22-0080C73C8881", "ACPI_20"},
        {"EB9D2D30-2D88-11D3-9A16-0090273FC14D", "ACPI"},
        {"EB9D2D31-2D88-11D3-9A16-0090273FC14D", "SMBIOS"},
        {"F2FD1544-9794-4A2C-992E-E5BBCF20E394", "SMBIOS3"},
    };
    for (uint32_t i = 0; i < sizeof(known) / sizeof(known[0]); i++)
        if (rv_streq(guid, known[i][0]))
            return known[i][1];
    return 0;
}

static int rv_tree_x86_64(struct rv_tree *tree, const struct rv_firmware *fw)
{
    struct rv_dt *dt = &tree->dt;

    if (rv_dt_prop(dt, tree->chosen, "random-seed", fw->seed, RV_RANDOM_SEED_LENGTH) != 0)
        return -1;
    // /chosen/memory-map: one property per range of loader memory, {physical
    // address, length}: RAMDisk and TrustCache are filled in once the arena is
    // laid out. There is no DeviceTree entry (ADR-161): IODeviceTreeAlloc reads
    // it as two vm_offset_t (iokit/Kernel/IODeviceTreeSupport.cpp:124) but
    // accepts only an 8-byte property (:189-192), so on x86_64 it took
    // {paddr | size << 32, the next property's bytes} and ml_static_mfree freed
    // live kernel memory. Without the entry xnu keeps the flattened tree, which
    // load_static_trust_cache reads; the tree's arena pages are never reused.
    tree->memory_map = rv_dt_node(dt, tree->chosen, "memory-map");
    if (tree->memory_map < 0)
        return -1;

    int efi = rv_dt_node(dt, tree->root, "efi");
    if (efi < 0 || rv_dt_prop(dt, efi, "firmware-vendor", fw->vendor, fw->vendor_bytes) != 0 ||
        rv_dt_u32(dt, efi, "firmware-revision", fw->revision) != 0 ||
        rv_dt_string(dt, efi, "firmware-abi", "EFI64") != 0)
        return -1;
    // The runtime services table's virtual address exists only after
    // SetVirtualAddressMap.
    tree->runtime_services = rv_dt_node(dt, efi, "runtime-services");
    if (tree->runtime_services < 0 || rv_dt_u64(dt, tree->runtime_services, "table", 0) != 0)
        return -1;

    int tables = rv_dt_node(dt, efi, "configuration-table");
    if (tables < 0)
        return -1;
    for (uint32_t i = 0; i < fw->table_count; i++) {
        char name[40];
        rv_guid_string(fw->tables[i].guid, name);
        int node = rv_dt_node(dt, tables, name);
        if (node < 0 || rv_dt_prop(dt, node, "guid", fw->tables[i].guid, 16) != 0 ||
            rv_dt_u64(dt, node, "table", (uint64_t)(uintptr_t)fw->tables[i].table) != 0)
            return -1;
        const char *alias = rv_table_alias(name);
        if (alias != 0 && rv_dt_string(dt, node, "alias", alias) != 0)
            return -1;
    }

    // /efi/platform: the two frequencies are measured after ExitBootServices.
    tree->platform = rv_dt_node(dt, efi, "platform");
    if (tree->platform < 0 || rv_dt_u64(dt, tree->platform, "FSBFrequency", 0) != 0 ||
        rv_dt_u64(dt, tree->platform, "TSCFrequency", 0) != 0 ||
        rv_dt_u64(dt, tree->platform, "InitialTSC", fw->initial_tsc) != 0)
        return -1;
    if (fw->tsc.art_hz != 0 && rv_dt_u64(dt, tree->platform, "ARTFrequency", fw->tsc.art_hz) != 0)
        return -1;
    return 0;
}

static void rv_cpu_report(void)
{
    uint32_t a, b, c, d;
    char vendor[13];
    __asm__ volatile("cpuid" : "=a"(a), "=b"(b), "=c"(c), "=d"(d) : "a"(0), "c"(0));
    uint32_t max_leaf = a;
    uint32_t words[3] = {b, d, c};
    for (uint32_t i = 0; i < 12; i++)
        vendor[i] = (char)(words[i / 4] >> (8 * (i % 4)));
    vendor[12] = '\0';
    __asm__ volatile("cpuid" : "=a"(a), "=b"(b), "=c"(c), "=d"(d) : "a"(1), "c"(0));
    rv_serial_puts("RVLOADER cpu vendor=");
    rv_serial_puts(vendor);
    rv_serial_puts(" signature=");
    rv_serial_hex16(a);
    rv_serial_puts(" max-leaf=");
    rv_serial_hex16(max_leaf);
    rv_serial_puts(" hypervisor=");
    rv_serial_hex16((c >> 31) & 1);
    rv_serial_puts("\n");
}

/*
 * XNU builds its first page tables in the memory straight above
 * kaddr + ksize before it has read the memory map (osfmk/i386/i386_init.c,
 * Idle_PTs_init and physmap_init: 506 pages, a few for the double map, and
 * one or two for every gigabyte of physical address space). The loader does
 * not own that memory, but it checks that the firmware keeps nothing there
 * for good.
 */
#define RV_XNU_BOOTSTRAP_PAGES 1024u

static uint64_t rv_bootstrap_bytes(const struct rv_memory_map *map)
{
    uint64_t gigabytes = (rv_physical_memory_top(map) >> 30) + 1;
    return (RV_XNU_BOOTSTRAP_PAGES + 2 * gigabytes) * EFI_PAGE_SIZE;
}

static void rv_placement_report(const char *what, const struct rv_plan *plan,
                                const struct rv_placement *place)
{
    static const char *const kinds[] = {"free", "reclaim", "blocked"};
    rv_serial_puts(what);
    rv_serial_puts(kinds[place->kind]);
    rv_put(" start=", plan->image_start);
    rv_put(" end=", plan->arena.end);
    if (place->kind == RV_PLACEMENT_BLOCKED) {
        rv_put(" at=", place->blocked_at);
        rv_serial_puts(" type=");
        rv_serial_hex16(place->blocked_type);
    }
    else {
        rv_put(" free-pages=", place->free_pages);
        rv_put(" reclaim-pages=", place->reclaim_pages);
    }
    rv_serial_puts("\n");
}

// Takes the free pages of [start, end) from the firmware, so nothing it
// allocates from here on can land in the kernel's range.
static efi_status rv_reserve_free(const struct rv_memory_map *snap, uint64_t start, uint64_t end)
{
    for (efi_uintn i = 0; i < rv_memory_map_count(snap); i++) {
        const struct efi_memory_descriptor *d = rv_memory_map_at(snap, i);
        if (d->type != EfiConventionalMemory)
            continue;
        uint64_t lo = d->physical_start;
        uint64_t hi = lo + d->number_of_pages * EFI_PAGE_SIZE;
        if (lo < start)
            lo = start;
        if (hi > end)
            hi = end;
        if (lo >= hi)
            continue;
        uint64_t addr = lo;
        efi_status status = gBS->allocate_pages(EFI_ALLOCATE_ADDRESS, EfiLoaderData,
                                                (hi - lo) / EFI_PAGE_SIZE, &addr);
        if (status != EFI_SUCCESS)
            return status;
    }
    return EFI_SUCCESS;
}

extern const uint8_t rv_handoff32[];
extern const uint8_t rv_handoff32_end[];

// handoff.S: one record of the list the hand-off code works through.
struct rv_move {
    uint32_t dst;
    uint32_t src;
    uint32_t length;
    uint32_t zero;
};
typedef void (*rv_handoff32_fn)(uint64_t entry, uint64_t bootargs, uint64_t base, uint64_t moves);
#define RV_HANDOFF_MOVES_OFFSET 2048u

// The 64-to-32-bit switch runs in compatibility mode, where only the low
// 32 bits of an address exist, and the firmware may have loaded this image
// above 4 GB; so the switch runs from its own copy on a page below 4 GB. The
// second half of the page holds the move list.
static efi_status rv_place_handoff32(uint64_t *page_out)
{
    uint64_t size = (uint64_t)(rv_handoff32_end - rv_handoff32);
    if (size > RV_HANDOFF_MOVES_OFFSET)
        return EFI_BAD_BUFFER_SIZE;
    uint64_t page = RV_BELOW_4G;
    efi_status status = gBS->allocate_pages(EFI_ALLOCATE_MAX_ADDRESS, EfiLoaderCode, 1, &page);
    if (status != EFI_SUCCESS)
        return status;
    rv_memset((void *)page, 0, EFI_PAGE_SIZE);
    rv_memcpy((void *)page, rv_handoff32, size);
    *page_out = page;
    return EFI_SUCCESS;
}

static int rv_overlaps(uint64_t a, uint64_t a_end, uint64_t b, uint64_t b_end)
{
    return a < b_end && b < a_end;
}

/*
 * Staged placement, before ExitBootServices: refuse a range the firmware
 * keeps, take what is free in it, and only then allocate the stage and the
 * hand-off page, which the firmware therefore cannot put inside the range.
 */
static efi_status rv_stage(struct rv_plan *plan, const struct rv_memory_map *snap,
                           uint64_t *handoff32)
{
    struct rv_placement place;
    rv_placement_check(snap, plan->image_start, plan->arena.end + rv_bootstrap_bytes(snap), &place);
    if (place.kind == RV_PLACEMENT_BLOCKED) {
        rv_placement_report("RVLOADER ERR placement ", plan, &place);
        return EFI_LOAD_ERROR;
    }
    rv_placement_report("RVLOADER placement ", plan, &place);
    efi_status status = rv_reserve_free(snap, plan->image_start, plan->arena.end);
    if (status != EFI_SUCCESS)
        return status;

    uint64_t bytes = plan->arena.end - plan->image_start;
    uint64_t stage = RV_BELOW_4G;
    status = gBS->allocate_pages(EFI_ALLOCATE_MAX_ADDRESS, EfiLoaderData, EFI_SIZE_TO_PAGES(bytes),
                                 &stage);
    if (status != EFI_SUCCESS)
        return status;
    status = rv_place_handoff32(handoff32);
    if (status != EFI_SUCCESS)
        return status;
    if (rv_overlaps(stage, stage + bytes, plan->image_start, plan->arena.end) ||
        rv_overlaps(*handoff32, *handoff32 + EFI_PAGE_SIZE, plan->image_start, plan->arena.end))
        return EFI_LOAD_ERROR;
    plan->stage = stage;
    rv_put("RVLOADER stage=", stage);
    rv_put(" bytes=", bytes);
    rv_serial_puts("\n");
    return EFI_SUCCESS;
}

/*
 * After ExitBootServices, for a kernel entered the way XNU is: give the
 * firmware's runtime regions their place in the kernel's address space and
 * tell the firmware (runtime.h). Fills the fields of boot_args that describe
 * the result. Nothing may call a runtime service through the system table
 * after this; the kernel does, through the new addresses.
 */
static int rv_runtime_handoff(const struct rv_plan *plan, struct rv_memory_map *map,
                              struct rv_boot_args *ba, struct rv_tree *tree)
{
    struct rv_runtime_window window = {
        .phys = plan->arena.runtime,
        .pages = plan->arena.runtime_pages,
        .virt = RV_KERNEL_BASE_X86_64 + plan->arena.runtime,
    };
    if (rv_runtime_assign(map, &window) != 0) {
        rv_put("RVLOADER ERR runtime-window pages=", window.pages);
        rv_put(" needed=", rv_runtime_pages(map));
        rv_serial_puts("\n");
        return -1;
    }
    // The firmware rewrites the system table's pointers during the call, so
    // the addresses the kernel needs are worked out first.
    struct efi_runtime_services *rt = gST->runtime_services;
    uint64_t cfg_physical = (uint64_t)(uintptr_t)gST->configuration_table;
    uint64_t cfg_count = gST->number_of_table_entries;
    uint64_t system_table = rv_runtime_virtual(map, (uint64_t)(uintptr_t)gST);
    uint64_t runtime_table = rv_runtime_virtual(map, (uint64_t)(uintptr_t)rt);
    if (system_table == 0 || runtime_table == 0) {
        rv_put("RVLOADER ERR runtime-tables system=", (uint64_t)(uintptr_t)gST);
        rv_put(" runtime=", (uint64_t)(uintptr_t)rt);
        rv_serial_puts("\n");
        return -1;
    }
    efi_status status = rv_set_virtual_address_map(rt, map);
    if (status != EFI_SUCCESS) {
        rv_fail("set-virtual-address-map", status);
        return -1;
    }
    // R1 (Docs/design/w2d/design-platform-kexts.md 9): XNU counts the MADT
    // processors before efi_init maps the runtime regions, reading the system
    // table and configuration table through the static map at the low 32 bits
    // of their new addresses. Put the post-SVAM tables at the physical pages
    // those addresses name so that read finds them.
    uint64_t window_bytes = (uint64_t)window.pages * EFI_PAGE_SIZE;
    uint64_t est_pa = (uint32_t)system_table;
    uint64_t est_size = sizeof(*gST);
    if (est_pa < window.phys || est_pa + est_size > window.phys + window_bytes) {
        rv_fail("runtime-table-window", EFI_BAD_BUFFER_SIZE);
        return -1;
    }
    rv_memcpy(rv_at(plan, est_pa), gST, est_size);
    uint64_t cfg = (uint64_t)(uintptr_t)gST->configuration_table;
    if (cfg >= RV_KERNEL_BASE_X86_64) {
        uint64_t cfg_pa = cfg & (0x40000000ull - 1);
        uint64_t cfg_size = cfg_count * sizeof(struct efi_configuration_table);
        if (cfg_pa < window.phys || cfg_pa + cfg_size > window.phys + window_bytes) {
            rv_fail("runtime-cfg-window", EFI_BAD_BUFFER_SIZE);
            return -1;
        }
        rv_memcpy(rv_at(plan, cfg_pa), (const void *)(uintptr_t)cfg_physical, cfg_size);
    }
    for (efi_uintn i = 0; i < rv_memory_map_count(map); i++) {
        const struct efi_memory_descriptor *d = rv_memory_map_at(map, i);
        if ((d->attribute & EFI_MEMORY_RUNTIME) == 0)
            continue;
        rv_serial_puts("RVLOADER rt type=");
        rv_serial_hex16(d->type);
        rv_put(" phys=", d->physical_start);
        rv_put(" pages=", d->number_of_pages);
        rv_put(" virt=", d->virtual_start);
        rv_serial_puts("\n");
    }
    rv_serial_puts("RVLOADER svam-ok regions=");
    rv_serial_hex16(window.regions);
    rv_put(" pages=", window.used);
    rv_put(" window=", window.virt);
    rv_put(" window-pages=", window.pages);
    rv_put(" system-table=", system_table);
    rv_put(" runtime-services=", runtime_table);
    rv_serial_puts("\n");

    ba->efiRuntimeServicesPageStart = (uint32_t)(window.phys / EFI_PAGE_SIZE);
    ba->efiRuntimeServicesPageCount = (uint32_t)window.pages;
    ba->efiRuntimeServicesVirtualPageStart = window.virt / EFI_PAGE_SIZE;
    // XNU reads this through its static map (address | KERNEL_BASE), so the
    // field carries the low half of the table's new virtual address.
    ba->efiSystemTable = (uint32_t)system_table;
    if (rv_dt_set_u64(&tree->dt, tree->runtime_services, "table", runtime_table) != 0)
        return -1;
    return 0;
}

// Runtime regions the firmware adds between the snapshot and the final map.
#define RV_RUNTIME_SLACK_PAGES 64u
#endif

// Descriptors the loader's own allocations may add between the snapshot the
// arena is sized from and the map ExitBootServices accepts.
#define RV_MAP_SLACK_DESCRIPTORS 64u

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

static int rv_parse_any(const uint8_t *data, uint64_t size, struct rv_kernel_image *image)
{
    if (rv_parse_elf(data, size, image) == 0)
        return 0;
    return rv_parse_macho(data, size, image);
}

// The part of boot_args that does not depend on the final memory map.
static void rv_boot_args_begin(const struct rv_plan *plan, struct rv_boot_args *ba)
{
    ba->Version = RV_BOOT_ARGS_VERSION;
    ba->Revision = RV_BOOT_ARGS_REVISION;
    for (uint32_t i = 0; i < sizeof(rv_command_line) && i < RV_BOOT_LINE_LENGTH; i++)
        ba->CommandLine[i] = rv_command_line[i];
#if defined(__aarch64__)
    ba->physBase = plan->image.base_paddr;
    ba->virtBase = plan->image.base_vaddr;
    // A whole 16 KiB kernel page past the arena (efi_main sizes it so).
    ba->topOfKernelData = plan->arena.end;
#else
    ba->efiMode = RV_BOOT_ARGS_EFIMODE64;
    // kaddr is the lowest segment's physical address and ksize reaches the end
    // of the arena, so XNU's first free page is the one after the loader's
    // last (BUG-25). kslide stays zero: the image is where it was linked.
    ba->kaddr = (uint32_t)plan->image.base_paddr;
    ba->ksize = (uint32_t)(plan->arena.end - plan->image.base_paddr);
    // A kernel collection names its own header region so xnu can read the
    // prelink info from the mapped collection; a bare kernel has none.
    if (plan->image.from_fileset)
        ba->KC_hdrs_vaddr = plan->image.kc_hdrs_paddr;
    ba->bootMemStart = plan->arena.base;
    ba->bootMemSize = plan->arena.end - plan->arena.base;
    // Until SetVirtualAddressMap says otherwise the table is where the
    // firmware built it; the field cannot name a table above 4 GB and stays
    // zero then.
    uint32_t system_table = 0;
    if (rv_phys32((uint64_t)(uintptr_t)gST, &system_table) == 0)
        ba->efiSystemTable = system_table;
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
#endif
    // S04: boot_args.Video is the firmware's GOP mode, read while boot services
    // and the protocol are still there.
    rv_video_init(gBS, ba);
}

efi_status efi_main(efi_handle image_handle, struct efi_system_table *system_table)
{
#if defined(__x86_64__)
    static struct rv_firmware fw;
    // As early as the loader can read it: XNU counts time from this value
    // (osfmk/i386/tsc.c, tsc_at_boot).
    fw.initial_tsc = rv_rdtsc();
#endif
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

    // Each list ends with an empty string, the loop's stop.
    static const char paths[] = "\\ravynos\\kernelcache\0\\ravynos\\kernel\0"
                                "\\ravynos\\kernel.elf\0\\kernel.elf\0\\kernel\0";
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

    // An optional RAM disk for the kernel to mount as root: read directly into
    // its place in the arena once that exists, so no pool block can sit there.
    void *ramdisk_file = 0;
    uint64_t ramdisk_size = 0;
#if defined(__x86_64__) || defined(__aarch64__)
    static const char ramdisk_paths[] = "\\ravynos\\ramdisk.dmg\0\\ramdisk.dmg\0";
    const char *ramdisk_opened = 0;
    for (const char *p = ramdisk_paths; *p != 0; p += rv_strlen(p) + 1) {
        if (rv_open_file(sfs, p, &ramdisk_file) == 0) {
            ramdisk_opened = p;
            break;
        }
    }
    if (ramdisk_file) {
        rv_serial_puts("RVLOADER ramdisk ");
        rv_serial_puts(ramdisk_opened);
        if (rv_file_size(ramdisk_file, &ramdisk_size) != 0 || ramdisk_size > 0xffffffffull) {
            rv_serial_puts("\n");
            ((struct efi_file_protocol *)ramdisk_file)->close(ramdisk_file);
            rv_fail("ramdisk-size", EFI_BAD_BUFFER_SIZE);
            return EFI_LOAD_ERROR;
        }
        rv_put(" size=", ramdisk_size);
        rv_serial_puts("\n");
    }
#endif

    // An optional static trust cache (ADR-161): a signed RVTC image built
    // with the kernel. The loader does not judge it; RavynImage4 checks its
    // signature when xnu's load_static_trust_cache() hands it over, and a
    // refused one stops the boot there.
    uint64_t trust_cache_size = 0;
    int have_trust_cache = 0;
#if defined(__x86_64__) || defined(__aarch64__)
    void *trust_cache_file = 0;
    static const char trust_cache_path[] = "\\ravynos\\trustcache.img";
    if (rv_open_file(sfs, trust_cache_path, &trust_cache_file) == 0) {
        if (rv_file_size(trust_cache_file, &trust_cache_size) != 0 || trust_cache_size == 0 ||
            trust_cache_size > RV_TRUST_CACHE_MAX_BYTES) {
            ((struct efi_file_protocol *)trust_cache_file)->close(trust_cache_file);
            rv_fail("trust-cache-size", EFI_BAD_BUFFER_SIZE);
            return EFI_LOAD_ERROR;
        }
        int tc_status = rv_read_into(trust_cache_file, rv_trust_cache_image, trust_cache_size);
        ((struct efi_file_protocol *)trust_cache_file)->close(trust_cache_file);
        if (tc_status != 0) {
            rv_fail("trust-cache-read", EFI_LOAD_ERROR);
            return EFI_LOAD_ERROR;
        }
        have_trust_cache = 1;
        rv_serial_puts("RVLOADER trust cache ");
        rv_serial_puts(trust_cache_path);
        rv_put(" size=", trust_cache_size);
        rv_serial_puts("\n");
    }
#endif

    static struct rv_plan plan;
    rv_memset(&plan, 0, sizeof(plan));
    if (rv_parse_any(data, size, &plan.image) != 0) {
        rv_fail("parse", EFI_UNSUPPORTED);
        return EFI_LOAD_ERROR;
    }
    rv_serial_puts("RVLOADER parsed kind=");
    rv_serial_hex16((uint32_t)plan.image.kind);
    rv_serial_puts(" entry=");
    rv_serial_hex64(plan.image.entry_paddr);
    rv_serial_puts(" base=");
    rv_serial_hex64(plan.image.base_paddr);
    rv_serial_puts("\n");
    if (plan.image.from_fileset) {
        rv_serial_puts("RVLOADER fileset com.apple.kernel\n");
        rv_serial_puts("RVLOADER fileset kexts=");
        rv_serial_hex16(plan.image.fileset_kexts);
        rv_serial_puts("\n");
        rv_serial_puts("RVLOADER kc hdr=");
        rv_serial_hex64(plan.image.kc_hdrs_paddr);
        rv_serial_puts(" members=");
        rv_serial_hex16(plan.image.fileset_members);
        rv_serial_puts(" prelink=");
        rv_serial_hex64(plan.image.prelink_paddr);
        rv_serial_puts("+");
        rv_serial_hex64(plan.image.prelink_size);
        rv_serial_puts(" linkedit=");
        rv_serial_hex64(plan.image.linkedit_paddr);
        rv_serial_puts("+");
        rv_serial_hex64(plan.image.linkedit_size);
        rv_serial_puts("\n");
    }
    // Refuse what boot_args cannot describe before copying anything.
    uint32_t kaddr, ksize;
    if (rv_boot_args_range(&plan.image, &kaddr, &ksize) != 0 ||
        rv_image_span(&plan.image, &plan.image_start, &plan.image_end) != 0) {
        rv_fail("boot-args-range", EFI_BAD_BUFFER_SIZE);
        return EFI_LOAD_ERROR;
    }

    // The tree, from what the firmware can tell the loader now.
    static struct rv_tree tree;
    int tree_ok = rv_tree_begin(&tree) == 0;
#if defined(__x86_64__)
    int xnu_entry = plan.image.kind == RV_KERNEL_MACHO;
    rv_cpu_report();
    rv_firmware_read(&fw);
    uint32_t seed_sources = rv_random_seed(gBS, fw.seed);
    rv_serial_puts("RVLOADER random-seed sources=");
    rv_serial_hex16(seed_sources);
    rv_serial_puts("\n");
    if (seed_sources == 0) {
        // XNU panics without a seed and a made-up one would be worse.
        rv_fail("random-seed", EFI_UNSUPPORTED);
        return EFI_LOAD_ERROR;
    }
    rv_tsc_plan(gST, &fw.tsc);
    tree_ok = tree_ok && rv_tree_x86_64(&tree, &fw) == 0;
    // xnu reads RAMDisk as two uintptr_t: base and size (IOKitBSDInit.cpp).
    static const uint64_t ramdisk_zero[2] = {0, 0};
    if (tree_ok && ramdisk_size != 0 &&
        rv_dt_prop(&tree.dt, tree.memory_map, "RAMDisk", ramdisk_zero, sizeof(ramdisk_zero)) != 0)
        tree_ok = 0;
    // load_static_trust_cache() reads TrustCache as a DTTrustCacheRange,
    // {vm_offset_t paddr, size_t length} (bsd/sys/trust_caches.h).
    static const uint64_t trust_cache_zero[2] = {0, 0};
    if (tree_ok && trust_cache_size != 0 &&
        rv_dt_prop(&tree.dt, tree.memory_map, "TrustCache", trust_cache_zero,
                   sizeof(trust_cache_zero)) != 0)
        tree_ok = 0;
#else
    tree_ok = tree_ok && rv_dt_string(&tree.dt, tree.chosen, "firmware-vendor", "ravynOS") == 0;
#endif
#if defined(__aarch64__)
    int rvvirt = 0;
    tree_ok = tree_ok && rv_tree_arm64(&tree, &rvvirt) == 0;
    static const uint64_t ramdisk_zero64[2] = {0, 0};
    if (tree_ok && rvvirt && ramdisk_size != 0 &&
        rv_dt_prop(&tree.dt, tree.memory_map, "RAMDisk", ramdisk_zero64, sizeof(ramdisk_zero64)) !=
            0)
        tree_ok = 0;
    // The trust cache rides on the RVVIRT board only (ADR-169): the same
    // {u64 paddr, u64 length} DTTrustCacheRange as on x86_64.
    if (tree_ok && trust_cache_size != 0 &&
        (!rvvirt || rv_dt_prop(&tree.dt, tree.memory_map, "TrustCache", ramdisk_zero64,
                               sizeof(ramdisk_zero64)) != 0))
        tree_ok = 0;
    if (!rvvirt)
#endif
        tree_ok = tree_ok && rv_tree_cpus(&tree) == 0;
    uint32_t tree_size = tree_ok ? rv_dt_size(&tree.dt) : 0;
    if (tree_size == 0) {
        rv_fail("device-tree", EFI_BAD_BUFFER_SIZE);
        return EFI_LOAD_ERROR;
    }

    // The arena is sized from what goes into it: the tree, the memory map as
    // it stands plus room for what the loader's own allocations add, and, for
    // XNU, a page of address space for every page of runtime region.
    struct rv_memory_map snap;
    efi_status status = rv_snapshot(&snap);
    if (status != EFI_SUCCESS) {
        rv_fail("memory-map", status);
        return status;
    }
    rv_dump_memory_map(&snap);
    uint64_t runtime_pages = 0;
#if defined(__x86_64__)
    if (xnu_entry)
        runtime_pages = rv_runtime_pages(&snap) + RV_RUNTIME_SLACK_PAGES;
#endif
    uint64_t map_bytes = snap.size + RV_MAP_SLACK_DESCRIPTORS * snap.descriptor_size;
    uint64_t trust_cache_bytes =
        trust_cache_size != 0 ? RV_TRUST_CACHE_OFFSETS_BYTES + trust_cache_size : 0;
#if defined(__aarch64__)
    // XNU maps a RAMDisk root in kernel pages, 16 KiB on arm64 (mockfs).
    const uint64_t ramdisk_align = 0x4000;
#else
    const uint64_t ramdisk_align = EFI_PAGE_SIZE;
#endif
    if (rv_arena_layout_aligned(plan.image_end, tree_size, map_bytes, ramdisk_size, ramdisk_align,
                                trust_cache_bytes, runtime_pages, &plan.arena) != 0) {
        gBS->free_pool(snap.buf);
        rv_fail("arena", EFI_BAD_BUFFER_SIZE);
        return EFI_LOAD_ERROR;
    }
#if defined(__aarch64__)
    // arm_vm_physmap_init (arm_vm_init.c, ARM_LARGE_MEMORY) maps the physical
    // aperture in two runs, each moved up to agree with its physical address
    // modulo 32 MiB, and asserts they end within physBase + memSize from a
    // randomly slid start. That holds when topOfKernelData lies at least
    // 32 MiB above the kernel's lowest page, so the arena reaches that far
    // (the extra pages are reserved with it and stay unused) and ends on a
    // 16 KiB kernel page.
    {
        uint64_t floor = plan.image.base_paddr + 0x2000000ull;
        uint64_t end = (plan.arena.end + 0x3fffull) & ~0x3fffull;
        plan.arena.end = end > floor ? end : floor;
    }
#endif
    rv_put("RVLOADER arena base=", plan.arena.base);
    rv_put(" device-tree=", plan.arena.device_tree);
    rv_put(" memory-map=", plan.arena.memory_map);
    rv_put(" ramdisk=", plan.arena.ramdisk);
    rv_put(" ramdisk-pages=", plan.arena.ramdisk_pages);
    rv_put(" trust-cache=", plan.arena.trust_cache);
    rv_put(" runtime=", plan.arena.runtime);
    rv_put(" end=", plan.arena.end);
    rv_serial_puts("\n");

#if defined(__x86_64__)
    uint64_t handoff32 = 0;
    if (xnu_entry) {
        plan.staged = 1;
        status = rv_stage(&plan, &snap, &handoff32);
        gBS->free_pool(snap.buf);
        if (status != EFI_SUCCESS) {
            rv_fail("placement", status);
            return status;
        }
        rv_put("RVLOADER image=", (uint64_t)(uintptr_t)loaded->image_base);
        rv_put(" handoff32=", handoff32);
        rv_serial_puts("\n");
        rv_memset((void *)(uintptr_t)plan.stage, 0, plan.arena.end - plan.image_start);
        rv_copy_segments(&plan, data);
        gBS->free_pool(data);
        if (ramdisk_file) {
            struct efi_file_protocol *rf = ramdisk_file;
            int rd_status = rv_read_into(rf, rv_at(&plan, plan.arena.ramdisk), ramdisk_size);
            rf->close(ramdisk_file);
            if (rd_status != 0) {
                rv_fail("ramdisk-read", EFI_LOAD_ERROR);
                return EFI_LOAD_ERROR;
            }
        }
        if (have_trust_cache)
            rv_place_trust_cache(rv_at(&plan, plan.arena.trust_cache), trust_cache_size);
    }
#endif
    if (!plan.staged) {
        gBS->free_pool(snap.buf);
        uint64_t addr = plan.image_start;
        status = gBS->allocate_pages(EFI_ALLOCATE_ADDRESS, EfiLoaderCode,
                                     (plan.image_end - plan.image_start) / EFI_PAGE_SIZE, &addr);
        if (status == EFI_SUCCESS)
            rv_copy_segments(&plan, data);
        // Release the file image before the arena claims the pages just past
        // the kernel; the pool block from reading the file often lands there.
        gBS->free_pool(data);
        if (status != EFI_SUCCESS) {
            rv_fail("alloc-copy", status);
            return status;
        }
        // Loader data: XNU treats usable memory below kaddr + ksize as taken
        // whatever its type (osfmk/i386/i386_vm_init.c; arm64 goes by
        // topOfKernelData), and can free the device tree's pages later, which
        // it could not do with memory typed for runtime services.
        addr = plan.arena.base;
        status = gBS->allocate_pages(EFI_ALLOCATE_ADDRESS, EfiLoaderData,
                                     (plan.arena.end - plan.arena.base) / EFI_PAGE_SIZE, &addr);
        if (status != EFI_SUCCESS) {
            rv_fail("boot-args", status);
            return status;
        }
        rv_memset((void *)(uintptr_t)plan.arena.base, 0, plan.arena.end - plan.arena.base);
        if (ramdisk_file) {
            struct efi_file_protocol *rf = ramdisk_file;
            int rd_status = rv_read_into(rf, (void *)(uintptr_t)plan.arena.ramdisk, ramdisk_size);
            rf->close(ramdisk_file);
            if (rd_status != 0) {
                rv_fail("ramdisk-read", EFI_LOAD_ERROR);
                return EFI_LOAD_ERROR;
            }
        }
        if (have_trust_cache)
            rv_place_trust_cache((void *)(uintptr_t)plan.arena.trust_cache, trust_cache_size);
    }

    struct rv_boot_args *ba = rv_at(&plan, plan.arena.boot_args);
    rv_boot_args_begin(&plan, ba);
#if defined(__aarch64__)
    // S04: the kernel reads the tree through its own virtual base.
    ba->deviceTreeP = ba->virtBase + (plan.arena.device_tree - ba->physBase);
#else
    ba->deviceTreeP = (uint32_t)plan.arena.device_tree;
#endif
    ba->deviceTreeLength = tree_size;
#if defined(__aarch64__)
    if (rvvirt) {
        const uint64_t tree_range[2] = {plan.arena.device_tree, tree_size};
        if (rv_dt_set(&tree.dt, tree.memory_map, "DeviceTree", tree_range, sizeof(tree_range)) !=
            0) {
            rv_fail("device-tree-range", EFI_BAD_BUFFER_SIZE);
            return EFI_LOAD_ERROR;
        }
        if (ramdisk_size != 0) {
            // ADR-130's rule on arm64 too: mdevadd registers whole pages.
            const uint64_t ramdisk_range[2] = {plan.arena.ramdisk,
                                               plan.arena.ramdisk_pages * EFI_PAGE_SIZE};
            if (rv_dt_set(&tree.dt, tree.memory_map, "RAMDisk", ramdisk_range,
                          sizeof(ramdisk_range)) != 0) {
                rv_fail("ramdisk-range", EFI_BAD_BUFFER_SIZE);
                return EFI_LOAD_ERROR;
            }
        }
        if (trust_cache_size != 0) {
            // The exact length, as on x86_64 (ADR-161). It lies above the
            // kernel, past segLOWEST: a DEVELOPMENT kernel accepts that
            // (arm_vm_init.c), a RELEASE one would panic (ADR-169).
            const uint64_t trust_cache_range[2] = {plan.arena.trust_cache, trust_cache_bytes};
            if (rv_dt_set(&tree.dt, tree.memory_map, "TrustCache", trust_cache_range,
                          sizeof(trust_cache_range)) != 0) {
                rv_fail("trust-cache-range", EFI_BAD_BUFFER_SIZE);
                return EFI_LOAD_ERROR;
            }
            rv_put("RVLOADER trust cache range paddr=", plan.arena.trust_cache);
            rv_put(" length=", trust_cache_bytes);
            rv_serial_puts(" modules=1\n");
        }
    }
#endif
#if defined(__x86_64__)
    if (ramdisk_size != 0) {
        // xnu's mdevadd registers whole pages and mockfs reports that size, so
        // hand it the padded region; the arena zero-fills the tail of the page.
        const uint64_t ramdisk_range[2] = {plan.arena.ramdisk,
                                           plan.arena.ramdisk_pages * EFI_PAGE_SIZE};
        if (rv_dt_set(&tree.dt, tree.memory_map, "RAMDisk", ramdisk_range, sizeof(ramdisk_range)) !=
            0) {
            rv_fail("ramdisk-range", EFI_BAD_BUFFER_SIZE);
            return EFI_LOAD_ERROR;
        }
    }
    if (trust_cache_size != 0) {
        // The exact length: xnu hands the module everything from its offset to
        // the end of the range, and RVTC refuses trailing bytes.
        const uint64_t trust_cache_range[2] = {plan.arena.trust_cache, trust_cache_bytes};
        if (rv_dt_set(&tree.dt, tree.memory_map, "TrustCache", trust_cache_range,
                      sizeof(trust_cache_range)) != 0) {
            rv_fail("trust-cache-range", EFI_BAD_BUFFER_SIZE);
            return EFI_LOAD_ERROR;
        }
        rv_put("RVLOADER trust cache range paddr=", plan.arena.trust_cache);
        rv_put(" length=", trust_cache_bytes);
        rv_serial_puts(" modules=1\n");
    }
#endif

    // The map the kernel receives is the one ExitBootServices accepts, read
    // straight into its place in the arena, which cannot grow.
    struct rv_memory_map map;
    rv_memset(&map, 0, sizeof(map));
    map.buf = rv_at(&plan, plan.arena.memory_map);
    map.capacity = plan.arena.memory_map_pages * EFI_PAGE_SIZE;
    map.fixed = 1;
    status = rv_exit_boot_services(gBS, image_handle, &map);
    if (status != EFI_SUCCESS) {
        rv_fail("exit-boot-services", status);
        if (map.exit_called)
            rv_halt();
        return status;
    }
    // Boot services are gone: from here on a failure can only stop.

#if defined(__x86_64__)
    if (plan.staged) {
        struct rv_placement place;
        rv_placement_check(&map, plan.image_start, plan.arena.end + rv_bootstrap_bytes(&map),
                           &place);
        if (place.kind == RV_PLACEMENT_BLOCKED) {
            rv_placement_report("RVLOADER ERR placement ", &plan, &place);
            rv_halt();
        }
    }
    struct rv_tsc_result tsc;
    if (rv_tsc_calibrate(&fw.tsc, &tsc) != 0) {
        rv_fail("tsc-calibrate", (efi_status)fw.tsc.source);
        rv_halt();
    }
    rv_serial_puts("RVLOADER tsc source=");
    rv_serial_hex16((uint32_t)tsc.source);
    rv_put(" hz=", tsc.tsc_hz);
    rv_serial_puts(" error-ppm=");
    rv_serial_hex16(tsc.tsc_error_ppm);
    rv_put(" bus-hz=", tsc.bus_hz);
    rv_serial_puts(" bus-error-ppm=");
    rv_serial_hex16(tsc.bus_error_ppm);
    rv_put(" initial=", fw.initial_tsc);
    rv_serial_puts("\n");
    if (rv_dt_set_u64(&tree.dt, tree.platform, "FSBFrequency", tsc.bus_hz) != 0 ||
        rv_dt_set_u64(&tree.dt, tree.platform, "TSCFrequency", tsc.tsc_hz) != 0) {
        rv_fail("device-tree-platform", EFI_BAD_BUFFER_SIZE);
        rv_halt();
    }
    ba->FSBFrequency = tsc.bus_hz;
    if (xnu_entry && rv_runtime_handoff(&plan, &map, ba, &tree) != 0)
        rv_halt();
#endif

#if defined(__aarch64__)
    // arm_vm_init.c takes the memory window as [physBase, physBase + memSize).
    ba->memSize = rv_physical_memory_top(&map) - ba->physBase;
    ba->memSizeActual = ba->memSize;
#else
    ba->MemoryMap = (uint32_t)plan.arena.memory_map;
    ba->MemoryMapSize = (uint32_t)map.size;
    ba->MemoryMapDescriptorSize = (uint32_t)map.descriptor_size;
    ba->MemoryMapDescriptorVersion = map.descriptor_version;
    ba->PhysicalMemorySize = rv_physical_memory_size(&map);
#endif

    if (rv_dt_build(&tree.dt, rv_at(&plan, plan.arena.device_tree),
                    (uint32_t)(plan.arena.device_tree_pages * EFI_PAGE_SIZE)) != tree_size) {
        rv_fail("device-tree-build", EFI_BAD_BUFFER_SIZE);
        rv_halt();
    }

    uint64_t bootargs = plan.arena.boot_args;
    rv_serial_puts("RVLOADER ebs-ok entry=");
    rv_serial_hex64(plan.image.entry_paddr);
    rv_serial_puts(" bootargs=");
    rv_serial_hex64(bootargs);
    rv_serial_puts("\n");

#if defined(__x86_64__)
    if (plan.staged) {
        struct rv_move *moves = (struct rv_move *)(uintptr_t)(handoff32 + RV_HANDOFF_MOVES_OFFSET);
        moves[0].dst = (uint32_t)plan.image_start;
        moves[0].src = (uint32_t)plan.stage;
        moves[0].length = (uint32_t)(plan.arena.end - plan.image_start);
        moves[0].zero = 0;
        moves[1].length = 0;
        ((rv_handoff32_fn)handoff32)(plan.image.entry_paddr, bootargs, handoff32,
                                     (uint64_t)(uintptr_t)moves);
    }
#elif defined(__aarch64__)
    rv_arm64_flush(plan.image.base_paddr, plan.arena.end);
    if (plan.image.kind == RV_KERNEL_MACHO)
        rv_macho_handoff(plan.image.entry_paddr, bootargs);
#endif
    rv_elf_handoff(plan.image.entry_paddr, bootargs);
    rv_halt();
}
