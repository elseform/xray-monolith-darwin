#pragma once
// Input events collected by the AppKit window layer (xr_window_platform_darwin.mm)
// and drained by the native CInput (native port). Kept out of xr_window_platform.h so a
// change here does not recompile everything that includes stdafx.h.
//
// Events are appended by main-thread pumps. Level load drains them from a TBB
// worker (IR_Capture) while loading pumps run, so queue access is locked.

enum xr_input_event_type
{
    xr_input_key_down, // code = DIK, one event per physical press (OS repeats dropped)
    xr_input_key_up, // code = DIK
    xr_input_mouse_down, // code = button: 0 left, 1 right, 2 middle, 3 back, 4 forward
    xr_input_mouse_up, // code = button
    xr_input_mouse_move, // dx, dy = relative motion in pixels (down and right positive)
    xr_input_mouse_wheel, // code = +1 away from the user, -1 toward the user
    xr_input_focus_lost, // the window lost key status: release every key and button
};

struct xr_input_event
{
    xr_input_event_type type;
    int code;
    int dx, dy;
};

// Pops the oldest event; returns false when the queue is empty.
bool xr_input_poll(xr_input_event* event);
// Drops queued events (activation reset).
void xr_input_clear();
