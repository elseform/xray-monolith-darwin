#pragma once

#include <string>
#include "../xr_startup_result.h"

// Application-level settings for the native executable (native port). They are stored in the
// application's preference domain, so they survive installation resets and are shared by every
// build of the app. Inherited environment values take precedence over saved settings.

// Captures inherited inputs before launcher defaults/preferences are exported.
// Effective Settings and launch resolve values through the same snapshot.
void xr_settings_note_stage(const char* stage);
void xr_settings_apply_snapshot();

// Apply saved Metal diagnostics before displaying the launcher, because AppKit
// may create a Metal device while drawing its window. Metal switch edits restart automatically.
void xr_settings_prepare_metal_preferences();
void xr_settings_restore_launcher_environment();

// The launcher: the settings window shown when the application bundle starts, before the engine
// does. Play stores the values and returns true; Quit returns false and the caller exits. Returns
// true without showing anything for a loose executable, when Control is held (skip).
bool xr_show_launcher();
xr_startup::Result xr_prepare_game_startup(int argc, char** argv);
xr_startup::Action xr_recover_startup(const xr_startup::Result& result);

// The saved settings as KEY=VALUE text (one assignment per line). Empty when nothing is saved or when
// Shift is held at launch (safe mode, which ignores saved settings).
std::string xr_saved_settings_text();

// Adds Settings, installation and diagnostic items to the application menu. Call after
// xr_platform_init, which creates the menu.
void xr_install_app_menu_items();
