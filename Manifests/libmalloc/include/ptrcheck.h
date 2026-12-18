/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The ravynOS Authors */
/*
 * Stand-in for <ptrcheck.h>, the bounds-safety compiler header, which the
 * host clang release does not ship. Bounds safety is off, so the attributes
 * and the ABI pragma expand to nothing, matching malloc/_ptrcheck.h's own
 * fallback when the header is absent.
 */
#ifndef RV_PTRCHECK_H
#define RV_PTRCHECK_H
#define __has_ptrcheck 0
#define __single
#define __unsafe_indexable
#define __counted_by(N)
#define __counted_by_or_null(N)
#define __sized_by(N)
#define __sized_by_or_null(N)
#define __ended_by(E)
#define __terminated_by(T)
#define __null_terminated
#define __ptrcheck_abi_assume_single()
#endif
