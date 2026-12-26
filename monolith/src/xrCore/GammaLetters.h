#pragma once
// The process speaks UTF-8 with Windows (the manifest says so), so any letters may be in a path on any computer.
// Texts of the game stay in Windows-1251. Names go from one to the other here, at the door of the file system.
namespace GammaLetters
{
// A name written by the game becomes a name on the disk; one that is UTF-8 already stays
XRCORE_API void path(LPSTR s, size_t size);
// A name on the disk becomes a text the game can show; one with letters the game has not got stays
XRCORE_API void text(LPSTR s, size_t size);
// Between the letters of the game and those of Windows
XRCORE_API int wide(LPCSTR s, wchar_t* to, int size);
XRCORE_API int narrow(const wchar_t* s, LPSTR to, int size);
}
