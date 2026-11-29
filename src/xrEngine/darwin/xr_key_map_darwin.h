#pragma once
// macOS key mapping: Carbon virtual key code (NSEvent.keyCode) -> DirectInput
// scancode (DIK_*), plus the English DIK display-name table.
//
// Evidence that NSEvent.keyCode is a Carbon virtual key code and NOT a USB HID
// usage: the SDK header
//   <SDK>/System/Library/Frameworks/Carbon.framework/Frameworks/
//     HIToolbox.framework/Headers/Events.h
// documents the kVK_* constants as "the virtual keycodes defined originally in
// Inside Mac Volume V ... they identify physical keys on a keyboard", with
// kVK_ANSI_A = 0x00, kVK_ANSI_S = 0x01 ... (HID usage for A would be 0x04).
// The values are position based, like DIK. GCKeyCode (GameController) is the
// one that carries HID usages; do not mix the two.
//
// This module is pure C++ with no AppKit or Carbon dependency; the kVK values
// below are copied from Events.h.
#include <cstddef>

// Every kVK value used by the table: X(name-without-kVK_-prefix, value).
#define XR_KVK_LIST(X) \
	X(ANSI_A, 0x00) X(ANSI_S, 0x01) X(ANSI_D, 0x02) X(ANSI_F, 0x03) \
	X(ANSI_H, 0x04) X(ANSI_G, 0x05) X(ANSI_Z, 0x06) X(ANSI_X, 0x07) \
	X(ANSI_C, 0x08) X(ANSI_V, 0x09) X(ANSI_B, 0x0B) X(ANSI_Q, 0x0C) \
	X(ANSI_W, 0x0D) X(ANSI_E, 0x0E) X(ANSI_R, 0x0F) X(ANSI_Y, 0x10) \
	X(ANSI_T, 0x11) X(ANSI_1, 0x12) X(ANSI_2, 0x13) X(ANSI_3, 0x14) \
	X(ANSI_4, 0x15) X(ANSI_6, 0x16) X(ANSI_5, 0x17) X(ANSI_Equal, 0x18) \
	X(ANSI_9, 0x19) X(ANSI_7, 0x1A) X(ANSI_Minus, 0x1B) X(ANSI_8, 0x1C) \
	X(ANSI_0, 0x1D) X(ANSI_RightBracket, 0x1E) X(ANSI_O, 0x1F) X(ANSI_U, 0x20) \
	X(ANSI_LeftBracket, 0x21) X(ANSI_I, 0x22) X(ANSI_P, 0x23) X(ANSI_L, 0x25) \
	X(ANSI_J, 0x26) X(ANSI_Quote, 0x27) X(ANSI_K, 0x28) X(ANSI_Semicolon, 0x29) \
	X(ANSI_Backslash, 0x2A) X(ANSI_Comma, 0x2B) X(ANSI_Slash, 0x2C) X(ANSI_N, 0x2D) \
	X(ANSI_M, 0x2E) X(ANSI_Period, 0x2F) X(ANSI_Grave, 0x32) \
	X(ANSI_KeypadDecimal, 0x41) X(ANSI_KeypadMultiply, 0x43) X(ANSI_KeypadPlus, 0x45) \
	X(ANSI_KeypadClear, 0x47) X(ANSI_KeypadDivide, 0x4B) X(ANSI_KeypadEnter, 0x4C) \
	X(ANSI_KeypadMinus, 0x4E) X(ANSI_KeypadEquals, 0x51) \
	X(ANSI_Keypad0, 0x52) X(ANSI_Keypad1, 0x53) X(ANSI_Keypad2, 0x54) X(ANSI_Keypad3, 0x55) \
	X(ANSI_Keypad4, 0x56) X(ANSI_Keypad5, 0x57) X(ANSI_Keypad6, 0x58) X(ANSI_Keypad7, 0x59) \
	X(ANSI_Keypad8, 0x5B) X(ANSI_Keypad9, 0x5C) \
	X(Return, 0x24) X(Tab, 0x30) X(Space, 0x31) X(Delete, 0x33) X(Escape, 0x35) \
	X(Command, 0x37) X(Shift, 0x38) X(CapsLock, 0x39) X(Option, 0x3A) X(Control, 0x3B) \
	X(RightCommand, 0x36) X(RightShift, 0x3C) X(RightOption, 0x3D) X(RightControl, 0x3E) \
	X(Function, 0x3F) X(F17, 0x40) X(VolumeUp, 0x48) X(VolumeDown, 0x49) X(Mute, 0x4A) \
	X(F18, 0x4F) X(F19, 0x50) X(F20, 0x5A) \
	X(F5, 0x60) X(F6, 0x61) X(F7, 0x62) X(F3, 0x63) X(F8, 0x64) X(F9, 0x65) X(F11, 0x67) \
	X(F13, 0x69) X(F16, 0x6A) X(F14, 0x6B) X(F10, 0x6D) X(ContextualMenu, 0x6E) \
	X(F12, 0x6F) X(F15, 0x71) X(Help, 0x72) X(Home, 0x73) X(PageUp, 0x74) \
	X(ForwardDelete, 0x75) X(F4, 0x76) X(End, 0x77) X(F2, 0x78) X(PageDown, 0x79) \
	X(F1, 0x7A) X(LeftArrow, 0x7B) X(RightArrow, 0x7C) X(DownArrow, 0x7D) X(UpArrow, 0x7E) \
	X(ISO_Section, 0x0A) \
	X(JIS_Yen, 0x5D) X(JIS_Underscore, 0x5E) X(JIS_KeypadComma, 0x5F) \
	X(JIS_Eisu, 0x66) X(JIS_Kana, 0x68)

// Named constants, spelled xr_kVK_<name> so they never collide with Carbon.
enum xr_kVK : unsigned {
#define XR_KVK_ENUM(n, v) xr_kVK_##n = v,
	XR_KVK_LIST(XR_KVK_ENUM)
#undef XR_KVK_ENUM
};

// Forward lookup: 0 means "no mapping" (0 is not a valid DIK).
// Command and Option use distinct game identities; see the mapping table.
// Unmapped on purpose: Fn;
// F16..F20 (DIK has no code); media keys that never arrive as key events.
// Not available on Mac keyboards: Pause, Scroll Lock, Print Screen (DIK_SYSRQ),
// Insert (kVK_Help is mapped to DIK_INSERT instead).
int xr_vk_to_dik(unsigned vk);

// Reverse lookup. Returns 0 when no virtual key maps to the DIK.
// Careful: 0 is also a valid virtual key (kVK_ANSI_A), so a 0 result is
// ambiguous. Use xr_dik_has_vk to tell "the A key" from "no key".
unsigned xr_dik_to_vk(int dik);

// True when some virtual key maps to the DIK.
bool xr_dik_has_vk(int dik);

// Bounds for iteration in tests / tools.
struct xr_key_map_entry
{
	unsigned vk;
	int dik;
	const char* vk_name; // "kVK_..." spelling
};
const xr_key_map_entry* xr_key_map_entries(size_t* count);

// English display name for a DIK as shown in the key-binding screen, or
// nullptr if the DIK has no name (same effect as get_dik_name() returning
// false, so callers fall back to the internal "kXXX" name).
const char* xr_dik_name(int dik);

// DIK -> name table access for tests.
struct xr_dik_name_entry
{
	int dik;
	const char* name;
};
const xr_dik_name_entry* xr_dik_name_entries(size_t* count);
