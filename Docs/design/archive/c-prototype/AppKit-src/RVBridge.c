/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The ravynOS Authors */

#include "RVBridge.h"
#include "AppKitPrivate.h"

#include <System/rv_system.h>

/* The core's draw callback takes the view first and the info last; the bridge's
 * takes the caller's context first. A box per view carries the pair, and the
 * view keeps it in drawBridge so release can free it. */
typedef struct RVDrawBox {
    RVDrawFunc draw;
    void *context;
} RVDrawBox;

static void bridge_draw(NSView *view, CGContextRef context, void *info)
{
    (void)view;
    RVDrawBox *box = info;
    if (box != NULL && box->draw != NULL)
        box->draw(box->context, context);
}

static void release_draw_boxes(NSView *view)
{
    if (view == NULL)
        return;
    for (size_t i = 0; i < view->subviewCount; i++)
        release_draw_boxes(view->subviews[i]);
    free(view->drawBridge);
    view->drawBridge = NULL;
}

/* Views ---------------------------------------------------------------- */

void *rvb_view_create(CGRect frame)
{
    return NSViewCreateWithFrame(frame);
}

void rvb_view_release(void *view)
{
    if (view == NULL)
        return;
    release_draw_boxes(view);
    NSViewRelease(view);
}

void rvb_view_add_subview(void *parent, void *child)
{
    NSViewAddSubview(parent, child);
}

void rvb_view_remove_from_superview(void *view)
{
    NSViewRemoveFromSuperview(view);
}

void *rvb_view_superview(void *view)
{
    return NSViewSuperview(view);
}

size_t rvb_view_subview_count(void *view)
{
    return NSViewSubviewCount(view);
}

void *rvb_view_subview_at(void *view, size_t index)
{
    return NSViewSubviewAt(view, index);
}

CGRect rvb_view_frame(void *view)
{
    return NSViewFrame(view);
}

void rvb_view_set_frame(void *view, CGRect frame)
{
    NSViewSetFrame(view, frame);
}

CGRect rvb_view_bounds(void *view)
{
    return NSViewBounds(view);
}

CGRect rvb_view_frame_in_window(void *view)
{
    return NSViewFrameInWindow(view);
}

void rvb_view_set_hidden(void *view, bool hidden)
{
    NSViewSetHidden(view, hidden);
}

bool rvb_view_is_hidden(void *view)
{
    if (view == NULL)
        return false;
    return NSViewIsHidden(view);
}

void rvb_view_set_needs_display(void *view, bool needed)
{
    NSViewSetNeedsDisplay(view, needed);
}

bool rvb_view_needs_display(void *view)
{
    return NSViewNeedsDisplay(view);
}

void rvb_view_set_background(void *view, CGFloat r, CGFloat g, CGFloat b, CGFloat a)
{
    if (view == NULL)
        return;
    NSViewSetBackgroundColor(view, NSColorRGB(r, g, b, a));
}

void rvb_view_set_draw_func(void *view, RVDrawFunc draw, void *context)
{
    NSView *v = view;
    RVDrawBox *box;

    if (v == NULL)
        return;
    free(v->drawBridge);
    v->drawBridge = NULL;
    if (draw == NULL) {
        NSViewSetDrawFunc(v, NULL, NULL);
        return;
    }
    box = calloc(1, sizeof *box);
    if (box == NULL) {
        NSViewSetDrawFunc(v, NULL, NULL);
        return;
    }
    box->draw = draw;
    box->context = context;
    v->drawBridge = box;
    NSViewSetDrawFunc(v, bridge_draw, box);
}

void *rvb_view_hit_test(void *view, CGPoint point)
{
    return NSViewHitTest(view, point);
}

void rvb_view_set_object(void *view, void *object)
{
    if (view != NULL)
        ((NSView *)view)->object = object;
}

void *rvb_view_object(void *view)
{
    return view != NULL ? ((NSView *)view)->object : NULL;
}

/* Controls ------------------------------------------------------------- */

void *rvb_button_create(CGRect frame, const char *title)
{
    return NSButtonCreateWithFrame(frame, title);
}

void rvb_button_set_title(void *button, const char *title)
{
    NSButtonSetTitle(button, title);
}

const char *rvb_button_title(void *button)
{
    return NSButtonTitle(button);
}

void rvb_button_set_checkbox(void *button, bool checkbox)
{
    NSButtonSetCheckbox(button, checkbox);
}

bool rvb_button_is_checkbox(void *button)
{
    return NSButtonIsCheckbox(button);
}

void rvb_button_set_state(void *button, bool on)
{
    NSButtonSetState(button, on);
}

bool rvb_button_get_state(void *button)
{
    return NSButtonGetState(button);
}

void rvb_button_set_enabled(void *button, bool enabled)
{
    NSButtonSetEnabled(button, enabled);
}

bool rvb_button_is_enabled(void *button)
{
    return NSButtonIsEnabled(button);
}

void rvb_control_fire_action(void *control)
{
    NSView *view = control;

    if (view == NULL || view->control == NULL)
        return;
    NSControlFireAction(view->control, view);
}

void rvb_control_set_action(void *control, void *target, RVActionFunc action)
{
    NSControlSetTargetAction(control, target, action);
}

/* Windows -------------------------------------------------------------- */

void *rvb_window_create(CGRect content_rect, const char *title)
{
    return NSWindowCreate(content_rect, title);
}

void rvb_window_release(void *window)
{
    NSWindow *w = window;

    if (w == NULL)
        return;
    release_draw_boxes(w->contentView);
    NSWindowRelease(w);
}

void rvb_window_set_content_view(void *window, void *view)
{
    NSWindow *w = window;

    if (w == NULL || view == NULL || w->contentView == view)
        return;
    release_draw_boxes(w->contentView);
    NSWindowSetContentView(w, view);
}

void *rvb_window_content_view(void *window)
{
    return NSWindowContentView(window);
}

void rvb_window_set_title(void *window, const char *title)
{
    NSWindowSetTitle(window, title);
}

const char *rvb_window_title(void *window)
{
    return NSWindowTitle(window);
}

CGRect rvb_window_frame(void *window)
{
    return NSWindowFrame(window);
}

void rvb_window_set_frame(void *window, CGRect frame)
{
    NSWindowSetFrame(window, frame);
}

void rvb_window_make_key_and_order_front(void *window)
{
    NSWindowMakeKeyAndOrderFront(window);
}

void rvb_window_order_out(void *window)
{
    NSWindowOrderOut(window);
}

bool rvb_window_is_visible(void *window)
{
    return NSWindowIsVisible(window);
}

void rvb_window_close(void *window)
{
    NSWindowClose(window);
}

CGFloat rvb_window_titlebar_height(void)
{
    return NSWindowTitlebarHeight();
}

void rvb_window_set_object(void *window, void *object)
{
    if (window != NULL)
        ((NSWindow *)window)->object = object;
}

void *rvb_window_object(void *window)
{
    return window != NULL ? ((NSWindow *)window)->object : NULL;
}

/* Application ---------------------------------------------------------- */

void *rvb_application_shared(void)
{
    return NSApplicationShared();
}

void rvb_application_set_object(void *application, void *object)
{
    if (application != NULL)
        ((NSApplication *)application)->object = object;
}

void *rvb_application_object(void *application)
{
    return application != NULL ? ((NSApplication *)application)->object : NULL;
}

void rvb_application_add_window(void *application, void *window)
{
    NSApplicationAddWindow(application, window);
}

size_t rvb_application_window_count(void *application)
{
    return NSApplicationWindowCount(application);
}

void *rvb_application_window_at(void *application, size_t index)
{
    return NSApplicationWindowAt(application, index);
}

void *rvb_application_key_window(void *application)
{
    return NSApplicationKeyWindow(application);
}

size_t rvb_application_run(void *application)
{
    return NSApplicationRun(application);
}

void rvb_application_stop(void *application)
{
    NSApplicationStop(application);
}

bool rvb_application_is_running(void *application)
{
    return NSApplicationIsRunning(application);
}
