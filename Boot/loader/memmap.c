// SPDX-License-Identifier: BSD-2-Clause
// Copyright (c) 2026 The ravynOS Authors
#include "memmap.h"

#define RV_BELOW_4G 0xffffffffull
#define RV_MEMORY_MAP_SLACK 8
#define RV_EXIT_BOOT_ATTEMPTS 8

// Allocating the buffer adds descriptors to the map it is meant to hold, so it
// is sized with slack; a failed ExitBootServices may grow the map again, and
// by then the slack is all there is.
static efi_status rv_memory_map_grow(struct efi_boot_services *bs, struct rv_memory_map *map,
                                     efi_uintn needed)
{
    if (map->buf) {
        bs->free_pages((uint64_t)(uintptr_t)map->buf, EFI_SIZE_TO_PAGES(map->capacity));
        map->buf = 0;
        map->capacity = 0;
    }
    efi_uintn bytes = needed + map->descriptor_size * RV_MEMORY_MAP_SLACK;
    uint64_t pages = EFI_SIZE_TO_PAGES(bytes);
    uint64_t addr = RV_BELOW_4G;
    efi_status status =
        bs->allocate_pages(EFI_ALLOCATE_MAX_ADDRESS, EfiRuntimeServicesData, pages, &addr);
    if (status != EFI_SUCCESS)
        return status;
    map->buf = (struct efi_memory_descriptor *)(uintptr_t)addr;
    map->capacity = pages * EFI_PAGE_SIZE;
    return EFI_SUCCESS;
}

efi_status rv_exit_boot_services(struct efi_boot_services *bs, efi_handle image,
                                 struct rv_memory_map *map)
{
    for (int attempt = 0; attempt < RV_EXIT_BOOT_ATTEMPTS; attempt++) {
        map->size = map->capacity;
        efi_status status = bs->get_memory_map(&map->size, map->buf, &map->key,
                                               &map->descriptor_size, &map->descriptor_version);
        if (status == EFI_BUFFER_TOO_SMALL && !map->exit_called) {
            status = rv_memory_map_grow(bs, map, map->size);
            if (status != EFI_SUCCESS)
                return status;
            continue;
        }
        if (status != EFI_SUCCESS)
            return status;
        status = bs->exit_boot_services(image, map->key);
        map->exit_called = 1;
        if (status != EFI_INVALID_PARAMETER)
            return status;
    }
    return EFI_INVALID_PARAMETER;
}
