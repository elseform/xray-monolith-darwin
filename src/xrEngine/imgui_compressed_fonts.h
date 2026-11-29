#pragma once

#include <imgui.h>

constexpr float xrImGuiFontSize = 16.f;

const char* GetCustomCompressedFontDataTTF(int* out_size);
const char* GetIconCompressedFontDataTTF(int* out_size);

// Hack Regular (Cyrillic) as FontDefault, then Font Awesome merge.
// Same contract as the Darwin in-game ImGui overlay.
ImFont* xr_imgui_add_embedded_fonts(ImGuiIO& io, const ImFontConfig* default_cfg = nullptr);
