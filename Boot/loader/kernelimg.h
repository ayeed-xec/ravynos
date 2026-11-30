// SPDX-License-Identifier: BSD-2-Clause
// Copyright (c) 2026 The ravynOS Authors
#ifndef RV_LOADER_KERNELIMG_H
#define RV_LOADER_KERNELIMG_H

#include <stdint.h>

#define RV_MAX_SEGMENTS 32

// boot_args holds kaddr and ksize in 32-bit fields: no loaded image may end
// above this physical address.
#define RV_PHYS_LIMIT_32 0x100000000ull

// mach-o/loader.h: the header fields this loader checks and the cputype of the
// image it can run. The host-side parser test uses the same constants.
#define RV_MACHO_FILETYPE_EXEC 2u
#if defined(__x86_64__)
#define RV_MACHO_CPU_HOST 0x01000007u
#elif defined(__riscv)
#define RV_MACHO_CPU_HOST 0u
#else
#define RV_MACHO_CPU_HOST 0x0100000cu
#endif

enum rv_kernel_kind { RV_KERNEL_ELF = 1, RV_KERNEL_MACHO = 2 };

struct rv_segment {
    uint64_t paddr;
    uint64_t file_offset;
    uint64_t file_size;
    uint64_t mem_size;
};

struct rv_kernel_image {
    int kind;
    uint64_t entry_paddr;
    uint64_t base_paddr;
    uint64_t end_paddr;
    uint32_t segment_count;
    struct rv_segment segments[RV_MAX_SEGMENTS];
};

int rv_parse_elf(const uint8_t *data, uint64_t size, struct rv_kernel_image *image);
int rv_parse_macho(const uint8_t *data, uint64_t size, struct rv_kernel_image *image);

#endif
