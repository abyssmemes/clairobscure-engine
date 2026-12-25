#include "stdafx.h"
#include "GammaHost.h"
#include "CameraManager.h"
#include "xr_input.h"
#include "GammaStage.h"

HWND GammaHost::owner()
{
	static const HWND window = []
	{
		LPCSTR key = strstr(Core.Params, "-gre_host ");
		const HWND w = key ? HWND(size_t(_strtoui64(key + 10, nullptr, 10))) : nullptr;
		return IsWindow(w) ? w : nullptr;
	}();
	return window;
}

RECT GammaHost::place()
{
	int x = 0, y = 0, w = 1280, h = 720;
	if (LPCSTR key = strstr(Core.Params, "-gre_place ")) sscanf(key + 11, "%d,%d,%d,%d", &x, &y, &w, &h);
	w = _max(w, 320);
	h = _max(h, 200);
	return {x, y, x + w, y + h};
}

bool GammaHost::hidden() { return owner() && !gamma_loading.on && !IsWindowVisible(Device.m_hWnd); }

void GammaHost::giveBack()
{
	if (owner() && !IsWindowVisible(Device.m_hWnd) && GetForegroundWindow() == Device.m_hWnd) SetForegroundWindow(owner());
}

void GammaHost::step(int n)
{
	giveBack();
	if (!owner()) return;
	// A new game goes through the steps twice, the second time they are counted on
	static int base = 0, last = 0;
	if (n == Ready) base = last = 0;
	else
	{
		if (n < last) base += 40;
		last = n;
		n += base;
	}
	SetPropA(Device.m_hWnd, "clair.loading", HANDLE(INT_PTR(n)));
}

void GammaHost::clip(const RECT& r)
{
	if (gamma_eye.on || owner() && GetForegroundWindow() != Device.m_hWnd) return;
	ClipCursor(&r);
}

void GammaHost::pointer(bool free)
{
	// The next activation of the window looks at this to take the pointer
	const bool front = GetForegroundWindow() == Device.m_hWnd;
	Device.b_hide_cursor = front && !free;
	if (!front) return;
	if (free)
	{
		ClipCursor(nullptr);
		pInput->OnAppDeactivate();
		while (ShowCursor(TRUE) < 0) {}
		return;
	}
	while (ShowCursor(FALSE) >= 0) {}
	RECT r;
	GetClientRect(Device.m_hWnd, &r);
	MapWindowPoints(Device.m_hWnd, nullptr, reinterpret_cast<LPPOINT>(&r), 2);
	ClipCursor(&r);
	pInput->OnAppActivate();
}

void GammaHost::let_go()
{
	if (owner() && GetForegroundWindow() == Device.m_hWnd) SetForegroundWindow(owner());
}

void GammaHost::frame()
{
	if (!owner() || gamma_loading.on || hidden()) return;
	// Shift+F1 lets the pointer out, like in Unreal: the editor gets the focus and the player stays in the scene.
	// A click into the picture brings the pointer back.
	if (GetAsyncKeyState(VK_F1) & 0x8000 && GetAsyncKeyState(VK_SHIFT) & 0x8000 && GetForegroundWindow() == Device.m_hWnd)
		return let_go();
	static SIZE last = {};
	static u32 since = 0;
	RECT r;
	GetClientRect(Device.m_hWnd, &r);
	if (r.right != last.cx || r.bottom != last.cy) last = {r.right, r.bottom}, since = GetTickCount();
	if (r.right < 320 || r.bottom < 200 || (u32(r.right) == Device.dwWidth && u32(r.bottom) == Device.dwHeight)) return;
	if (GetTickCount() - since < 400 || GetAsyncKeyState(VK_LBUTTON) & 0x8000) return;
	Device.Reset();
}
