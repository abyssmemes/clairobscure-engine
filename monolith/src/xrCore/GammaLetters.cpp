#include "stdafx.h"
#pragma hdrstop
#include "GammaLetters.h"

namespace
{
constexpr UINT Game = 1251;
bool plain(LPCSTR s)
{
	for (; *s; ++s)
		if (*s & 0x80) return false;
	return true;
}
bool utf8(LPCSTR s) { return MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s, -1, nullptr, 0) > 0; }
}
void GammaLetters::path(LPSTR s, size_t size)
{
	if (plain(s) || utf8(s)) return;
	// Folder by folder: scripts put a name from the game after a path from the disk
	string_path was, part, out;
	wchar_t w[sizeof(string_path)];
	xr_strcpy(was, s);
	out[0] = 0;
	for (LPCSTR at = was; *at;)
	{
		size_t n = strcspn(at, "\\/");
		if (at[n]) ++n;
		strncpy_s(part, at, n);
		if (!plain(part) && !utf8(part))
		{
			string_path one;
			if (MultiByteToWideChar(Game, 0, part, -1, w, int(std::size(w))) && WideCharToMultiByte(CP_UTF8, 0, w, -1, one, sizeof(one), nullptr, nullptr))
				xr_strcpy(part, one);
		}
		if (xr_strlen(out) + xr_strlen(part) >= sizeof(out)) return;
		xr_strcat(out, part);
		at += n;
	}
	if (xr_strlen(out) < size) xr_strcpy(s, size, out);
}
void GammaLetters::text(LPSTR s, size_t size)
{
	if (plain(s) || !utf8(s)) return;
	string_path out;
	wchar_t w[sizeof(string_path)];
	BOOL lost = FALSE;
	if (MultiByteToWideChar(CP_UTF8, 0, s, -1, w, int(std::size(w))) &&
		WideCharToMultiByte(Game, WC_NO_BEST_FIT_CHARS, w, -1, out, sizeof(out), nullptr, &lost) && !lost)
		xr_strcpy(s, size, out);
}
int GammaLetters::wide(LPCSTR s, wchar_t* to, int size) { return MultiByteToWideChar(Game, 0, s, -1, to, size); }
int GammaLetters::narrow(const wchar_t* s, LPSTR to, int size) { return WideCharToMultiByte(Game, 0, s, -1, to, size, nullptr, nullptr); }
