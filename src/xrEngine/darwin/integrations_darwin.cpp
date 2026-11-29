// Windows-only integrations the native build does not carry, recorded as exclusions
// in the Milestone 4 plan (native port, "Excluded integrations"): ReShade and RenderDoc.
// The engine and renderer still call them, so each is defined as an inactive no-op;
// the rdoc_* console entry points log that RenderDoc is unavailable.
#include "stdafx.h"
#include "renderdoc_integration.h"

bool init_reshade() { return false; }
void unregister_reshade() {}
void render_reshade_effects() {}

void renderdoc_initialize() {}
bool renderdoc_api_live() { return false; }
void renderdoc_poll_captures() {}
static void renderdoc_report_unavailable()
{
	Msg("! [RDC] RenderDoc is not available in the native build; use a Metal frame capture instead");
}

void renderdoc_trigger_capture(u32) { renderdoc_report_unavailable(); }
void renderdoc_open_replay_ui() { renderdoc_report_unavailable(); }
void renderdoc_set_overlay(bool) { renderdoc_report_unavailable(); }
bool renderdoc_overlay_enabled() { return false; }
void renderdoc_set_active_window(void*, void*) {}
void renderdoc_annotate_frame(const Fvector4*, u32) {}
