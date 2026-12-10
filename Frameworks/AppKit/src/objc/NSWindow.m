/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The ravynOS Authors */

#import <AppKit/NSWindow.h>
#import <AppKit/NSView.h>

#include "../../src/RVBridge.h"
#import "RVObjectPrivate.h"

@implementation NSWindow

- (void *)rvImpl
{
    return _impl;
}

- (instancetype)initWithContentRect:(CGRect)rect titleUTF8:(const char *)title
{
    self = [super init];
    if (self == nil)
        return nil;
    _impl = rvb_window_create(rect, title != NULL ? title : "");
    if (_impl == NULL) {
        [self release];
        return nil;
    }
    rvb_window_set_object(_impl, self);
    /* The window's content view is the core's, adopted here rather than made:
     * creating a second one would leave the core drawing into a view no object
     * in the application points at. */
    _contentView = [[NSView alloc] rvAdoptImpl:rvb_window_content_view(_impl)];
    return self;
}

- (void)dealloc
{
    if (_impl != NULL) {
        rvb_window_release(_impl);
        _impl = NULL;
    }
    [super dealloc];
}

- (CGRect)frame
{
    return rvb_window_frame(_impl);
}

- (void)setFrame:(CGRect)frame
{
    rvb_window_set_frame(_impl, frame);
}

- (const char *)titleUTF8
{
    return rvb_window_title(_impl);
}

- (void)setTitleUTF8:(const char *)title
{
    if (title != NULL)
        rvb_window_set_title(_impl, title);
}

- (NSView *)contentView
{
    return _contentView;
}

- (void)setContentView:(NSView *)view
{
    _contentView = view;
    rvb_window_set_content_view(_impl, view != nil ? [view rvImpl] : NULL);
}

- (void)makeKeyAndOrderFront:(id)sender
{
    (void)sender;
    rvb_window_make_key_and_order_front(_impl);
}

- (void)orderOut:(id)sender
{
    (void)sender;
    rvb_window_order_out(_impl);
}

- (BOOL)isVisible
{
    return rvb_window_is_visible(_impl) ? YES : NO;
}

- (void)close
{
    rvb_window_close(_impl);
}

+ (CGFloat)titlebarHeight
{
    return rvb_window_titlebar_height();
}

@end
