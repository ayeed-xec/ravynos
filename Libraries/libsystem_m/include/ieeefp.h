/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The ravynOS Authors */
/*
 * Minimal clean-room <ieeefp.h> for the msun build: several FreeBSD math
 * sources include it by habit but call none of its functions (the rounding
 * and mask settings are the <fenv.h> interface on ravynOS).
 */

#ifndef _IEEEFP_H_
#define _IEEEFP_H_

typedef enum { FP_RN, FP_RZ, FP_RP, FP_RM } fp_rnd_t;

#endif /* _IEEEFP_H_ */
