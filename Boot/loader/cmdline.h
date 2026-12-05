// SPDX-License-Identifier: BSD-2-Clause
// Copyright (c) 2026 The ravynOS Authors
//
// boot_args.CommandLine is a fixed ASCII buffer and the firmware hands an
// application its arguments as one UTF-16 string in LoadOptions, so the loader
// converts instead of filling the field with a built-in line (W1: the command
// line is the one the firmware passed).
#ifndef RV_CMDLINE_H
#define RV_CMDLINE_H

#include <stdint.h>

// Copies at most cap - 1 characters of the UTF-16 arguments into out, turning
// anything outside printable ASCII into a space and stopping at the first NUL.
// Returns 1 when the arguments were used and 0 when the fallback was, because
// the firmware passed nothing.
int rv_cmdline_from_utf16(const uint16_t *opts, uint64_t bytes, char *out, uint32_t cap,
                          const char *fallback);

#endif
