#include "stdafx.h"
#include "editor_imgui.h"

#include "../../xrEngine/imgui_helper.h"
#include "../../xrEngine/darwin/xr_input_queue_darwin.h"
#include <imgui.h>

namespace
{
constexpr int kMaxPending = 64;
xr_input_event s_events[kMaxPending];
int s_event_count = 0;
u32 s_chars[kMaxPending];
int s_char_count = 0;
}

void editor_imgui_on_text(uint32_t character)
{
	if (s_char_count < kMaxPending)
		s_chars[s_char_count++] = character;
}

void editor_imgui_on_input(const xr_input_event* event)
{
	if (!event || s_event_count >= kMaxPending)
		return;
	s_events[s_event_count++] = *event;
}

void editor_imgui_reset()
{
	s_event_count = 0;
	s_char_count = 0;
}

void editor_imgui_apply_input()
{
	ImGuiIO& io = ImGui::GetIO();
	int x = 0, y = 0;
	xr_pointer_get(&x, &y);
	io.AddMousePosEvent(static_cast<float>(x), static_cast<float>(y));

	for (int i = 0; i < s_event_count; ++i)
	{
		const xr_input_event& e = s_events[i];
		switch (e.type)
		{
		case xr_input_mouse_down:
			io.AddMouseButtonEvent(e.code, true);
			break;
		case xr_input_mouse_up:
			io.AddMouseButtonEvent(e.code, false);
			break;
		case xr_input_mouse_wheel:
			io.AddMouseWheelEvent(0.f, static_cast<float>(e.code));
			break;
		case xr_input_key_down:
		case xr_input_key_up:
		{
			const bool down = e.type == xr_input_key_down;
			switch (e.code)
			{
			case DIK_LCONTROL:
			case DIK_RCONTROL:
				io.AddKeyEvent(ImGuiMod_Ctrl, down);
				break;
			case DIK_LSHIFT:
			case DIK_RSHIFT:
				io.AddKeyEvent(ImGuiMod_Shift, down);
				break;
			case DIK_LALT:
			case DIK_RALT:
				io.AddKeyEvent(ImGuiMod_Alt, down);
				break;
			case DIK_LWIN:
			case DIK_RWIN:
				io.AddKeyEvent(ImGuiMod_Super, down);
				break;
			default:
				break;
			}
			const ImGuiKey imkey = xr_imgui::xr_key_to_imgui_key(e.code);
			if (imkey != ImGuiKey_None)
				io.AddKeyEvent(imkey, down);
			break;
		}
		case xr_input_focus_lost:
			io.AddFocusEvent(false);
			io.ClearInputKeys();
			io.ClearInputMouse();
			break;
		default:
			break;
		}
	}
	s_event_count = 0;

	for (int i = 0; i < s_char_count; ++i)
		io.AddInputCharacter(s_chars[i]);
	s_char_count = 0;
}
