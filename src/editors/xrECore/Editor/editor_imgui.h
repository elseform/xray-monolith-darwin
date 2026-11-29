#pragma once

#include "../../xrEngine/darwin/xr_window_platform.h"

void editor_imgui_on_text(uint32_t character);
void editor_imgui_on_input(const xr_input_event* event);
void editor_imgui_apply_input();
void editor_imgui_reset();
