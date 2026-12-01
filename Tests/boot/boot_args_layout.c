// SPDX-License-Identifier: BSD-2-Clause
// Copyright (c) 2026 The ravynOS Authors
//
// S04: Boot/include/boot_args.h is the loader's and the test kernel's copy of
// XNU's x86_64 boot_args (pexpert/pexpert/i386/boot.h). Every field must sit
// at XNU's offset with XNU's size, or the kernel reads the wrong bytes; the
// compiler checks each with _Static_assert, so this file only has to compile.
// The arm64 layout (pexpert/pexpert/arm64/boot.h) has no copy yet (WP1.2).
#include <stddef.h>
#include <stdint.h>

#include "boot_args.h"
#include "pexpert/i386/boot.h"

#define SAME(rv, xnu, field)                                                                       \
    _Static_assert(offsetof(rv, field) == offsetof(xnu, field), #field " offset");                 \
    _Static_assert(sizeof(((rv *)0)->field) == sizeof(((xnu *)0)->field), #field " size")

_Static_assert(sizeof(struct rv_boot_args) == sizeof(boot_args), "boot_args size");
_Static_assert(sizeof(struct rv_boot_video_v1) == sizeof(Boot_VideoV1), "Boot_VideoV1 size");
_Static_assert(sizeof(struct rv_boot_video) == sizeof(Boot_Video), "Boot_Video size");
_Static_assert(RV_BOOT_LINE_LENGTH == BOOT_LINE_LENGTH, "BOOT_LINE_LENGTH");
_Static_assert(RV_BOOT_ARGS_VERSION == kBootArgsVersion2, "kBootArgsVersion2");
_Static_assert(RV_BOOT_ARGS_EFIMODE64 == kBootArgsEfiMode64, "kBootArgsEfiMode64");

SAME(struct rv_boot_args, boot_args, Revision);
SAME(struct rv_boot_args, boot_args, Version);
SAME(struct rv_boot_args, boot_args, efiMode);
SAME(struct rv_boot_args, boot_args, debugMode);
SAME(struct rv_boot_args, boot_args, flags);
SAME(struct rv_boot_args, boot_args, CommandLine);
SAME(struct rv_boot_args, boot_args, MemoryMap);
SAME(struct rv_boot_args, boot_args, MemoryMapSize);
SAME(struct rv_boot_args, boot_args, MemoryMapDescriptorSize);
SAME(struct rv_boot_args, boot_args, MemoryMapDescriptorVersion);
SAME(struct rv_boot_args, boot_args, VideoV1);
SAME(struct rv_boot_args, boot_args, deviceTreeP);
SAME(struct rv_boot_args, boot_args, deviceTreeLength);
SAME(struct rv_boot_args, boot_args, kaddr);
SAME(struct rv_boot_args, boot_args, ksize);
SAME(struct rv_boot_args, boot_args, efiRuntimeServicesPageStart);
SAME(struct rv_boot_args, boot_args, efiRuntimeServicesPageCount);
SAME(struct rv_boot_args, boot_args, efiRuntimeServicesVirtualPageStart);
SAME(struct rv_boot_args, boot_args, efiSystemTable);
SAME(struct rv_boot_args, boot_args, kslide);
SAME(struct rv_boot_args, boot_args, performanceDataStart);
SAME(struct rv_boot_args, boot_args, performanceDataSize);
SAME(struct rv_boot_args, boot_args, keyStoreDataStart);
SAME(struct rv_boot_args, boot_args, keyStoreDataSize);
SAME(struct rv_boot_args, boot_args, bootMemStart);
SAME(struct rv_boot_args, boot_args, bootMemSize);
SAME(struct rv_boot_args, boot_args, PhysicalMemorySize);
SAME(struct rv_boot_args, boot_args, FSBFrequency);
SAME(struct rv_boot_args, boot_args, pciConfigSpaceBaseAddress);
SAME(struct rv_boot_args, boot_args, pciConfigSpaceStartBusNumber);
SAME(struct rv_boot_args, boot_args, pciConfigSpaceEndBusNumber);
SAME(struct rv_boot_args, boot_args, csrActiveConfig);
SAME(struct rv_boot_args, boot_args, csrCapabilities);
SAME(struct rv_boot_args, boot_args, boot_SMC_plimit);
SAME(struct rv_boot_args, boot_args, bootProgressMeterStart);
SAME(struct rv_boot_args, boot_args, bootProgressMeterEnd);
SAME(struct rv_boot_args, boot_args, Video);
SAME(struct rv_boot_args, boot_args, apfsDataStart);
SAME(struct rv_boot_args, boot_args, apfsDataSize);
SAME(struct rv_boot_args, boot_args, KC_hdrs_vaddr);
SAME(struct rv_boot_args, boot_args, arvRootHashStart);
SAME(struct rv_boot_args, boot_args, arvRootHashSize);
SAME(struct rv_boot_args, boot_args, arvManifestStart);
SAME(struct rv_boot_args, boot_args, arvManifestSize);
SAME(struct rv_boot_args, boot_args, bsARVRootHashStart);
SAME(struct rv_boot_args, boot_args, bsARVRootHashSize);
SAME(struct rv_boot_args, boot_args, bsARVManifestStart);
SAME(struct rv_boot_args, boot_args, bsARVManifestSize);
SAME(struct rv_boot_args, boot_args, __reserved4);
SAME(struct rv_boot_video_v1, Boot_VideoV1, v_display);
SAME(struct rv_boot_video_v1, Boot_VideoV1, v_rowBytes);
SAME(struct rv_boot_video_v1, Boot_VideoV1, v_width);
SAME(struct rv_boot_video_v1, Boot_VideoV1, v_height);
SAME(struct rv_boot_video_v1, Boot_VideoV1, v_depth);
SAME(struct rv_boot_video, Boot_Video, v_display);
SAME(struct rv_boot_video, Boot_Video, v_rowBytes);
SAME(struct rv_boot_video, Boot_Video, v_width);
SAME(struct rv_boot_video, Boot_Video, v_height);
SAME(struct rv_boot_video, Boot_Video, v_depth);
SAME(struct rv_boot_video, Boot_Video, v_rotate);
SAME(struct rv_boot_video, Boot_Video, v_resv_byte);
SAME(struct rv_boot_video, Boot_Video, v_resv);
SAME(struct rv_boot_video, Boot_Video, v_baseAddr);
