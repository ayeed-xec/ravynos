// SPDX-License-Identifier: BSD-2-Clause
// Copyright (c) 2026 The ravynOS Authors
//
// WP1.10: the kext member of a boot collection, started by the test kernel
// through _PrelinkKmodInfo (L1): kmod_info.start returns a magic value so the
// kernel can tell its code ran, and its kmod_info is the record the builder
// and xnu read a kext member through (kmod.h, #pragma pack(4)).
#include <stdint.h>

#pragma pack(push, 4)
struct rv_kmod_info {
    struct rv_kmod_info *next;
    int32_t info_version;
    uint32_t id;
    char name[64];
    char version[64];
    int32_t reference_count;
    void *reference_list;
    uint64_t address;
    uint64_t size;
    uint64_t hdr_size;
    void *start;
    void *stop;
};
#pragma pack(pop)
_Static_assert(sizeof(struct rv_kmod_info) == 196, "kmod_info layout");

#define RV_TESTKEXT_START_OK 0x52564b43

static int rv_testkext_start(struct rv_kmod_info *kmod, void *data)
{
    (void)kmod;
    (void)data;
    return RV_TESTKEXT_START_OK;
}

struct rv_kmod_info kmod_info = {
    .next = 0,
    .info_version = 1,
    .id = 0,
    .name = "org.ravynos.testkext",
    .version = "1.0",
    .reference_count = 0,
    .reference_list = 0,
    .address = 0,
    .size = 0,
    .hdr_size = 0,
    .start = rv_testkext_start,
    .stop = 0,
};

uint32_t rv_testkext_marker = 0x4b455854u;
