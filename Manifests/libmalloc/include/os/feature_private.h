/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The ravynOS Authors */
/*
 * Stand-in for <os/feature_private.h>, which no pinned tree carries.
 * ravynOS has no feature-flag service yet, so every feature reports its
 * caller-supplied default. Signatures follow libmalloc's uses:
 * os_feature_enabled_simple(<subsystem>, <Feature>, <default>).
 */
#ifndef RV_OS_FEATURE_PRIVATE_H
#define RV_OS_FEATURE_PRIVATE_H
#define os_feature_enabled_simple(subsystem, feature, def) (def)
#endif
