// SPDX-License-Identifier: BSD-2-Clause
// Copyright (c) 2026 The ravynOS Authors

#ifndef RAVYNOS_KEYMGR_GLOBALS_H
#define RAVYNOS_KEYMGR_GLOBALS_H

#include <stddef.h>

__attribute__((visibility("hidden"))) void *keymgr_globals(size_t size, void (*init)(void *));

#endif
