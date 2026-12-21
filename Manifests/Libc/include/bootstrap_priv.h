/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The ravynOS Authors */
/*
 * Clean-room <bootstrap_priv.h>: the error codes and description routine of
 * liblaunch's bootstrap server, as printed by macOS bootstrap_strerror(3).
 */

#ifndef _BOOTSTRAP_PRIV_H_
#define _BOOTSTRAP_PRIV_H_

#include <sys/cdefs.h>
#include <mach/mach_types.h>

#define BOOTSTRAP_NOT_PRIVILEGED 1100
#define BOOTSTRAP_UNKNOWN_SERVICE 1101
#define BOOTSTRAP_SERVICE_ACTIVE 1102
#define BOOTSTRAP_BAD_COUNT 1103
#define BOOTSTRAP_NO_MEMORY 1104
#define BOOTSTRAP_NO_CHILDREN 1105

__BEGIN_DECLS

char *bootstrap_strerror(kern_return_t);

__END_DECLS

#endif /* _BOOTSTRAP_PRIV_H_ */
