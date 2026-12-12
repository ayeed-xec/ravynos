#!/usr/bin/env bash
# SPDX-License-Identifier: BSD-2-Clause
# Copyright (c) 2026 The ravynOS Authors
#
# The accelerator units a hosted build has to link beside its digest, MAC and
# cipher units. Those dispatch through src/cpu/cc_cpu.h to kernels under
# src/arch, and a kernel is filled in only for the architecture it targets, so
# a suite that lists the callers has to list the backends as well or the link
# fails on the undefined entry point: ccsha1_compress_ce on arm64, or
# ccsha1_compress_shani on x86_64.
#
# Sourced, never run:
#
#   . "$root/Tests/host/libcc_kext_units.sh"
#   while IFS= read -r line; do units+=("$line"); done < <(cc_accel_units "$library")
#
# The list follows the host, not the compiler's default target: a suite that
# cross-compiles asks the caller for the units it wants instead.

cc_accel_units()
{
	library=$1
	case $(uname -m) in
	arm64 | aarch64)
		printf '%s\n' \
			"$library/src/arch/arm64/aes_armv8.c" \
			"$library/src/arch/arm64/ghash_pmull.c" \
			"$library/src/arch/arm64/sha1_ce.c" \
			"$library/src/arch/arm64/sha256_ce.c" \
			"$library/src/arch/arm64/sha512_ce.c" \
			"$library/src/arch/arm64/sha3_armv8.c"
		;;
	esac
}

# ChaCha20 and Poly1305 backends reach back into src/modes for their scalar
# siblings, so only a suite that already lists those modes asks for them.
cc_accel_modes_units()
{
	library=$1
	case $(uname -m) in
	arm64 | aarch64)
		printf '%s\n' \
			"$library/src/arch/arm64/chacha20_neon.c" \
			"$library/src/arch/arm64/poly1305_neon.c"
		;;
	esac
}
