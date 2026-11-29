#pragma once
#include "mod_overlay.h"
#include <string>
#include <vector>
#include <functional>
// The native launcher supplies an AppKit runner to keep startup responsive while
// the profile/cache is prepared. Standalone tools use the synchronous path.
using xr_mod_prepare_runner = bool (*)(const std::function<bool()>&);
void xr_mod_set_prepare_runner(xr_mod_prepare_runner runner);
// Initialized once before filesystem scanning; ordinary launches leave this inactive.
bool xr_mod_prepare_for_launch(const std::string& game_root, std::string& error,
 const xr_mod::ModScanProgress& progress = {}, const std::atomic_bool* cancel = nullptr);
void xr_mod_reset_prepared();
bool xr_mod_initialize_from_mo2(const std::string& game_root, std::string& error);
const xr_mod::ModOverlay& xr_mod_overlay();
// DARWIN_DEBUG: log and reset overlay lookup counters for one phase; the frame
// hook tracks the busiest frame and reports play every 60 s. It also enables the
// phase timers (wall-clock splits for index build, locator registration,
// xr_mod_read_path and Overwrite lstat) and prints their deltas plus peak RSS.
// Tools can enable the phase timers alone with xr_mod::set_phase_stats_enabled.
void xr_mod_stats_report(const char* phase);
void xr_mod_stats_frame();
std::string xr_mod_read_path(const char* logical);
std::string xr_mod_write_path(const char* logical, bool create_parents = true);
// Editors set this before filesystem init. The game never does. Reads layer
// the base game, `layers` (highest priority first) and the output mod on top.
bool xr_editor_set_project(const char* game_root, const char* project_root, const char* output_mod,
 const std::vector<std::string>& layers, std::string& error);
bool xr_editor_output_active();
const std::string& xr_editor_output_root();
const std::string& xr_editor_project_root();
// Game content lands in <output>/gamedata/, sources in <project>/rawdata/ and
// other install paths in <project>/editor/. Empty when this is not an editor write.
std::string xr_editor_mapped_path(const char* logical);
// The game-relative path ('/'-separated) of a file picked inside a layer, the
// project's rawdata or the output mod. Empty for anything else.
std::string xr_editor_game_relative(const char* physical);
// True when the path is inside the project or the output mod. Used so editor
// workspace files, including DXMT .db caches, are not mounted as archives.
bool xr_editor_owns_path(const char* path);
extern "C" int xr_mod_translate_path(char* out, size_t capacity, const char* path, const char* mode);
