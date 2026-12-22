/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The ravynOS Authors */
/*
 * Clean-room declaration of the dyld section lookup (ADR-102). mach-o/getsect.h
 * ships with cctools, which is not vendored; arm64 pthread.c includes it for
 * getsectiondata and libmalloc's has_section.c for struct section_64.
 */
#ifndef RV_GETSECT_H
#define RV_GETSECT_H

#include <mach-o/loader.h>

uint8_t *getsectiondata(const struct mach_header *mhp, const char *segname, const char *sectname,
                        unsigned long *size);

/* The 64-bit Mach-O form os/linker_set.h calls on LP64 targets (Apple's
 * dyld API; cctools is not vendored, so the prototype is declared here). */
uint8_t *getsectdatafromheader_64(const struct mach_header_64 *mhp, const char *segname,
                                  const char *sectname, uint64_t *size);

#endif
