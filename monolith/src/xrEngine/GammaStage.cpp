#include "stdafx.h"
#pragma hdrstop
#include "GammaStage.h"
#include "GammaHost.h"
#include "x_ray.h"
#include "Render.h"
#include "IGame_Persistent.h"
#include "../xrCore/GammaPulse.h"

ENGINE_API GammaStage gamma_stage;
ENGINE_API GammaStage gamma_doll;
ENGINE_API GammaLoading gamma_loading;

extern ENGINE_API BOOL g_appLoaded;
extern ENGINE_API BOOL g_bRendering;

namespace
{
constexpr int Stages = 32;
constexpr u32 Often = 15; // ms between two pictures
u32 thread = 0, drawn = 0;
bool inside = false;

// Reading stands on the main thread, so the picture is moved from the places it passes.
void pulse()
{
	if (GetCurrentThreadId() != thread || inside || !gamma_loading.on || !pApp || g_appLoaded || g_bRendering) return;
	const u32 now = GetTickCount();
	if (now - drawn < Often) return;
	inside = true;
	GammaHost::giveBack();
	MSG message;
	PeekMessage(&message, nullptr, 0, 0, PM_NOREMOVE); // the system sees that the game is alive
	gamma_stage.hold = true;
	pApp->LoadDraw();
	gamma_stage.hold = false;
	drawn = GetTickCount();
	inside = false;
}

LPCSTR kind() { return g_pGamePersistent && !xr_strcmp(g_pGamePersistent->m_game_params.m_new_or_load, "new") ? "new" : "load"; }
}

void GammaLoading::begin()
{
	if (GammaHost::owner())
	{
		on = true;
		GammaHost::step(1);
		thread = GetCurrentThreadId();
		gamma_pulse = pulse;
		return;
	}
	if (fill) fill();
	if (items.empty()) return;
	on = true;
	stage = 0;
	best = 0;
	pictures = pause = 0;
	started = stageStarted = last = GetTickCount();
	touched = last - 2000;
	// How long every step took last time, so that per cent go evenly.
	std::fill_n(expected, Stages, 0.f);
	std::fill_n(spent, Stages, 0.f);
	string_path path;
	FS.update_path(path, "$app_data_root$", "loading_time.ltx");
	if (FS.exist(path))
	{
		CInifile ini(path);
		string16 line;
		for (int i = 0; i < Stages; ++i)
			if (ini.line_exist(kind(), itoa(i, line, 10))) expected[i] = ini.r_float(kind(), line);
	}
	else
	{
		const float usual[] = {0, 15, .1f, 5, .1f, .1f, .1f, .1f, .1f, .1f, .1f, .1f, .1f, .1f, .1f, .1f, 1.7f};
		std::copy(std::begin(usual), std::end(usual), expected);
	}

	auto& s = gamma_stage;
	for (auto& m : s.models)
		if (m.made) ::Render->model_Delete(m.made);
	s = GammaStage();
	s.eye.set(0, .12f, -3.7f);
	s.look.set(0, 0, 0);
	s.fov = 34;
	s.shift = .3f;
	s.sun.set(.55f, -.75f, .6f);
	s.power = 2.6f;
	s.around = .32f;
	s.rim = 1.3f;
	s.fog = 0;
	s.sky = 0;
	s.colour = 1;
	s.reach = 1.6f;
	for (auto& i : items)
	{
		GammaStage::Model m;
		m.visual = i.visual;
		m.motions = i.motions;
		m.hide = i.hide;
		m.size = i.size;
		m.hidden = true;
		s.models.push_back(m);
	}
	s.on = s.slow = true;
	GetCursorPos(&mouse);
	held = key = false;
	show(0);
	thread = GetCurrentThreadId();
	gamma_pulse = pulse;
}

void GammaLoading::show(u32 i)
{
	// A model that could not be read is passed over.
	u32 to = i, k = 0;
	for (; k < items.size() && !gamma_stage.models[to % items.size()].ready; ++k) ++to;
	if (k == items.size())
	{
		// nothing is read yet
		to = i;
		for (k = 0; k < items.size() && gamma_stage.models[to % items.size()].failed; ++k) ++to;
	}
	now = to % items.size();
	for (u32 k = 0; k < gamma_stage.models.size(); ++k) gamma_stage.models[k].hidden = k != now;
	yaw = items[now].yaw;
	pitch = items[now].pitch;
	speed = .35f;
	close = 1;
	started = GetTickCount();
}

void GammaLoading::passed(int to)
{
	if (!on) return;
	if (GammaHost::owner())
	{
		GammaHost::step(to < 0 ? Stages + 1 : _min(to, Stages - 1) + 1);
		return;
	}
	const u32 time = GetTickCount();
	if (stage < Stages) spent[stage] += float(time - stageStarted) * .001f;
	stageStarted = time;
	if (to < 0)
	{
		string_path path;
		FS.update_path(path, "$app_data_root$", "loading_time.ltx");
		CInifile ini(path, FALSE, TRUE, TRUE);
		ini.set_override_names(TRUE); // the second time the lines are there already
		string16 line;
		for (int i = 0; i < Stages; ++i) ini.w_float(kind(), itoa(i, line, 10), spent[i]);
		Msg("* GRE loading: %u pictures, the longest pause %u ms", pictures, pause);
		stage = Stages;
	}
	else stage = _min(to, Stages - 1);
}

float GammaLoading::share()
{
	if (stage >= Stages) return 1;
	float all = 0, done = 0;
	for (int i = 0; i < Stages; ++i)
	{
		all += expected[i];
		if (i < stage) done += expected[i];
	}
	const float here = float(GetTickCount() - stageStarted) * .001f;
	// even while the time is as before, slower and slower when it takes longer
	const float usual = _max(expected[stage], .05f), k = here / usual;
	done += expected[stage] * (k < .8f ? k : 1 - .2f * expf((.8f - k) * 2));
	best = _max(best, all > 0 ? _min(done / all, .99f) : 0.f); // never goes back
	return best;
}

void GammaLoading::update()
{
	if (!on || gamma_stage.models.empty()) return;
	const u32 time = GetTickCount();
	const float dt = _min(float(time - last) * .001f, .1f);
	if (stage < Stages) ++pictures, pause = _max(pause, time - last);
	last = time;
	if (gamma_stage.models[now].failed) show(now + 1);
	POINT p;
	GetCursorPos(&p);
	const bool front = GetForegroundWindow() == Device.m_hWnd;
	const bool left = front && GetAsyncKeyState(VK_LBUTTON) & 0x8000, right = front && GetAsyncKeyState(VK_RBUTTON) & 0x8000;
	const float dx = float(p.x - mouse.x) / Device.dwHeight, dy = float(p.y - mouse.y) / Device.dwHeight;
	mouse = p;
	if (left && held)
	{
		speed = dt > 0 ? speed * .6f - dx * 5 / dt * .4f : speed;
		clamp(speed, -9.f, 9.f);
		yaw -= dx * 5;
		pitch = clampr(pitch - dy * 5, -1.5f, 1.5f);
		touched = time;
	}
	else
	{
		// Goes on after the hand and calms down to a slow turn.
		speed += ((time - touched > 1500 ? .35f : 0.f) - speed) * _min(dt * 2.2f, 1.f);
		yaw += speed * dt;
	}
	if (right && held) close = clampr(close + dy * 2, .4f, 1.6f), touched = time;
	held = left || right;
	const bool next = front && GetAsyncKeyState(VK_SPACE) & 0x8000;
	if ((next && !key) || (!held && time - started > 16000 && time - touched > 8000)) show(now + 1);
	key = next;
	auto& m = gamma_stage.models[now];
	m.yaw = yaw;
	m.pitch = pitch;
	gamma_stage.eye.set(0, .12f, -3.7f * close);
}

void GammaLoading::end()
{
	if (!on) return;
	on = false;
	gamma_pulse = nullptr;
	GammaHost::step(GammaHost::Ready);
	for (auto& m : gamma_stage.models)
		if (m.made) ::Render->model_Delete(m.made);
	gamma_stage = GammaStage();
	items.clear();
}
