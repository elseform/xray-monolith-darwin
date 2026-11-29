#pragma once
// Keyboard-layout and text services of the native input layer (native port, native port).
// Implemented over Carbon's Text Input Sources and CoreFoundation in
// xr_text_darwin.cpp, which includes none of the Win32 shim headers (their
// type names collide with Carbon's), so this interface uses plain C++ types.

// Translate a macOS virtual key code plus modifiers through the current keyboard
// layout and convert the result to Windows-1251 (the game's edit fields are CP1251).
// altgr is the right Option key, the only Option use that changes the character.
// Returns false for control characters, dead keys and characters CP1251 cannot hold.
bool xr_text_translate_cp1251(unsigned vk, bool shift, bool caps, bool ctrl, bool altgr, char* dest, int dest_size);

// Windows language id (LANGID) of the current keyboard layout: 0x0419 for Russian,
// 0x0409 otherwise. Used to pick the ANSI code page for the ImGui character feed.
unsigned xr_text_keyboard_langid();

// ANSI code page that goes with a LANGID (1251 for Russian, 1252 otherwise).
unsigned xr_text_langid_codepage(unsigned langid);

// Caps Lock is currently on.
bool xr_text_caps_lock_on();

// Select the next enabled keyboard layout (ActivateKeyboardLayout(HKL_NEXT)).
void xr_text_next_layout();
