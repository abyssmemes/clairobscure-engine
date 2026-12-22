// stdafx leaves out the parts of windows.h that GDI+ needs, so they come first and this file has no precompiled header.
#define NOMINMAX
#include <windows.h>
#include <objidl.h>
#include "stdafx.h"
#include "GammaThanks.h"
#include "IGame_Level.h"
#include "IGame_Persistent.h"
#include <process.h>
#include <algorithm>
namespace Gdiplus { using std::min; using std::max; }
#include <gdiplus.h>
#pragma comment(lib, "gdiplus.lib")
#pragma comment(lib, "msimg32.lib")

#include "resource.h"

namespace GammaThanks
{
using namespace Gdiplus;

struct Line { WCHAR name[96], about[96]; HICON picture; bool main; };
struct Place { RectF at; const Line* line; float size; };
constexpr int maxLines = 512, maxPlaces = 160;
constexpr UINT fadeMs = 900, pageMs = 7000, pictureMs = 2500;

static Line lines[maxLines];
static int count = 0;
static volatile LONG ready = 0, closing = 0, shown = 0;
static HANDLE thread = nullptr;
static HINSTANCE module_ = nullptr;
static HBITMAP splash = nullptr;
static int width, height, mainLines = 0, next = 0;
static HDC pages[2] = {};
static HBITMAP bits[2] = {};
static u32 seed;

static float random(float from, float to)
{
	seed = seed * 214013 + 2531011;
	return from + (to - from) * float((seed >> 16) & 0x7fff) / 32767.f;
}

static int pictureSide(float px) { return int(px * 2.2f); }

static void paintPicture(HDC to)
{
	RECT all = {0, 0, width, height};
	FillRect(to, &all, HBRUSH(GetStockObject(BLACK_BRUSH)));
	BITMAP b = {};
	if (!splash || !GetObject(splash, sizeof b, &b)) return;
	HDC from = CreateCompatibleDC(to);
	HGDIOBJ was = SelectObject(from, splash);
	const float k = std::min(1.f, std::min(width * .8f / b.bmWidth, height * .8f / b.bmHeight));
	const int w = int(b.bmWidth * k), h = int(b.bmHeight * k);
	SetStretchBltMode(to, HALFTONE);
	StretchBlt(to, (width - w) / 2, (height - h) / 2, w, h, from, 0, 0, b.bmWidth, b.bmHeight, SRCCOPY);
	SelectObject(from, was);
	DeleteDC(from);
}

static bool write(Graphics& g, const Line& line, float size, Place* places, int& used, float around)
{
	FontFamily family(L"Segoe UI");
	const float px = size * height / 1440.f;
	Font big(&family, px, line.main ? FontStyleBold : FontStyleRegular, UnitPixel);
	Font minor(&family, std::max(11.f, px * .52f), FontStyleRegular, UnitPixel);
	RectF a, b;
	g.MeasureString(line.name, -1, &big, PointF(0, 0), &a);
	g.MeasureString(line.about, -1, &minor, PointF(0, 0), &b);
	const int side = pictureSide(px);
	const HICON logo = line.picture;
	const float icon = logo ? float(side) : 0;
	const float w = std::max(std::max(a.Width, b.Width), icon), h = icon + a.Height + b.Height * .9f;
	RectF box;
	bool free = false;
	for (int attempt = 0; attempt < 220 && !free; ++attempt)
	{
		box = RectF(random(width * .02f, width * .98f - w), random(height * .03f, height * .97f - h), w, h);
		if (box.X < 0) break;
		RectF wide = box;
		wide.Inflate(around * height / 1440.f, around * .55f * height / 1440.f);
		free = true;
		for (int i = 0; i < used && free; ++i) free = !wide.IntersectsWith(places[i].at);
	}
	if (free && used < maxPlaces)
	{
		places[used++].at = box;
		StringFormat middle;
		middle.SetAlignment(StringAlignmentCenter);
		middle.SetFormatFlags(StringFormatFlagsNoWrap);
		const BYTE tone = BYTE(line.main ? 235 : random(140, 205));
		SolidBrush bright(Color(255, tone, tone, tone)), dim(Color(255, BYTE(tone * .68f), BYTE(tone * .68f), BYTE(tone * .68f)));
		if (logo)
		{
			HDC to = g.GetHDC();
			DrawIconEx(to, int(box.X + (w - icon) / 2), int(box.Y), logo, side, side, 0, nullptr, DI_NORMAL);
			g.ReleaseHDC(to);
		}
		g.DrawString(line.name, -1, &big, RectF(box.X - 20, box.Y + icon, w + 40, a.Height), &middle, &bright);
		g.DrawString(line.about, -1, &minor, RectF(box.X - 20, box.Y + icon + a.Height * .92f, w + 40, b.Height), &middle, &dim);
	}
	return free;
}

static void paintNames(HDC to)
{
	Graphics g(to);
	g.Clear(Color(255, 0, 0, 0));
	g.SetTextRenderingHint(TextRenderingHintAntiAlias);
	g.SetSmoothingMode(SmoothingModeHighQuality);
	g.SetInterpolationMode(InterpolationModeHighQualityBicubic);
	static Place places[maxPlaces];
	int used = 0;

	FontFamily family(L"Segoe UI Light");
	Font title(&family, height * .072f, FontStyleRegular, UnitPixel);
	const WCHAR* words = L"Thank you for your work!";
	RectF size;
	g.MeasureString(words, -1, &title, PointF(0, 0), &size);
	RectF at((width - size.Width) / 2, (height - size.Height) / 2, size.Width, size.Height);
	SolidBrush white(Color(255, 245, 245, 245));
	g.DrawString(words, -1, &title, PointF(at.X, at.Y), &white);
	at.Inflate(height * .03f, height * .015f);
	places[used++].at = at;

	for (int i = 0; i < mainLines; ++i) write(g, lines[i], 38, places, used, 26);
	// Authors take turns, so that nobody is left out while the game keeps loading.
	const int authors = count - mainLines;
	for (int i = 0, failed = 0; i < authors && failed < 6 && used < 78; ++i)
	{
		if (write(g, lines[mainLines + next], random(20, 28), places, used, 16)) failed = 0;
		else ++failed;
		next = (next + 1) % authors;
	}
}

static LRESULT CALLBACK procedure(HWND window, UINT message, WPARAM w, LPARAM l)
{
	if (message == WM_ERASEBKGND) return 1;
	if (message == WM_SETCURSOR) { SetCursor(nullptr); return TRUE; }
	if (message == WM_MOUSEACTIVATE) return MA_NOACTIVATE;
	if (message == WM_CLOSE) return 0;
	return DefWindowProc(window, message, w, l);
}

static void show(HWND window, HDC screen, HDC mix, float old, float fresh)
{
	RECT all = {0, 0, width, height};
	FillRect(mix, &all, HBRUSH(GetStockObject(BLACK_BRUSH)));
	const float parts[2] = {old, fresh};
	for (int i = 0; i < 2; ++i)
	{
		if (parts[i] <= 0) continue;
		const BLENDFUNCTION blend = {AC_SRC_OVER, 0, BYTE(255 * std::min(1.f, parts[i])), 0};
		AlphaBlend(mix, 0, 0, width, height, pages[i], 0, 0, width, height, blend);
	}
	BitBlt(screen, 0, 0, width, height, mix, 0, 0, SRCCOPY);
	ValidateRect(window, nullptr);
}

static unsigned __stdcall work(void*)
{
	ULONG_PTR token = 0;
	GdiplusStartupInput input;
	GdiplusStartup(&token, &input, nullptr);
	WNDCLASS type = {};
	type.lpfnWndProc = procedure;
	type.hInstance = module_;
	type.lpszClassName = "ClairObscureThanks";
	type.hIcon = LoadIcon(module_, MAKEINTRESOURCE(IDI_ICON1));
	RegisterClass(&type);
	width = GetSystemMetrics(SM_CXSCREEN);
	height = GetSystemMetrics(SM_CYSCREEN);
	seed = GetTickCount();
	const DWORD process = GetCurrentProcessId();
	HWND window = CreateWindowEx(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, type.lpszClassName, "Clair Obscure Engine",
		WS_POPUP, 0, 0, width, height, nullptr, nullptr, module_, nullptr);
	HDC screen = GetDC(window), mix = CreateCompatibleDC(screen);
	HBITMAP mixed = CreateCompatibleBitmap(screen, width, height);
	HGDIOBJ first = SelectObject(mix, mixed), firsts[2];
	for (int i = 0; i < 2; ++i)
	{
		pages[i] = CreateCompatibleDC(screen);
		bits[i] = CreateCompatibleBitmap(screen, width, height);
		firsts[i] = SelectObject(pages[i], bits[i]);
	}
	paintPicture(pages[1]);

	const DWORD start = GetTickCount();
	DWORD turned = start, ending = 0;
	bool visible = false, started = false, fading = true, names = false;
	for (;;)
	{
		MSG m;
		while (PeekMessage(&m, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage(&m); DispatchMessage(&m); }
		const DWORD now = GetTickCount();

		// Never lie over an error message or over another program the player switched to.
		const HWND front = GetForegroundWindow();
		DWORD owner = 0;
		if (front) GetWindowThreadProcessId(front, &owner);
		const bool own = owner == process && (front == Device.m_hWnd || front == window);
		started |= front && front == Device.m_hWnd;
		const bool wanted = !front || own || (owner != process && !started);
		if (wanted)
		{
			if (!visible) { ShowWindow(window, started ? SW_SHOWNOACTIVATE : SW_SHOW); if (!started) SetForegroundWindow(window); show(window, screen, mix, 0, fading ? 0.f : 1.f); }
			SetWindowPos(window, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
		}
		else if (visible) ShowWindow(window, SW_HIDE);
		visible = wanted;

		if (InterlockedCompareExchange(&closing, 0, 0))
		{
			if (!ending) ending = now;
			const float t = float(now - ending) / 350.f;
			if (t >= 1 || !visible) break;
			SetWindowLong(window, GWL_EXSTYLE, GetWindowLong(window, GWL_EXSTYLE) | WS_EX_LAYERED);
			SetLayeredWindowAttributes(window, 0, BYTE(255 * (1 - t)), LWA_ALPHA);
			Sleep(12);
			continue;
		}
		if (fading)
		{
			const float t = std::min(1.f, float(now - turned) / fadeMs);
			// The old page goes first, the new one comes after it: two texts are never seen at once.
			if (visible) show(window, screen, mix, std::max(0.f, 1 - 2 * t), names ? std::max(0.f, 2 * t - 1) : t);
			fading = t < 1;
		}
		else if (InterlockedCompareExchange(&ready, 0, 0) && now - turned > (names ? pageMs : pictureMs))
		{
			BitBlt(pages[0], 0, 0, width, height, pages[1], 0, 0, SRCCOPY);
			paintNames(pages[1]);
			names = fading = true;
			turned = GetTickCount();
		}
		else if (visible && GetUpdateRect(window, nullptr, FALSE)) show(window, screen, mix, 0, 1);
		Sleep(fading ? 12 : 60);
	}
	SelectObject(mix, first);
	DeleteObject(mixed);
	DeleteDC(mix);
	for (int i = 0; i < 2; ++i) { SelectObject(pages[i], firsts[i]); DeleteObject(bits[i]); DeleteDC(pages[i]); }
	ReleaseDC(window, screen);
	DestroyWindow(window);
	if (splash) DeleteObject(splash);
	for (int i = 0; i < count; ++i) if (lines[i].picture) DestroyIcon(lines[i].picture);
	GdiplusShutdown(token);
	return 0;
}

void open(HINSTANCE instance, HBITMAP picture)
{
	module_ = instance;
	splash = picture;
	thread = HANDLE(_beginthreadex(nullptr, 0, work, nullptr, 0, nullptr));
}

static void take(WCHAR* to, int size, LPCSTR from, LPCSTR end)
{
	while (from < end && *from == ' ') ++from;
	while (end > from && (end[-1] == ' ' || end[-1] == '\r')) --end;
	to[MultiByteToWideChar(CP_UTF8, 0, from, int(end - from), to, size - 1)] = 0;
}

// A picture either lies next to the list, maybe inside a mod, or belongs to the installed game.
static HICON picture(const WCHAR* name)
{
	const int side = pictureSide(38 * GetSystemMetrics(SM_CYSCREEN) / 1440.f);
	string_path plain, path;
	xr_sprintf(plain, "gamma_ray\\%S", name);
	if (!FS.exist(path, "$game_config$", plain))
	{
		FS.update_path(path, "$fs_root$", plain + xr_strlen("gamma_ray\\"));
		return HICON(LoadImage(nullptr, path, IMAGE_ICON, side, side, LR_LOADFROMFILE));
	}
	IReader* r = FS.r_open(path);
	BYTE* data = (BYTE*)r->pointer();
	const int size = r->elapsed();
	HICON icon = nullptr;
	// The table of a file differs from that of a program: 16 bytes for a picture, the last 8 tell its size and place.
	// The smallest one that is large enough is taken, or else the largest.
	int best = 0, length = 0, place = 0;
	for (int k = 0; size > 6 && k < *(WORD*)(data + 4) && 22 + k * 16 <= size; ++k)
	{
		const BYTE* e = data + 6 + k * 16;
		const int w = *e ? *e : 256;
		if (!best || (best < side ? w > best : w >= side && w < best)) { best = w; length = *(int*)(e + 8); place = *(int*)(e + 12); }
	}
	if (best && place + length <= size) icon = CreateIconFromResourceEx(data + place, length, TRUE, 0x30000, side, side, LR_DEFAULTCOLOR);
	FS.r_close(r);
	return icon;
}

void names()
{
	string_path file;
	if (!thread || !FS.exist(file, "$game_config$", "gamma_ray\\thanks.txt")) return;
	IReader* r = FS.r_open(file);
	LPCSTR at = LPCSTR(r->pointer()), end = at + r->elapsed();
	while (at < end && count < maxLines)
	{
		LPCSTR stop = std::find(at, end, '\n');
		Line& line = lines[count];
		line.main = *at == '*';
		LPCSTR part = at + line.main, cut = std::find(part, stop, '|');
		if (cut < stop)
		{
			LPCSTR last = std::find(cut + 1, stop, '|');
			take(line.name, 96, part, cut);
			take(line.about, 96, cut + 1, last);
			WCHAR name[64] = L"";
			if (last < stop) take(name, 64, last + 1, stop);
			line.picture = name[0] ? picture(name) : nullptr;
			mainLines += line.main;
			++count;
		}
		at = stop + 1;
	}
	FS.r_close(r);
	// Everyone has the same chance to be on the first page.
	seed = GetTickCount();
	for (int i = count - 1; i > mainLines; --i) std::swap(lines[i], lines[mainLines + int(random(0, .999f) * (i - mainLines + 1))]);
	if (count > mainLines) InterlockedExchange(&ready, 1);
}

void frame()
{
	if (!thread || closing) return;
	static u32 frames = 0;
	const bool menu = g_pGamePersistent && g_pGamePersistent->m_pMainMenu && g_pGamePersistent->m_pMainMenu->IsActive();
	if (menu || g_pGameLevel) ++frames;
	if (frames > 2) close();
}

void close()
{
	if (!thread || closing) return;
	InterlockedExchange(&closing, 1);
	Msg("* GRE thanks: closed, %d names", count);
	CloseHandle(thread);
}
}
