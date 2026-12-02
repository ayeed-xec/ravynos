// SPDX-License-Identifier: BSD-2-Clause
// Copyright (c) 2026 The ravynOS Authors
#ifndef RV_LOADER_MEMMAP_H
#define RV_LOADER_MEMMAP_H

#include "efi.h"

// The UEFI memory map the kernel receives: the exact map whose key
// ExitBootServices accepted, in a buffer below 4 GB that outlives boot
// services (boot_args.MemoryMap is a 32-bit physical address).
struct rv_memory_map {
    struct efi_memory_descriptor *buf;
    efi_uintn capacity;
    efi_uintn size;
    efi_uintn key;
    efi_uintn descriptor_size;
    uint32_t descriptor_version;
    // The map may be preset by the loader into an arena it owns (BUG-25), in
    // which case it is fixed: the buffer is inside ksize and must not move.
    int fixed;
    // Set once ExitBootServices has been called, successfully or not. From
    // then on only GetMemoryMap may be called (UEFI 2.10, 7.4), so a failure
    // must not return into the firmware.
    int exit_called;
};

efi_status rv_exit_boot_services(struct efi_boot_services *bs, efi_handle image,
                                 struct rv_memory_map *map);

// S04: PhysicalMemorySize is every byte the firmware describes as usable
// memory, summed from the map that was handed to the kernel.
uint64_t rv_physical_memory_size(const struct rv_memory_map *map);

// End of the same memory: arm64's memSize is the span from physBase up to it.
uint64_t rv_physical_memory_top(const struct rv_memory_map *map);

#endif
