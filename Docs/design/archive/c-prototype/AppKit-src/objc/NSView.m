/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The ravynOS Authors */

#import <AppKit/NSView.h>

#include "../../src/RVBridge.h"
#import "RVObjectPrivate.h"

@implementation NSView

- (void *)rvImpl
{
    return _impl;
}

- (instancetype)initWithFrame:(CGRect)frame
{
    self = [super init];
    if (self == nil)
        return nil;
    _impl = rvb_view_create(frame);
    if (_impl == NULL) {
        [self release];
        return nil;
    }
    _ownsImpl = 1;
    /* The C tree hands back parent, hit and indexed subviews as C pointers; the
     * reverse map is how each one is found again as the object it belongs to. */
    rvb_view_set_object(_impl, self);
    return self;
}

- (instancetype)rvAdoptImpl:(void *)impl
{
    self = [super init];
    if (self == nil || impl == NULL) {
        if (self != nil)
            [self release];
        return nil;
    }
    _impl = impl;
    _ownsImpl = 0;
    rvb_view_set_object(impl, self);
    return self;
}

+ (instancetype)viewWithFrame:(CGRect)frame
{
    return [[[self alloc] initWithFrame:frame] autorelease];
}

- (void)dealloc
{
    if (_impl != NULL && _ownsImpl) {
        rvb_view_release(_impl);
    }
    _impl = NULL;
    [super dealloc];
}

- (CGRect)frame
{
    return rvb_view_frame(_impl);
}

- (void)setFrame:(CGRect)frame
{
    rvb_view_set_frame(_impl, frame);
}

- (CGRect)bounds
{
    return rvb_view_bounds(_impl);
}

- (CGRect)frameInWindow
{
    return rvb_view_frame_in_window(_impl);
}

- (void)addSubview:(NSView *)view
{
    if (view == nil)
        return;
    rvb_view_add_subview(_impl, [view rvImpl]);
    view->_superviewRef = self;
}

- (void)removeFromSuperview
{
    rvb_view_remove_from_superview(_impl);
    _superviewRef = nil;
}

- (NSView *)superview
{
    if (_superviewRef != nil)
        return _superviewRef;
    return (NSView *)rvb_view_object(rvb_view_superview(_impl));
}

- (NSUInteger)subviewCount
{
    return (NSUInteger)rvb_view_subview_count(_impl);
}

- (NSView *)subviewAtIndex:(NSUInteger)index
{
    return (NSView *)rvb_view_object(rvb_view_subview_at(_impl, (size_t)index));
}

- (BOOL)isHidden
{
    return rvb_view_is_hidden(_impl) ? YES : NO;
}

- (void)setHidden:(BOOL)hidden
{
    rvb_view_set_hidden(_impl, hidden != NO);
}

- (BOOL)needsDisplay
{
    return rvb_view_needs_display(_impl) ? YES : NO;
}

- (void)setNeedsDisplay:(BOOL)needed
{
    rvb_view_set_needs_display(_impl, needed != NO);
}

- (void)setBackgroundColorRed:(CGFloat)red
                        green:(CGFloat)green
                         blue:(CGFloat)blue
                        alpha:(CGFloat)alpha
{
    rvb_view_set_background(_impl, red, green, blue, alpha);
}

- (NSView *)hitTest:(CGPoint)point
{
    return (NSView *)rvb_view_object(rvb_view_hit_test(_impl, point));
}

- (BOOL)acceptsFirstResponder
{
    return YES;
}

@end
