/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The ravynOS Authors */
/*
 * Clean-room <membership.h>: the user and group membership lookup API as
 * documented on macOS. The functions are exported by libsystem_info, not built
 * yet (Docs/spec/libsystem_c-headers.md).
 */

#ifndef _MEMBERSHIP_H_
#define _MEMBERSHIP_H_

#include <sys/cdefs.h>
#include <sys/types.h>
#include <uuid/uuid.h>

__BEGIN_DECLS

#define ID_TYPE_UID 1
#define ID_TYPE_GID 2
#define ID_TYPE_MAX 3

int mbr_uid_to_uuid(uid_t, uuid_t);
int mbr_gid_to_uuid(gid_t, uuid_t);
int mbr_uuid_to_id(const uuid_t, uid_t *, int *);
int mbr_check_membership(const uuid_t, gid_t, int *);
int mbr_check_service_membership(const uuid_t, const char *, int *);

__END_DECLS

#endif /* _MEMBERSHIP_H_ */
