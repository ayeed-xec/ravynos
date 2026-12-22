/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The ravynOS Authors */
/*
 * The one libxpc private entry libsystem_info's configuration_profile.c
 * calls: parse a binary plist into an xpc object (set by the caller itself).
 */

#ifndef _XPC_PRIVATE_H_
#define _XPC_PRIVATE_H_

#include <sys/cdefs.h>
#include <stddef.h>
#include <xpc/xpc.h>

__BEGIN_DECLS

xpc_object_t xpc_create_from_plist(const void *buffer, size_t length);

__END_DECLS

#endif /* _XPC_PRIVATE_H_ */
