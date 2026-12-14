/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The ravynOS Authors */

/*
 * The C object behind an AppKit object, for AppKit's own implementation files.
 *
 * Ivars are @protected the way Darwin declares them, so a class cannot reach
 * into another class's ivars and neither can this tree: -rvImpl is the one
 * opening, it is declared in a header that is not installed, and nothing outside
 * Frameworks/AppKit/src/objc includes it.
 */
#ifndef RV_APPKIT_OBJECT_PRIVATE_H
#define RV_APPKIT_OBJECT_PRIVATE_H

#import <AppKit/NSView.h>
#import <AppKit/NSWindow.h>

@interface NSView (RVPrivate)
- (void *)rvImpl;
/* Wraps a C view the receiver does not own: the window's content view, which
 * the C window created and will release. */
- (instancetype)rvAdoptImpl:(void *)impl;
@end

@interface NSWindow (RVPrivate)
- (void *)rvImpl;
@end

#endif /* RV_APPKIT_OBJECT_PRIVATE_H */
