////////////////////////////////////////////////////////////////////////////
// Module : os_clipboard.cpp
// Created : 21.02.2008
// Author : Evgeniy Sokolov
// Description : os clipboard class implementation
////////////////////////////////////////////////////////////////////////////

#include "stdafx.h"
#pragma hdrstop
#include "os_clipboard.h"

#if defined(__APPLE__)
// The Darwin platform layer installs the AppKit pasteboard here at startup; the
// Win32 clipboard calls below are no-op shims on macOS. Text is CP1251. Read
// returns the full text length and copies at most size - 1 bytes plus NUL.
extern "C" {
__attribute__((visibility("default"))) void (*xr_darwin_clipboard_write)(const char* text) = nullptr;
__attribute__((visibility("default"))) size_t (*xr_darwin_clipboard_read)(char* buffer, size_t size) = nullptr;
}
#endif

void os_clipboard::copy_to_clipboard(LPCSTR buf)
{
#if defined(__APPLE__)
	if (xr_darwin_clipboard_write)
	{
		xr_darwin_clipboard_write(buf);
		return;
	}
#endif
	if (!OpenClipboard(0))
		return;
	u32 handle_size = (xr_strlen(buf) + 1) * sizeof(char);
	HGLOBAL handle = GlobalAlloc(GHND, handle_size);
	if (!handle)
	{
		CloseClipboard();
		return;
	}

	char* memory = (char*)GlobalLock(handle);
	xr_strcpy(memory, handle_size, buf);
	GlobalUnlock(handle);
	EmptyClipboard();
	SetClipboardData(CF_TEXT, handle);
	CloseClipboard();
}

void os_clipboard::paste_from_clipboard(LPSTR buffer, u32 const& buffer_size)
{
	VERIFY(buffer);
	VERIFY(buffer_size > 0);

	HGLOBAL hmem = nullptr;
#if defined(__APPLE__)
	if (xr_darwin_clipboard_read)
	{
		if (!xr_darwin_clipboard_read(buffer, buffer_size))
			return;
	}
	else
#endif
	{
	if (!OpenClipboard(0))
		return;

	hmem = GetClipboardData(CF_TEXT);
	if (!hmem)
		return;

	LPCSTR clipdata = (LPCSTR)GlobalLock(hmem);
	strncpy_s(buffer, buffer_size, clipdata, buffer_size - 1);
	buffer[buffer_size - 1] = 0;
	}
	for (u32 i = 0; i < strlen(buffer); ++i)
	{
		char c = buffer[i];
		if (((isprint(c) == 0) && (c != char(-1))) || c == '\t' || c == '\n') // "я" = -1
		{
			buffer[i] = ' ';
		}
	}

	GlobalUnlock(hmem);
	CloseClipboard();
}

void os_clipboard::update_clipboard(LPCSTR string)
{
#if defined(__APPLE__)
	if (xr_darwin_clipboard_read && xr_darwin_clipboard_write)
	{
		const size_t existing = xr_darwin_clipboard_read(nullptr, 0);
		xr_vector<char> text(existing + xr_strlen(string) + 1, 0);
		xr_darwin_clipboard_read(text.data(), existing + 1);
		memcpy(text.data() + existing, string, xr_strlen(string));
		xr_darwin_clipboard_write(text.data());
		return;
	}
#endif
	if (!OpenClipboard(0))
		return;

	HGLOBAL handle = GetClipboardData(CF_TEXT);
	if (!handle)
	{
		CloseClipboard();
		copy_to_clipboard(string);
		return;
	}

	LPSTR memory = (LPSTR)GlobalLock(handle);
	int memory_length = (int)strlen(memory);
	int string_length = (int)strlen(string);
	int buffer_size = (memory_length + string_length + 1) * sizeof(char);
#ifndef _EDITOR
	LPSTR buffer = (LPSTR)_alloca(buffer_size);
#else // #ifndef _EDITOR
    LPSTR buffer = (LPSTR)xr_alloc<char>( buffer_size );
#endif // #ifndef _EDITOR
	xr_strcpy(buffer, buffer_size, memory);
	GlobalUnlock(handle);

	xr_strcat(buffer, buffer_size, string);
	CloseClipboard();
	copy_to_clipboard(buffer);
#ifdef _EDITOR
    xr_free (buffer);
#endif // #ifdef _EDITOR
}
