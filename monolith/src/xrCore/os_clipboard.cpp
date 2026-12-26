////////////////////////////////////////////////////////////////////////////
// Module : os_clipboard.cpp
// Created : 21.02.2008
// Author : Evgeniy Sokolov
// Description : os clipboard class implementation
////////////////////////////////////////////////////////////////////////////

#include "stdafx.h"
#pragma hdrstop
#include "os_clipboard.h"
#include "GammaLetters.h"

static xr_string taken(HGLOBAL handle)
{
	const auto* w = (const wchar_t*)GlobalLock(handle);
	if (!w) return {};
	xr_string out;
	out.resize(wcslen(w) + 1);
	GammaLetters::narrow(w, out.data(), int(out.size()));
	out.pop_back();
	GlobalUnlock(handle);
	return out;
}

void os_clipboard::copy_to_clipboard(LPCSTR buf)
{
	if (!OpenClipboard(0))
		return;
	u32 handle_size = (xr_strlen(buf) + 1) * sizeof(wchar_t);
	HGLOBAL handle = GlobalAlloc(GHND, handle_size);
	if (!handle)
	{
		CloseClipboard();
		return;
	}

	GammaLetters::wide(buf, (wchar_t*)GlobalLock(handle), handle_size / sizeof(wchar_t));
	GlobalUnlock(handle);
	EmptyClipboard();
	SetClipboardData(CF_UNICODETEXT, handle);
	CloseClipboard();
}

void os_clipboard::paste_from_clipboard(LPSTR buffer, u32 const& buffer_size)
{
	VERIFY(buffer);
	VERIFY(buffer_size > 0);

	if (!OpenClipboard(0))
		return;

	HGLOBAL hmem = GetClipboardData(CF_UNICODETEXT);
	if (!hmem)
	{
		CloseClipboard();
		return;
	}

	const xr_string clipdata = taken(hmem);
	strncpy_s(buffer, buffer_size, clipdata.c_str(), buffer_size - 1);
	buffer[buffer_size - 1] = 0;
	for (u32 i = 0; i < strlen(buffer); ++i)
	{
		char c = buffer[i];
		if (((u8(c) < 32 || c == 127) && (c != char(-1))) || c == '\t' || c == '\n') // "ÿ" = -1
		{
			buffer[i] = ' ';
		}
	}

	CloseClipboard();
}

void os_clipboard::update_clipboard(LPCSTR string)
{
	if (!OpenClipboard(0))
		return;

	HGLOBAL handle = GetClipboardData(CF_UNICODETEXT);
	if (!handle)
	{
		CloseClipboard();
		copy_to_clipboard(string);
		return;
	}

	const xr_string memory = taken(handle);
	int memory_length = (int)memory.size();
	int string_length = (int)strlen(string);
	int buffer_size = (memory_length + string_length + 1) * sizeof(char);
#ifndef _EDITOR
	LPSTR buffer = (LPSTR)_alloca(buffer_size);
#else // #ifndef _EDITOR
    LPSTR buffer = (LPSTR)xr_alloc<char>( buffer_size );
#endif // #ifndef _EDITOR
	xr_strcpy(buffer, buffer_size, memory.c_str());

	xr_strcat(buffer, buffer_size, string);
	CloseClipboard();
	copy_to_clipboard(buffer);
#ifdef _EDITOR
    xr_free (buffer);
#endif // #ifdef _EDITOR
}
