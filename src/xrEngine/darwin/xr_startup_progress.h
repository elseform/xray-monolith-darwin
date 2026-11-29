#pragma once
#include <functional>

#ifdef __OBJC__
@class NSWindow;
// Keep a separate compact splash until the game has a rendered frame.
void xr_show_startup_progress(NSWindow* window);
// The launcher uses the normal application loop so its application menu works.
bool xr_run_launcher_window(NSWindow* window);
#endif

void xr_stop_launcher(bool play);

// Runs preparation off the main thread while AppKit services the blocked window.
bool xr_run_startup_work(const std::function<bool()>& work);

bool xr_startup_progress_pending();
// Close the splash and release its UI on failure, shutdown, or rendered-frame handoff.
void xr_close_startup_progress();

// Monotonic startup diagnostics. Replay the bounded pre-engine trace when the
// engine log becomes available; fixtures can omit a sink and use stderr only.
// xr_startup_trace reaches stderr and the game log only with DARWIN_DEBUG=1;
// xr_startup_note always does.
void xr_startup_set_log_sink(void (*sink)(const char*));
void xr_startup_trace(const char* stage);
void xr_startup_note(const char* stage);
