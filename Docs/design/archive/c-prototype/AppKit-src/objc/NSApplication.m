/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The ravynOS Authors */

#import <AppKit/NSApplication.h>
#import <AppKit/NSWindow.h>

#include "../../src/RVBridge.h"
#import "RVObjectPrivate.h"

@implementation NSApplication

+ (NSApplication *)sharedApplication
{
    /* The C application is the singleton; the object wrapping it is made once
     * and kept for the process's life, which is why it is never released. */
    void *impl = rvb_application_shared();
    if (impl == NULL)
        return nil;
    NSApplication *app = (NSApplication *)rvb_application_object(impl);
    if (app == nil) {
        app = [[NSApplication alloc] init];
        rvb_application_set_object(impl, app);
    }
    return app;
}

- (void)run
{
    rvb_application_run(rvb_application_shared());
}

- (void)stop:(id)sender
{
    (void)sender;
    rvb_application_stop(rvb_application_shared());
}

- (BOOL)isRunning
{
    return rvb_application_is_running(rvb_application_shared()) ? YES : NO;
}

- (void)addWindow:(NSWindow *)window
{
    if (window == nil)
        return;
    rvb_application_add_window(rvb_application_shared(), [window rvImpl]);
}

- (NSUInteger)windowCount
{
    return (NSUInteger)rvb_application_window_count(rvb_application_shared());
}

- (NSWindow *)windowAtIndex:(NSUInteger)index
{
    return (NSWindow *)rvb_window_object(
        rvb_application_window_at(rvb_application_shared(), (size_t)index));
}

- (NSWindow *)keyWindow
{
    return (NSWindow *)rvb_window_object(rvb_application_key_window(rvb_application_shared()));
}

@end
