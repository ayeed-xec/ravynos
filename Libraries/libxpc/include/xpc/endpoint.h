// SPDX-License-Identifier: BSD-2-Clause
// Copyright (c) 2026 The ravynOS Authors

#ifndef __XPC_ENDPOINT_H__
#define __XPC_ENDPOINT_H__

#include <xpc/base.h>

XPC_BEGIN_DECLS

XPC_EXPORT xpc_endpoint_t xpc_endpoint_create(xpc_connection_t connection);
XPC_EXPORT bool xpc_endpoint_compare(xpc_endpoint_t endpoint_a, xpc_endpoint_t endpoint_b);

XPC_END_DECLS

#endif
