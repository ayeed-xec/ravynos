/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The ravynOS Authors */
/*
 * amfi_check_dyld_policy_self() for ravynOS, which has no AMFI policy
 * service: every dyld policy is allowed. Docs/spec/libamfi.md.
 */
#include <libamfi.h>

int
amfi_check_dyld_policy_self(uint64_t input_flags, uint64_t *output_flags)
{
	(void)input_flags;
	if (output_flags != 0) {
		*output_flags =
		    AMFI_DYLD_OUTPUT_ALLOW_AT_PATH |
		    AMFI_DYLD_OUTPUT_ALLOW_PATH_VARS |
		    AMFI_DYLD_OUTPUT_ALLOW_CUSTOM_SHARED_CACHE |
		    AMFI_DYLD_OUTPUT_ALLOW_FALLBACK_PATHS |
		    AMFI_DYLD_OUTPUT_ALLOW_PRINT_VARS |
		    AMFI_DYLD_OUTPUT_ALLOW_FAILED_LIBRARY_INSERTION |
		    AMFI_DYLD_OUTPUT_ALLOW_LIBRARY_INTERPOSING |
		    AMFI_DYLD_OUTPUT_ALLOW_EMBEDDED_VARS |
		    AMFI_DYLD_OUTPUT_ALLOW_DEVELOPMENT_VARS |
		    AMFI_DYLD_OUTPUT_ALLOW_LIBSYSTEM_OVERRIDE;
	}
	return 0;
}
