#pragma once

#include <string>
#include <vector>

// Darwin's F11 menu: Rendering mirrors Graphics -> Basic; Diagnostics contains
// renderer status, captures and logging. Menu code lives in the executable.

// Engine-thread snapshot. Strings and resolution tokens are copied from the
// console; callers never retain its shared Status buffer or borrowed token list.
struct XrDarwinDisplayOptions
{
    std::string screen_mode, screen_resolution;
    // Console values, as Graphics -> Basic reads them; renderer mirrors stay stale without a level.
    std::string upscale_mode, temporal_preset;
    float temporal_reactive[4] = {1.f, 0.f, 0.9f, 0.f};
    float mip_bias = 0.f; // r__tf_mipbias user value (Off); Temporal computes log2(scene/output) automatically
    std::vector<std::string> screen_resolutions;
    bool vsync = false;
    bool level_loaded = false;
};
XrDarwinDisplayOptions xr_imgui_display_options();

// Rechecks the level and resolves the Lua action at invocation time, after F11
// has released input. No game/UI owner is retained by the pending menu action.
bool xr_imgui_open_lighting_editor();

// Implemented by the F11 editor in libXRay.Engine (imgui_base.cpp). `menu` runs inside the editor's
// main menu bar. `frame` runs every frame the application is active, with `shown` telling whether
// the editor is visible.
void xr_imgui_set_extension(void (*menu)(), void (*frame)(bool shown));
// Closes the editor as the last F11 press does; call from `frame`, after the editor has drawn.
void xr_imgui_hide_editor();

// Implemented in xr_imgui_darwin.cpp: registers the Darwin menu. Call before the engine starts.
void xr_imgui_install_darwin_menu();
