#include "stdafx.h"
#include "uicursor.h"

#include "ui/UIStatic.h"
#include "ui/UIBtnHint.h"
#include "xrEngine/IInputReceiver.h"

#define C_DEFAULT	D3DCOLOR_XRGB(0xff,0xff,0xff)

CUICursor::CUICursor()
	: m_static(NULL), m_sign(NULL), m_b_use_win_cursor(false)
{
	bVisible = false;
	vPrevPos.set(0.0f, 0.0f);
	vPos.set(0.f, 0.f);
	InitInternal();
	Device.seqRender.Add(this, -3/*2*/);
	Device.seqResolutionChanged.Add(this);
}

//--------------------------------------------------------------------
CUICursor::~CUICursor()
{
	xr_delete(m_static);
	xr_delete(m_sign);
	Device.seqRender.Remove(this);
	Device.seqResolutionChanged.Remove(this);
}

void CUICursor::OnScreenResolutionChanged()
{
	xr_delete(m_static);
	xr_delete(m_sign);
	InitInternal();
}

void CUICursor::InitInternal()
{
	m_static = xr_new<CUIStatic>();
	m_static->InitTextureEx("ui\\clair_pointer", "hud\\cursor");
	m_static->SetTextureRect(Frect().set(0.f, 0.f, 256.f, 256.f));
	Fvector2 sz;
	sz.set(30.f * UI().get_current_kx(), 30.f);
	m_sign = xr_new<CUIStatic>();
	m_sign->InitTextureEx("ui\\clair_pointer_sign", "hud\\cursor");
	m_sign->SetTextureRect(Frect().set(0.f, 0.f, 128.f, 128.f));
	m_sign->SetWndSize(Fvector2().set(14.f, 14.f));
	m_sign->SetStretchTexture(true);
	m_sign->EnableHeading(true);

	m_static->SetWndSize(sz);
	m_static->SetStretchTexture(true);

	u32 screen_size_x = GetSystemMetrics(SM_CXSCREEN);
	u32 screen_size_y = GetSystemMetrics(SM_CYSCREEN);
	m_b_use_win_cursor = (screen_size_y >= Device.dwHeight && screen_size_x >= Device.dwWidth);
}

//--------------------------------------------------------------------
u32 last_render_frame = 0;

void CUICursor::OnRender()
{
	g_btnHint->OnRender();
	g_statHint->OnRender();

	if (!IsVisible()) return;
#ifdef DEBUG
	VERIFY(last_render_frame != Device.dwFrame);
	last_render_frame = Device.dwFrame;

	if(bDebug)
	{
	CGameFont* F		= UI().Font().pFontDI;
	F->SetAligment		(CGameFont::alCenter);
	F->SetHeightI		(0.02f);
	F->OutSetI			(0.f,-0.9f);
	F->SetColor			(0xffffffff);
	Fvector2			pt = GetCursorPosition();
	F->OutNext			("%f-%f",pt.x, pt.y);
	}
#endif

	u32 curFrame = Device.dwFrame;
	if (curFrame == last_render_frame)
		return;

	const float kx = UI().get_current_kx();
	m_static->SetWndPos(Fvector2().set(vPos.x - 1.17f * kx, vPos.y - 1.17f)); // the tip of the blade is the point
	m_static->Update();
	m_static->Draw();
	m_sign->SetWndPos(Fvector2().set(vPos.x + (15.4f - 7.f) * kx, vPos.y + 18.4f - 7.f));
	m_sign->SetHeading(fmodf(Device.dwTimeContinual * .0007f, PI_MUL_2));
	m_sign->Update();
	m_sign->Draw();

	last_render_frame = curFrame;
}

Fvector2 CUICursor::GetCursorPosition()
{
	return vPos;
}

Fvector2 CUICursor::GetCursorPositionDelta()
{
	Fvector2 res_delta;

	res_delta.x = vPos.x - vPrevPos.x;
	res_delta.y = vPos.y - vPrevPos.y;
	return res_delta;
}

void CUICursor::UpdateCursorPosition(int _dx, int _dy)
{
	Fvector2 p;
	vPrevPos = vPos;
	if (m_b_use_win_cursor)
	{
		Ivector2 pti;
		IInputReceiver::IR_GetMousePosReal(pti);
		p.x = (float)pti.x;
		p.y = (float)pti.y;
		vPos.x = p.x * (UI_BASE_WIDTH / (float)Device.dwWidth);
		vPos.y = p.y * (UI_BASE_HEIGHT / (float)Device.dwHeight);
	}
	else
	{
		float sens = 1.0f;
		vPos.x += _dx * sens;
		vPos.y += _dy * sens;
	}
	clamp(vPos.x, 0.f, UI_BASE_WIDTH);
	clamp(vPos.y, 0.f, UI_BASE_HEIGHT);
}

void CUICursor::SetUICursorPosition(Fvector2 pos)
{
	vPos = pos;
	POINT p;
	p.x = iFloor(vPos.x / (UI_BASE_WIDTH / (float)Device.dwWidth));
	p.y = iFloor(vPos.y / (UI_BASE_HEIGHT / (float)Device.dwHeight));
	if (m_b_use_win_cursor)
		ClientToScreen(Device.m_hWnd, (LPPOINT)&p);
	SetCursorPos(p.x, p.y);
}
