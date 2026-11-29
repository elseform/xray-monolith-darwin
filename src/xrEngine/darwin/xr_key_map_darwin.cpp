// See xr_key_map_darwin.h. Pure C++; DIK values come from the engine's own
// macOS dinput shim (dinput.h in this directory).
#include "xr_key_map_darwin.h"
#include "shim/dinput.h"

namespace
{
// kVK -> DIK. Deliberate choices:
//  * Left Command -> DIK_LMENU (the user's game Alt key), left Option ->
//    DIK_LWIN, right Command -> DIK_RWIN. All are independently bindable.
//    Control and right Option retain their usual DIK identities.
//  * kVK_Delete is the Backspace key (DIK_BACK); kVK_ForwardDelete -> DIK_DELETE.
//  * kVK_Help (the key above Home on extended Apple keyboards, where PC
//    keyboards have Insert) -> DIK_INSERT; Mac keyboards have no Insert.
//  * kVK_ANSI_KeypadClear (where PC keyboards have Num Lock) -> DIK_NUMLOCK.
//  * kVK_ContextualMenu -> DIK_APPS.
//  * kVK_ISO_Section -> DIK_OEM_102 (the extra key on ISO keyboards).
//  * JIS: Yen -> DIK_YEN, Underscore (ro key) -> DIK_ABNT_C1 (Windows scancode
//    0x73 for that key), KeypadComma -> DIK_NUMPADCOMMA, Eisu -> DIK_NOCONVERT
//    (muhenkan position), Kana -> DIK_KANA.
//  * F13..F15 -> DIK_F13..DIK_F15 (the only extra DIK function keys).
//  * Volume/Mute are mapped for completeness; they normally never arrive as
//    key events.
// Unmapped: Function, F16..F20, and the keys Mac
// keyboards lack (Pause, Scroll Lock, Print Screen, Insert, Windows keys).
const xr_key_map_entry g_key_map[] = {
	{xr_kVK_ANSI_A, DIK_A, "kVK_ANSI_A"},
	{xr_kVK_ANSI_S, DIK_S, "kVK_ANSI_S"},
	{xr_kVK_ANSI_D, DIK_D, "kVK_ANSI_D"},
	{xr_kVK_ANSI_F, DIK_F, "kVK_ANSI_F"},
	{xr_kVK_ANSI_H, DIK_H, "kVK_ANSI_H"},
	{xr_kVK_ANSI_G, DIK_G, "kVK_ANSI_G"},
	{xr_kVK_ANSI_Z, DIK_Z, "kVK_ANSI_Z"},
	{xr_kVK_ANSI_X, DIK_X, "kVK_ANSI_X"},
	{xr_kVK_ANSI_C, DIK_C, "kVK_ANSI_C"},
	{xr_kVK_ANSI_V, DIK_V, "kVK_ANSI_V"},
	{xr_kVK_ANSI_B, DIK_B, "kVK_ANSI_B"},
	{xr_kVK_ANSI_Q, DIK_Q, "kVK_ANSI_Q"},
	{xr_kVK_ANSI_W, DIK_W, "kVK_ANSI_W"},
	{xr_kVK_ANSI_E, DIK_E, "kVK_ANSI_E"},
	{xr_kVK_ANSI_R, DIK_R, "kVK_ANSI_R"},
	{xr_kVK_ANSI_Y, DIK_Y, "kVK_ANSI_Y"},
	{xr_kVK_ANSI_T, DIK_T, "kVK_ANSI_T"},
	{xr_kVK_ANSI_1, DIK_1, "kVK_ANSI_1"},
	{xr_kVK_ANSI_2, DIK_2, "kVK_ANSI_2"},
	{xr_kVK_ANSI_3, DIK_3, "kVK_ANSI_3"},
	{xr_kVK_ANSI_4, DIK_4, "kVK_ANSI_4"},
	{xr_kVK_ANSI_5, DIK_5, "kVK_ANSI_5"},
	{xr_kVK_ANSI_6, DIK_6, "kVK_ANSI_6"},
	{xr_kVK_ANSI_7, DIK_7, "kVK_ANSI_7"},
	{xr_kVK_ANSI_8, DIK_8, "kVK_ANSI_8"},
	{xr_kVK_ANSI_9, DIK_9, "kVK_ANSI_9"},
	{xr_kVK_ANSI_0, DIK_0, "kVK_ANSI_0"},
	{xr_kVK_ANSI_Equal, DIK_EQUALS, "kVK_ANSI_Equal"},
	{xr_kVK_ANSI_Minus, DIK_MINUS, "kVK_ANSI_Minus"},
	{xr_kVK_ANSI_RightBracket, DIK_RBRACKET, "kVK_ANSI_RightBracket"},
	{xr_kVK_ANSI_LeftBracket, DIK_LBRACKET, "kVK_ANSI_LeftBracket"},
	{xr_kVK_ANSI_O, DIK_O, "kVK_ANSI_O"},
	{xr_kVK_ANSI_U, DIK_U, "kVK_ANSI_U"},
	{xr_kVK_ANSI_I, DIK_I, "kVK_ANSI_I"},
	{xr_kVK_ANSI_P, DIK_P, "kVK_ANSI_P"},
	{xr_kVK_ANSI_L, DIK_L, "kVK_ANSI_L"},
	{xr_kVK_ANSI_J, DIK_J, "kVK_ANSI_J"},
	{xr_kVK_ANSI_K, DIK_K, "kVK_ANSI_K"},
	{xr_kVK_ANSI_N, DIK_N, "kVK_ANSI_N"},
	{xr_kVK_ANSI_M, DIK_M, "kVK_ANSI_M"},
	{xr_kVK_ANSI_Quote, DIK_APOSTROPHE, "kVK_ANSI_Quote"},
	{xr_kVK_ANSI_Semicolon, DIK_SEMICOLON, "kVK_ANSI_Semicolon"},
	{xr_kVK_ANSI_Backslash, DIK_BACKSLASH, "kVK_ANSI_Backslash"},
	{xr_kVK_ANSI_Comma, DIK_COMMA, "kVK_ANSI_Comma"},
	{xr_kVK_ANSI_Slash, DIK_SLASH, "kVK_ANSI_Slash"},
	{xr_kVK_ANSI_Period, DIK_PERIOD, "kVK_ANSI_Period"},
	{xr_kVK_ANSI_Grave, DIK_GRAVE, "kVK_ANSI_Grave"},
	{xr_kVK_ANSI_KeypadDecimal, DIK_DECIMAL, "kVK_ANSI_KeypadDecimal"},
	{xr_kVK_ANSI_KeypadMultiply, DIK_MULTIPLY, "kVK_ANSI_KeypadMultiply"},
	{xr_kVK_ANSI_KeypadPlus, DIK_ADD, "kVK_ANSI_KeypadPlus"},
	{xr_kVK_ANSI_KeypadClear, DIK_NUMLOCK, "kVK_ANSI_KeypadClear"},
	{xr_kVK_ANSI_KeypadDivide, DIK_DIVIDE, "kVK_ANSI_KeypadDivide"},
	{xr_kVK_ANSI_KeypadEnter, DIK_NUMPADENTER, "kVK_ANSI_KeypadEnter"},
	{xr_kVK_ANSI_KeypadMinus, DIK_SUBTRACT, "kVK_ANSI_KeypadMinus"},
	{xr_kVK_ANSI_KeypadEquals, DIK_NUMPADEQUALS, "kVK_ANSI_KeypadEquals"},
	{xr_kVK_ANSI_Keypad0, DIK_NUMPAD0, "kVK_ANSI_Keypad0"},
	{xr_kVK_ANSI_Keypad1, DIK_NUMPAD1, "kVK_ANSI_Keypad1"},
	{xr_kVK_ANSI_Keypad2, DIK_NUMPAD2, "kVK_ANSI_Keypad2"},
	{xr_kVK_ANSI_Keypad3, DIK_NUMPAD3, "kVK_ANSI_Keypad3"},
	{xr_kVK_ANSI_Keypad4, DIK_NUMPAD4, "kVK_ANSI_Keypad4"},
	{xr_kVK_ANSI_Keypad5, DIK_NUMPAD5, "kVK_ANSI_Keypad5"},
	{xr_kVK_ANSI_Keypad6, DIK_NUMPAD6, "kVK_ANSI_Keypad6"},
	{xr_kVK_ANSI_Keypad7, DIK_NUMPAD7, "kVK_ANSI_Keypad7"},
	{xr_kVK_ANSI_Keypad8, DIK_NUMPAD8, "kVK_ANSI_Keypad8"},
	{xr_kVK_ANSI_Keypad9, DIK_NUMPAD9, "kVK_ANSI_Keypad9"},
	{xr_kVK_Return, DIK_RETURN, "kVK_Return"},
	{xr_kVK_Tab, DIK_TAB, "kVK_Tab"},
	{xr_kVK_Space, DIK_SPACE, "kVK_Space"},
	{xr_kVK_Delete, DIK_BACK, "kVK_Delete"},
	{xr_kVK_Escape, DIK_ESCAPE, "kVK_Escape"},
	{xr_kVK_Shift, DIK_LSHIFT, "kVK_Shift"},
	{xr_kVK_CapsLock, DIK_CAPITAL, "kVK_CapsLock"},
	{xr_kVK_Command, DIK_LMENU, "kVK_Command"},
	{xr_kVK_Option, DIK_LWIN, "kVK_Option"},
	{xr_kVK_RightCommand, DIK_RWIN, "kVK_RightCommand"},
	{xr_kVK_Control, DIK_LCONTROL, "kVK_Control"},
	{xr_kVK_RightShift, DIK_RSHIFT, "kVK_RightShift"},
	{xr_kVK_RightOption, DIK_RMENU, "kVK_RightOption"},
	{xr_kVK_RightControl, DIK_RCONTROL, "kVK_RightControl"},
	{xr_kVK_VolumeUp, DIK_VOLUMEUP, "kVK_VolumeUp"},
	{xr_kVK_VolumeDown, DIK_VOLUMEDOWN, "kVK_VolumeDown"},
	{xr_kVK_Mute, DIK_MUTE, "kVK_Mute"},
	{xr_kVK_F1, DIK_F1, "kVK_F1"},
	{xr_kVK_F2, DIK_F2, "kVK_F2"},
	{xr_kVK_F3, DIK_F3, "kVK_F3"},
	{xr_kVK_F4, DIK_F4, "kVK_F4"},
	{xr_kVK_F5, DIK_F5, "kVK_F5"},
	{xr_kVK_F6, DIK_F6, "kVK_F6"},
	{xr_kVK_F7, DIK_F7, "kVK_F7"},
	{xr_kVK_F8, DIK_F8, "kVK_F8"},
	{xr_kVK_F9, DIK_F9, "kVK_F9"},
	{xr_kVK_F10, DIK_F10, "kVK_F10"},
	{xr_kVK_F11, DIK_F11, "kVK_F11"},
	{xr_kVK_F12, DIK_F12, "kVK_F12"},
	{xr_kVK_F13, DIK_F13, "kVK_F13"},
	{xr_kVK_F14, DIK_F14, "kVK_F14"},
	{xr_kVK_F15, DIK_F15, "kVK_F15"},
	{xr_kVK_ContextualMenu, DIK_APPS, "kVK_ContextualMenu"},
	{xr_kVK_Help, DIK_INSERT, "kVK_Help"},
	{xr_kVK_Home, DIK_HOME, "kVK_Home"},
	{xr_kVK_PageUp, DIK_PRIOR, "kVK_PageUp"},
	{xr_kVK_ForwardDelete, DIK_DELETE, "kVK_ForwardDelete"},
	{xr_kVK_End, DIK_END, "kVK_End"},
	{xr_kVK_PageDown, DIK_NEXT, "kVK_PageDown"},
	{xr_kVK_LeftArrow, DIK_LEFT, "kVK_LeftArrow"},
	{xr_kVK_RightArrow, DIK_RIGHT, "kVK_RightArrow"},
	{xr_kVK_DownArrow, DIK_DOWN, "kVK_DownArrow"},
	{xr_kVK_UpArrow, DIK_UP, "kVK_UpArrow"},
	{xr_kVK_ISO_Section, DIK_OEM_102, "kVK_ISO_Section"},
	{xr_kVK_JIS_Yen, DIK_YEN, "kVK_JIS_Yen"},
	{xr_kVK_JIS_Underscore, DIK_ABNT_C1, "kVK_JIS_Underscore"},
	{xr_kVK_JIS_KeypadComma, DIK_NUMPADCOMMA, "kVK_JIS_KeypadComma"},
	{xr_kVK_JIS_Eisu, DIK_NOCONVERT, "kVK_JIS_Eisu"},
	{xr_kVK_JIS_Kana, DIK_KANA, "kVK_JIS_Kana"},
};

const xr_dik_name_entry g_dik_names[] = {
	{DIK_ESCAPE, "Esc"},
	{DIK_MINUS, "-"},
	{DIK_EQUALS, "="},
	{DIK_BACK, "Backspace"},
	{DIK_TAB, "Tab"},
	{DIK_LBRACKET, "["},
	{DIK_RBRACKET, "]"},
	{DIK_RETURN, "Enter"},
	{DIK_LCONTROL, "Left Control"},
	{DIK_SEMICOLON, ";"},
	{DIK_APOSTROPHE, "'"},
	{DIK_GRAVE, "`"},
	{DIK_LSHIFT, "Shift"},
	{DIK_BACKSLASH, "\\"},
	{DIK_COMMA, ","},
	{DIK_PERIOD, "."},
	{DIK_SLASH, "/"},
	{DIK_RSHIFT, "Right Shift"},
	{DIK_MULTIPLY, "Num *"},
	{DIK_LMENU, "Left Command"},
	{DIK_SPACE, "Space"},
	{DIK_CAPITAL, "Caps Lock"},
	{DIK_NUMLOCK, "Num Lock"},
	{DIK_SCROLL, "Scroll Lock"},
	{DIK_SUBTRACT, "Num -"},
	{DIK_ADD, "Num +"},
	{DIK_DECIMAL, "Num ."},
	{DIK_OEM_102, "<"},
	{DIK_NUMPADEQUALS, "Num ="},
	{DIK_NUMPADENTER, "Num Enter"},
	{DIK_RCONTROL, "Right Control"},
	{DIK_NUMPADCOMMA, "Num ,"},
	{DIK_DIVIDE, "Num /"},
	{DIK_SYSRQ, "Sys Rq"},
	{DIK_RMENU, "Right Option"},
	{DIK_PAUSE, "Pause"},
	{DIK_HOME, "Home"},
	{DIK_UP, "Up"},
	{DIK_PRIOR, "Page Up"},
	{DIK_LEFT, "Left"},
	{DIK_RIGHT, "Right"},
	{DIK_END, "End"},
	{DIK_DOWN, "Down"},
	{DIK_NEXT, "Page Down"},
	{DIK_INSERT, "Insert"},
	{DIK_DELETE, "Delete"},
	{DIK_LWIN, "Left Option"},
	{DIK_RWIN, "Right Command"},
	{DIK_APPS, "Apps"},
	{DIK_KANA, "Kana"},
	{DIK_ABNT_C1, "Abnt C1"},
	{DIK_CONVERT, "Convert"},
	{DIK_NOCONVERT, "No Convert"},
	{DIK_YEN, "Yen"},
	{DIK_MUTE, "Mute"},
	{DIK_VOLUMEDOWN, "Volume Down"},
	{DIK_VOLUMEUP, "Volume Up"},
	{DIK_NUMPAD0, "Num 0"},
	{DIK_0, "0"},
	{DIK_NUMPAD1, "Num 1"},
	{DIK_1, "1"},
	{DIK_NUMPAD2, "Num 2"},
	{DIK_2, "2"},
	{DIK_NUMPAD3, "Num 3"},
	{DIK_3, "3"},
	{DIK_NUMPAD4, "Num 4"},
	{DIK_4, "4"},
	{DIK_NUMPAD5, "Num 5"},
	{DIK_5, "5"},
	{DIK_NUMPAD6, "Num 6"},
	{DIK_6, "6"},
	{DIK_NUMPAD7, "Num 7"},
	{DIK_7, "7"},
	{DIK_NUMPAD8, "Num 8"},
	{DIK_8, "8"},
	{DIK_NUMPAD9, "Num 9"},
	{DIK_9, "9"},
	{DIK_A, "A"},
	{DIK_B, "B"},
	{DIK_C, "C"},
	{DIK_D, "D"},
	{DIK_E, "E"},
	{DIK_F, "F"},
	{DIK_G, "G"},
	{DIK_H, "H"},
	{DIK_I, "I"},
	{DIK_J, "J"},
	{DIK_K, "K"},
	{DIK_L, "L"},
	{DIK_M, "M"},
	{DIK_N, "N"},
	{DIK_O, "O"},
	{DIK_P, "P"},
	{DIK_Q, "Q"},
	{DIK_R, "R"},
	{DIK_S, "S"},
	{DIK_T, "T"},
	{DIK_U, "U"},
	{DIK_V, "V"},
	{DIK_W, "W"},
	{DIK_X, "X"},
	{DIK_Y, "Y"},
	{DIK_Z, "Z"},
	{DIK_F1, "F1"},
	{DIK_F2, "F2"},
	{DIK_F3, "F3"},
	{DIK_F4, "F4"},
	{DIK_F5, "F5"},
	{DIK_F6, "F6"},
	{DIK_F7, "F7"},
	{DIK_F8, "F8"},
	{DIK_F9, "F9"},
	{DIK_F10, "F10"},
	{DIK_F11, "F11"},
	{DIK_F12, "F12"},
	{DIK_F13, "F13"},
	{DIK_F14, "F14"},
	{DIK_F15, "F15"},
};

// English names as DirectInput's DIPROP_KEYNAME reports them on a US layout.
// No Windows machine or in-repo list was available to verify them: every name
// here is reproduced from knowledge of DirectInput's English output, so the
// non-obvious ones (modifier names, "Num ..." keypad names, "Sys Rq", "<" for
// OEM_102, "Abnt C1", media names) are inferred.
}

int xr_vk_to_dik(unsigned vk)
{
	for (const xr_key_map_entry& e : g_key_map)
		if (e.vk == vk)
			return e.dik;
	return 0;
}

unsigned xr_dik_to_vk(int dik)
{
	if (dik == 0)
		return 0;
	for (const xr_key_map_entry& e : g_key_map)
		if (e.dik == dik)
			return e.vk;
	return 0;
}

bool xr_dik_has_vk(int dik)
{
	if (dik == 0)
		return false;
	for (const xr_key_map_entry& e : g_key_map)
		if (e.dik == dik)
			return true;
	return false;
}

const xr_key_map_entry* xr_key_map_entries(size_t* count)
{
	*count = sizeof(g_key_map) / sizeof(g_key_map[0]);
	return g_key_map;
}

const char* xr_dik_name(int dik)
{
	for (const xr_dik_name_entry& e : g_dik_names)
		if (e.dik == dik)
			return e.name;
	return nullptr;
}

const xr_dik_name_entry* xr_dik_name_entries(size_t* count)
{
	*count = sizeof(g_dik_names) / sizeof(g_dik_names[0]);
	return g_dik_names;
}
