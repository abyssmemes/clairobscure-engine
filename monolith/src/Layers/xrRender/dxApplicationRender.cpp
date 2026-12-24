#include "stdafx.h"

#include "dxApplicationRender.h"
#include "../../xrEngine/GameFont.h"
#if RENDER==R_R4
#include "../../xrEngine/GammaStage.h"
#include "../xrRenderPC_R4/GammaStageDraw.h"
#endif

void draw_multiline_text(CGameFont* F, float fTargetWidth, LPCSTR pszText);

void dxApplicationRender::Copy(IApplicationRender& _in)
{
	*this = *(dxApplicationRender*)&_in;
}

void dxApplicationRender::LoadBegin()
{
	ll_hGeom.create(FVF::F_TL, RCache.Vertex.Buffer(), RCache.QuadIB);
	sh_progress.create("hud\\default", "ui\\ui_actor_loadgame_screen");
	hLevelLogo_Add.create("hud\\default", "ui\\ui_actor_widescreen_sidepanels.dds");

	ll_hGeom2.create(FVF::F_TL, RCache.Vertex.Buffer(),NULL);

	//Discord
	discord_gameinfo.loadscreen = true;

	// demonized: handled in separate thread
	/*if (psDeviceFlags2.test(rsDiscord))
		updateDiscordPresence();*/
}

void dxApplicationRender::destroy_loading_shaders()
{
	hLevelLogo.destroy();
	sh_progress.destroy();
	hLevelLogo_Add.destroy();
	sh_sign.destroy();
	sh_shade.destroy();

	//Discord
	discord_gameinfo.loadscreen = false;
	discord_gameinfo.ex_update = true;

	// demonized: handled in separate thread
	/*if (psDeviceFlags2.test(rsDiscord))
	{
		discord_gameinfo.ex_update = true;
		updateDiscordPresence();
	}*/
}

void dxApplicationRender::setLevelLogo(LPCSTR pszLogoName)
{
	hLevelLogo.create("hud\\default", pszLogoName);
}

void dxApplicationRender::KillHW()
{
	ZeroMemory(&HW, sizeof(CHW));
}

u32 calc_progress_color(u32, u32, int, int);
extern bool use_reshade;
extern void render_reshade_effects();

void dxApplicationRender::load_draw_internal(CApplication& owner)
{
#if defined(USE_DX10) || defined(USE_DX11)
	//	TODO: DX10: remove this???
	RImplementation.rmNormal();
	RCache.set_RT(HW.pBaseRT);
	RCache.set_ZB(HW.pBaseZB);
#endif	//	USE_DX10

#if defined(USE_DX10) || defined(USE_DX11)
	FLOAT ColorRGBA[4] = {0.0f, 0.0f, 0.0f, 0.0f};
	HW.pContext->ClearRenderTargetView(RCache.get_RT(), ColorRGBA);
#else	//	USE_DX10
	CHK_DX(HW.pDevice->Clear(0,0,D3DCLEAR_TARGET,D3DCOLOR_ARGB(0,0,0,0),1,0));
#endif	//	USE_DX10

	if (use_reshade)
		render_reshade_effects();

	if (draw_stage(owner)) return;

	if (!sh_progress)
	{
		return;
	}

#if defined(USE_DX10) || defined(USE_DX11)
	//	TODO: DX10: remove this
	//	FLOAT ColorRGBA[4] = {0.0f, 0.0f, 1.0f, 0.0f};
	//	HW.pContext->ClearRenderTargetView( RCache.get_RT(), ColorRGBA);
	//	HW.pContext->ClearDepthStencilView( RCache.get_ZB(), D3D_CLEAR_DEPTH|D3D_CLEAR_STENCIL, 1.0f, 0);
#endif	//	USE_DX10

	float _w = (float)Device.dwWidth;
	float _h = (float)Device.dwHeight;
	bool b_ws = (_w / _h) > 1.34f;
	bool b_16x9 = b_ws && ((_w / _h) > 1.77f);
	float ws_k = (b_16x9) ? 0.75f : 0.8333f; //16:9 or 16:10
	float ws_w = b_ws ? (b_16x9 ? 171.0f : 102.6f) : 0.0f;

	float bw = 1024.0f;
	float bh = 768.0f;
	Fvector2 k;
	k.set(_w / bw, _h / bh);

	Fvector2 tsz;
	tsz.set(1024, 1024);
	Frect back_tex_coords;
	Frect back_coords;
	Fvector2 back_size;
	Fvector2 back_tex_size;

	static float offs = -0.5f;

	Fvector2 back_offset;
	if (b_ws)
		back_offset.set(ws_w * ws_k, 0.0f); //ws_w == 171
	else
		back_offset.set(0.0f, 0.0f);

	//progress bar

	back_tex_size.set(506, 4);
	back_size.set(506, 4);
	if (b_ws)
		back_size.x *= ws_k; //ws

	back_tex_coords.lt.set(0, 772);
	back_tex_coords.rb.add(back_tex_coords.lt, back_tex_size);

	back_coords.lt.set(260, 599);
	if (b_ws)
		back_coords.lt.x *= ws_k;
	back_coords.lt.add(back_offset);

	back_coords.rb.add(back_coords.lt, back_size);
	back_coords.lt.mul(k);
	back_coords.rb.mul(k);

	back_tex_coords.lt.x /= tsz.x;
	back_tex_coords.lt.y /= tsz.y;
	back_tex_coords.rb.x /= tsz.x;
	back_tex_coords.rb.y /= tsz.y;

	u32 Offset;
	u32 C = 0xffffffff;
	FVF::TL* pv = NULL;
	u32 v_cnt = 40;
	pv = (FVF::TL*)RCache.Vertex.Lock(2 * (v_cnt + 1), ll_hGeom2.stride(), Offset);
	FVF::TL* _pv = pv;
	float pos_delta = back_coords.width() / v_cnt;
	float tc_delta = back_tex_coords.width() / v_cnt;
	u32 clr = C;

	for (u32 idx = 0; idx < v_cnt + 1; ++idx)
	{
		clr = calc_progress_color(idx, v_cnt, owner.load_stage, owner.max_load_stage);
		pv->set(back_coords.lt.x + pos_delta * idx + offs, back_coords.rb.y + offs, 0 + EPS_S, 1, clr,
		        back_tex_coords.lt.x + tc_delta * idx, back_tex_coords.rb.y);
		pv++;
		pv->set(back_coords.lt.x + pos_delta * idx + offs, back_coords.lt.y + offs, 0 + EPS_S, 1, clr,
		        back_tex_coords.lt.x + tc_delta * idx, back_tex_coords.lt.y);
		pv++;
	}
	VERIFY(u32(pv-_pv)==2*(v_cnt+1));
	RCache.Vertex.Unlock(2 * (v_cnt + 1), ll_hGeom2.stride());

	RCache.set_Shader(sh_progress);
	RCache.set_Geometry(ll_hGeom2);
	RCache.Render(D3DPT_TRIANGLESTRIP, Offset, 2 * v_cnt);

	//background picture

	back_tex_size.set(1024, 768);
	back_size.set(1024, 768);
	if (b_ws)
		back_size.x *= ws_k; //ws

	back_tex_coords.lt.set(0, 0);
	back_tex_coords.rb.add(back_tex_coords.lt, back_tex_size);

	back_coords.lt.set(offs, offs);
	back_coords.lt.add(back_offset);
	back_coords.rb.add(back_coords.lt, back_size);

	back_coords.lt.mul(k);
	back_coords.rb.mul(k);
	draw_face(sh_progress, back_coords, back_tex_coords, tsz);

	if (b_ws) //draw additional frames (left&right)
	{
		//left
		back_size.set(ws_w * ws_k, 768.0f);

		if (b_16x9)
		{
			back_tex_coords.lt.set(0, 0);
			back_tex_coords.rb.set(128, 768);
		}
		else
		{
			back_tex_coords.lt.set(0, 0);
			back_tex_coords.rb.set(128, 768);
		}
		back_coords.lt.set(offs, offs);
		back_coords.rb.add(back_coords.lt, back_size);
		back_coords.lt.mul(k);
		back_coords.rb.mul(k);

		draw_face(hLevelLogo_Add, back_coords, back_tex_coords, tsz);

		//right
		if (b_16x9)
		{
			back_tex_coords.lt.set(128, 0);
			back_tex_coords.rb.set(256, 768);
		}
		else
		{
			back_tex_coords.lt.set(128, 0);
			back_tex_coords.rb.set(256, 768);
		}

		back_coords.lt.set(1024.0f - back_size.x + offs, offs);
		back_coords.rb.add(back_coords.lt, back_size);
		back_coords.lt.mul(k);
		back_coords.rb.mul(k);

		draw_face(hLevelLogo_Add, back_coords, back_tex_coords, tsz);
	}


	// Draw title
	VERIFY(owner.pFontSystem);
	owner.pFontSystem->Clear();
	owner.pFontSystem->SetColor(color_rgba(103, 103, 103, 255));
	owner.pFontSystem->SetAligment(CGameFont::alCenter);
	back_size.set(_w / 2, 622.0f * k.y);
	owner.pFontSystem->OutSet(back_size.x, back_size.y);
	owner.pFontSystem->OutNext(owner.ls_header);
	owner.pFontSystem->OutNext("");
	owner.pFontSystem->OutNext(owner.ls_tip_number);

	float fTargetWidth = 600.0f * k.x * (b_ws ? 0.8f : 1.0f);
	draw_multiline_text(owner.pFontSystem, fTargetWidth, owner.ls_tip);

	owner.pFontSystem->OnRender();

	//draw level-specific screenshot
	if (hLevelLogo)
	{
		Frect r;
		r.lt.set(0, 173);

		if (b_ws)
			r.lt.x *= ws_k;
		r.lt.add(back_offset);

		r.lt.x += offs;
		r.lt.y += offs;
		back_size.set(1024, 399);

		if (b_ws)
			back_size.x *= ws_k; //ws 0.625

		r.rb.add(r.lt, back_size);
		r.lt.mul(k);
		r.rb.mul(k);
		Frect logo_tex_coords;
		logo_tex_coords.lt.set(0, 0);
		logo_tex_coords.rb.set(1.0f, 0.77926f);

		draw_face(hLevelLogo, r, logo_tex_coords, Fvector2().set(1, 1));
	}
}

#if RENDER==R_R4
extern void _InitializeFont(CGameFont*& F, LPCSTR section, u32 flags);

namespace
{
CGameFont *fTitle = nullptr, *fText = nullptr, *fPercent = nullptr;
u32 fontsFor = 0;

// Breaks the text into lines by words; the marks of colour are left out.
void paragraph(CGameFont* F, LPCSTR text, float x, float y, float width, float step, u32 most)
{
	std::string line, word;
	u32 lines = 0;
	auto put = [&] { if (line.size() && lines++ < most) F->OutSet(x, y), F->OutNext("%s", line.c_str()), y += step; line.clear(); };
	auto take = [&]
	{
		if (word.empty()) return;
		const std::string longer = line.empty() ? word : line + " " + word;
		if (F->SizeOf_(longer.c_str()) > width) put(), line = word;
		else line = longer;
		word.clear();
	};
	for (LPCSTR c = text; *c; ++c)
	{
		if (c[0] == '%' && c[1] == 'c' && c[2] == '[')
		{
			while (*c && *c != ']') ++c;
			if (!*c) break;
		}
		else if (c[0] == '\\' && c[1] == 'n') take(), put(), ++c;
		else if (*c == '\n') take(), put();
		else if (*c == ' ' || *c == '\r' || *c == '\t') take();
		else word += *c;
	}
	take();
	put();
}
}

bool dxApplicationRender::draw_stage(CApplication& owner)
{
	if (!gamma_loading.on) return false;
	gamma_loading.update();
	GammaStageDraw::draw(gamma_stage, HW.pBaseRT);

	RCache.set_RT(HW.pBaseRT);
	RCache.set_ZB(HW.pBaseZB);
	RImplementation.rmNormal();
	RCache.set_CullMode(CULL_CCW);
	RCache.set_Stencil(FALSE);
	RCache.set_ColorWriteEnable();
	const float w = float(Device.dwWidth), h = float(Device.dwHeight);
	if (fontsFor != Device.dwHeight)
	{
		fontsFor = Device.dwHeight;
		_InitializeFont(fTitle, "ui_font_clair_title", 0);
		_InitializeFont(fText, "ui_font_clair_text", 0);
		_InitializeFont(fPercent, "ui_font_clair_menu", 0);
	}
	if (!sh_sign) sh_sign.create("hud\\default", "ui\\clair_sign");
	if (!sh_shade) sh_shade.create("hud\\default", "ui\\clair_shade");

	auto quad = [&](ref_shader& s, float x, float y, float a, float b, u32 colour)
	{
		u32 at;
		FVF::TL* v = (FVF::TL*)RCache.Vertex.Lock(4, ll_hGeom.stride(), at);
		v[0].set(x, y + b, colour, 0, 1);
		v[1].set(x, y, colour, 0, 0);
		v[2].set(x + a, y + b, colour, 1, 1);
		v[3].set(x + a, y, colour, 1, 0);
		RCache.Vertex.Unlock(4, ll_hGeom.stride());
		RCache.set_Shader(s);
		RCache.set_Geometry(ll_hGeom);
		RCache.Render(D3DPT_TRIANGLELIST, at, 0, 4, 0, 2);
	};

	const float left = h * .1f;
	if (const auto* i = gamma_loading.item())
	{
		quad(sh_shade, 0, 0, w * .62f, h, color_rgba(255, 255, 255, 150));
		fTitle->SetAligment(CGameFont::alLeft);
		fTitle->SetColor(color_rgba(236, 236, 236, 255));
		// The name in one or two lines, from below up.
		std::string name = i->name.size() ? *i->name : "";
		const float step = fTitle->CurrentHeight_() * .92f, room = w * .46f;
		const bool two = fTitle->SizeOf_(name.c_str()) > room;
		paragraph(fTitle, name.c_str(), left, h * .5f - (two ? 2 : 1) * step, room, step, 2);
		fText->SetAligment(CGameFont::alLeft);
		fText->SetColor(color_rgba(190, 190, 190, 255));
		if (i->text.size()) paragraph(fText, *i->text, left, h * .53f, w * .36f, fText->CurrentHeight_() * 1.12f, 11);
	}

	// The sign goes from white to black and back, per cent are above it.
	const float size = h * .075f, x = w - left - size, y = h * .9f - size;
	const float wave = .5f + .5f * _cos(float(GetTickCount() % 1600) / 1600 * PI_MUL_2);
	const u32 tone = u32(245 * wave * wave * (3 - 2 * wave));
	quad(sh_sign, x, y, size, size, color_rgba(tone, tone, tone, 255));
	fPercent->SetAligment(CGameFont::alCenter);
	fPercent->SetColor(color_rgba(236, 236, 236, 255));
	fPercent->OutSet(x + size * .5f, y - fPercent->CurrentHeight_() * 1.15f);
	fPercent->OutNext("%d%%", iFloor(gamma_loading.share() * 100));
	fTitle->OnRender();
	fText->OnRender();
	fPercent->OnRender();
	return true;
}
#else
bool dxApplicationRender::draw_stage(CApplication&) { return false; }
#endif

void dxApplicationRender::draw_face(ref_shader& sh, Frect& coords, Frect& tex_coords, const Fvector2& tsz)
{
	u32 Offset;
	u32 C = 0xffffffff;
	FVF::TL* pv = NULL;

	tex_coords.lt.x /= tsz.x;
	tex_coords.lt.y /= tsz.y;
	tex_coords.rb.x /= tsz.x;
	tex_coords.rb.y /= tsz.y;

	pv = (FVF::TL*)RCache.Vertex.Lock(4, ll_hGeom.stride(), Offset);
	pv->set(coords.lt.x, coords.rb.y, C, tex_coords.lt.x, tex_coords.rb.y);
	pv++;
	pv->set(coords.lt.x, coords.lt.y, C, tex_coords.lt.x, tex_coords.lt.y);
	pv++;
	pv->set(coords.rb.x, coords.rb.y, C, tex_coords.rb.x, tex_coords.rb.y);
	pv++;
	pv->set(coords.rb.x, coords.lt.y, C, tex_coords.rb.x, tex_coords.lt.y);
	pv++;
	RCache.Vertex.Unlock(4, ll_hGeom.stride());

	RCache.set_Shader(sh);
	RCache.set_Geometry(ll_hGeom);
	RCache.Render(D3DPT_TRIANGLELIST, Offset, 0, 4, 0, 2);
}

u32 calc_progress_color(u32 idx, u32 total, int stage, int max_stage)
{
	float kk = (float(stage + 1) / float(max_stage)) * (total);
	float f = 1 / (exp((float(idx) - kk) * 0.5f) + 1.0f);

	return color_argb_f(f, 1.0f, 1.0f, 1.0f);
}

#define IsSpace(ch)       ((ch) == ' ' || (ch) == '\t' || (ch) == '\r' || (ch) == '\n' || (ch) == ',' || (ch) == '.' || (ch) == ':' || (ch) == '!')

void parse_word(LPCSTR str, CGameFont* font, float& length, LPCSTR& next_word)
{
	length = 0.0f;
	while (*str && !IsSpace(*str))
	{
		//		length  += font->GetCharTC(*str).z;
		length += font->SizeOf_(*str);
		++str;
	}
	next_word = (*str) ? str + 1 : str;
}

void draw_multiline_text(CGameFont* F, float fTargetWidth, LPCSTR pszText)
{
	if (!pszText || xr_strlen(pszText) == 0)
		return;

	LPCSTR ch = pszText;
	float curr_word_len = 0.0f;
	LPCSTR next_word = NULL;

	float curr_len = 0.0f;
	string512 buff;
	buff[0] = 0;
	while (*ch)
	{
		parse_word(ch, F, curr_word_len, next_word);
		if (curr_len + curr_word_len > fTargetWidth)
		{
			F->OutNext(buff);
			curr_len = 0.0f;
			buff[0] = 0;
		}
		else
		{
			curr_len += curr_word_len;
			strncpy_s(buff + xr_strlen(buff), sizeof(buff) - xr_strlen(buff), ch, next_word - ch);
			ch = next_word;
		}
		if (0 == *next_word) //end of text
		{
			strncpy_s(buff + xr_strlen(buff), sizeof(buff) - xr_strlen(buff), ch, next_word - ch);
			F->OutNext(buff);
			break;
		}
	}
}
