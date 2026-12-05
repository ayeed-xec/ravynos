// SPDX-License-Identifier: BSD-2-Clause
// Copyright (c) 2026 The ravynOS Authors
#ifndef RV_LOADER_VIDEO_H
#define RV_LOADER_VIDEO_H

#include <stdint.h>

#include "boot_args.h"
#include "efi.h"

// S04: boot_args.Video names the firmware's framebuffer, so the kernel can
// draw before a driver matches (S22). The UEFI side is one GOP mode; it is
// copied into a plain struct here so the conversion is testable on the host.
struct rv_gop_mode {
    uint64_t base;
    uint32_t width;
    uint32_t height;
    uint32_t pixels_per_scan_line;
    uint32_t pixel_format; // enum efi_graphics_pixel_format
    uint32_t red_mask_size;
    uint32_t green_mask_size;
    uint32_t blue_mask_size;
    uint32_t reserved_mask_size;
};

struct rv_video_mode {
    uint64_t base;
    uint32_t display; // GRAPHICS_MODE, as boot_args carries it
    uint32_t row_bytes;
    uint32_t width;
    uint32_t height;
    uint32_t depth; // bits per pixel
};

// Convert one GOP mode into what boot_args carries. Returns 1 when the kernel
// can draw into the framebuffer as described, 0 when the firmware only blits
// (PixelBltOnly), describes no mode, or names no framebuffer.
int rv_video_from_gop(const struct rv_gop_mode *gop, struct rv_video_mode *out);

// Look the GOP up through the firmware's boot services and fill
// boot_args.Video (VideoV1 too on the x86_64 layout). Prints what was handed
// over, including why nothing was. Returns 1 when a mode was recorded.
int rv_video_init(struct efi_boot_services *bs, struct rv_boot_args *ba);

#endif
