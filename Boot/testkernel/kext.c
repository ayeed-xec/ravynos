// SPDX-License-Identifier: BSD-2-Clause
// Copyright (c) 2026 The ravynOS Authors
//
// WP1.10: the kext member of a boot collection. Nothing maps or starts it; it
// exists so a collection carries a member that is a real MH_BUNDLE, the
// filetype `clang -bundle` produces, next to the kernel.
#include <stdint.h>

uint32_t rv_testkext_marker = 0x4b455854u;
