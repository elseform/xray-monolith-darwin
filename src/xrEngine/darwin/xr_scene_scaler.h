#pragma once

#include <cstdlib>

// Scene resolution and scene upscaling state shared between the renderer, the F11 Darwin menu and
// the launcher (native port). Plain data and two functions, so the executable-side menu needs no
// engine or renderer headers.

struct XrSceneScalerState
{
    unsigned scene_w = 0, scene_h = 0, output_w = 0, output_h = 0;
    char reason[160] = {};           // why effective differs from requested; empty when it does not
    unsigned mode = 0;               // 0 native resolution, 1 temporal upscaling
    float temporal_sharpness = 0.f; // saved console value; F11 and renderer share it
    // d_temporal_reactive mirror for F11 (renderer copies it each temporal frame):
    // difference scale, foliage floor, cap, enable.
    float temporal_reactive[4] = {1.f, 0.f, 0.9f, 0.f};
    unsigned preset = 2;             // 0 native, 1 quality, 2 balanced, 3 performance, 4 ultra
};

// Defined by the renderer (r4_rendertarget_phase_PP.cpp).
extern XrSceneScalerState g_xr_scene_scaler;

// Queues one console command (defined in x_ray.cpp). Used by the F11 menu so a change goes through the
// same command a darwin-user.ltx line or the console would. It does not run inside the menu: the menu is drawn
// mid-frame, and a command such as d_upscale_mode resets the device, which destroys render targets and
// the swapchain the frame still uses (DXMT encode-thread crash, 2026-10-15). The queue is run by
// xr_console_flush_pending() at the start of the next frame, the point where the engine itself resets.
void xr_console_execute(const char* command);
void xr_console_flush_pending();
void xr_temporal_reset(); // skipped main rendering (e.g. inactive/minimized)
void xr_temporal_dump_inputs();
void xr_temporal_trace_resets(bool enabled);
