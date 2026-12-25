#include "stdafx.h"
#include "pch_script.h"
#include "GammaLive.h"
#include "ai_space.h"
#include "script_engine.h"
#include "Level.h"
#include "../xrEngine/CameraManager.h"
#include "../xrEngine/xr_input.h"
#include "../xrEngine/GammaHost.h"
#include <string>

extern ENGINE_API BOOL bShowPauseString;

namespace GammaLive
{
namespace
{
constexpr u32 Limit = 4 * 1024 * 1024;

HANDLE pipe = INVALID_HANDLE_VALUE;
bool linked = false, asked = false, wanted = false;
std::string input, output;
int steps = 0;
float speed = 8;
POINT mouse = {};
bool turning = false;

void open()
{
	if (pipe != INVALID_HANDLE_VALUE) return;
	string128 name;
	xr_sprintf(name, "\\\\.\\pipe\\clair-live-%u", GetCurrentProcessId());
	pipe = CreateNamedPipeA(name, PIPE_ACCESS_DUPLEX | FILE_FLAG_FIRST_PIPE_INSTANCE,
		PIPE_TYPE_BYTE | PIPE_NOWAIT | PIPE_REJECT_REMOTE_CLIENTS, 1, 1 << 18, 1 << 18, 0, nullptr);
	if (pipe == INVALID_HANDLE_VALUE)
	{
		Msg("! Live link is not open, error %u", GetLastError());
		wanted = false;
	}
	else Msg("* Live link is open: %s", name);
}

void drop()
{
	DisconnectNamedPipe(pipe);
	linked = false;
	input.clear();
	output.clear();
}

// Answers are "+text" or "-error"
std::string run(const std::string& code)
{
	lua_State* L = ai().script_engine().lua();
	if (!L) return "-No scripts yet";
	const int top = lua_gettop(L);
	const std::string value = "return " + code;
	int bad = luaL_loadbuffer(L, value.c_str(), value.size(), "@live");
	if (bad)
	{
		lua_settop(L, top);
		bad = luaL_loadbuffer(L, code.c_str(), code.size(), "@live");
	}
	if (!bad) bad = lua_pcall(L, 0, 1, 0);
	std::string answer = bad ? "-" : "+";
	size_t size = 0;
	if (lua_isboolean(L, -1)) answer += lua_toboolean(L, -1) ? "true" : "false";
	else if (LPCSTR text = lua_tolstring(L, -1, &size)) answer.append(text, size);
	else if (bad) answer += "Unknown error";
	else if (!lua_isnil(L, -1)) answer += lua_typename(L, lua_type(L, -1));
	lua_settop(L, top);
	return answer;
}

void talk()
{
	if (!linked)
	{
		linked = ConnectNamedPipe(pipe, nullptr) || GetLastError() == ERROR_PIPE_CONNECTED;
		if (!linked)
		{
			if (GetLastError() == ERROR_NO_DATA) drop(); // the other side has gone already
			return;
		}
	}
	for (;;)
	{
		if (!output.empty())
		{
			DWORD sent = 0;
			const DWORD part = DWORD(_min(output.size(), size_t(1 << 16)));
			if (!WriteFile(pipe, output.data(), part, &sent, nullptr)) return drop();
			output.erase(0, sent);
			if (!output.empty() && sent < part) return; // the rest goes with the next frame
			continue;
		}
		char buffer[1 << 14];
		DWORD got = 0;
		if (!ReadFile(pipe, buffer, sizeof(buffer), &got, nullptr))
		{
			if (GetLastError() != ERROR_NO_DATA) return drop();
			got = 0;
		}
		input.append(buffer, got);
		if (input.size() < 4)
		{
			if (!got) return;
			continue;
		}
		u32 size;
		CopyMemory(&size, input.data(), 4);
		if (size > Limit) return drop();
		if (input.size() < size + 4)
		{
			if (!got) return;
			continue;
		}
		const std::string code = input.substr(4, size);
		input.erase(0, size + 4);
		const std::string answer = run(code);
		size = u32(answer.size());
		output.assign(LPCSTR(&size), 4);
		output += answer;
	}
}

bool down(int key) { return !!(GetAsyncKeyState(key) & 0x8000); }

// Right button turns and the letters fly, like in every editor
void fly()
{
	auto& eye = gamma_eye;
	if (!eye.on) return;
	POINT p;
	GetCursorPos(&p);
	const bool front = GetForegroundWindow() == Device.m_hWnd;
	// The left button chooses a thing and takes it along
	static bool held = false, moving = false;
	static POINT from = {};
	const bool left = front && down(VK_LBUTTON) && !down(VK_RBUTTON);
	POINT in = p;
	ScreenToClient(Device.m_hWnd, &in);
	const bool inside = in.x >= 0 && in.y >= 0 && u32(in.x) < Device.dwWidth && u32(in.y) < Device.dwHeight;
	auto point = [&](LPCSTR what)
	{
		string128 code;
		xr_sprintf(code, "gre_live.%s(%f,%f)", what, float(in.x) / Device.dwWidth, float(in.y) / Device.dwHeight);
		run(code);
	};
	if (left && !held && inside) held = true, moving = false, from = p, point("press");
	else if (left && held && (moving || abs(p.x - from.x) + abs(p.y - from.y) > 5)) moving = true, point("drag");
	else if (!left && held) held = false, run("gre_live.drop()");
	static bool erase = false;
	const bool key = front && down(VK_DELETE);
	if (key && !erase) run("gre_live.chosen and gre_live.remove(gre_live.chosen)");
	erase = key;
	if (!front || !down(VK_RBUTTON))
	{
		turning = false;
		mouse = p;
		return;
	}
	float h, b;
	eye.look.getHP(h, b);
	if (turning)
	{
		h -= float(p.x - mouse.x) * .0025f;
		b = clampr(b - float(p.y - mouse.y) * .0025f, -1.55f, 1.55f);
		eye.look.setHP(h, b);
	}
	turning = true;
	mouse = p;
	Fvector right, way = {0, 0, 0};
	right.crossproduct(Fvector().set(0, 1, 0), eye.look).normalize_safe();
	if (down('W')) way.add(eye.look);
	if (down('S')) way.sub(eye.look);
	if (down('D')) way.add(right);
	if (down('A')) way.sub(right);
	if (down('E')) way.y += 1;
	if (down('Q')) way.y -= 1;
	static u32 last = 0;
	const u32 now = GetTickCount();
	const float dt = _min(float(now - last) * .001f, .1f);
	last = now;
	eye.place.mad(way, speed * dt * (down(VK_SHIFT) ? 5.f : down(VK_CONTROL) ? .2f : 1.f));
}

void free_camera(bool on)
{
	auto& eye = gamma_eye;
	if (on && !eye.on)
	{
		eye.place.set(Device.vCameraPosition);
		eye.look.set(Device.vCameraDirection);
		if (g_pGameLevel) Level().IR_OnDeactivate(); // the player lets the keys go
	}
	if (eye.on == on) return;
	eye.on = on;
	GammaHost::pointer(on);
}
void look_from(const Fvector& place, const Fvector& look)
{
	gamma_eye.place.set(place);
	gamma_eye.look.set(look).normalize_safe();
}
Fvector eye_place() { return Device.vCameraPosition; }
Fvector eye_look() { return Device.vCameraDirection; }
void fly_speed(float metres) { speed = clampr(metres, .1f, 500.f); }
void pause(bool on)
{
	steps = 0;
	Device.Pause(on, TRUE, TRUE, "gre_live");
	bShowPauseString = FALSE;
}
void step(int frames) { steps = _max(frames, 1); }
// Where the point of the picture looks, 0..1 from the left and from the top
Fvector ray(float x, float y)
{
	const float t = tanf(deg2rad(Device.fFOV) * .5f);
	Fvector d = Device.vCameraDirection;
	d.mad(Device.vCameraRight, (x * 2 - 1) * t / Device.fASPECT);
	d.mad(Device.vCameraTop, (1 - y * 2) * t);
	return d.normalize_safe();
}
bool reload(LPCSTR name)
{
	string_path file, line;
	xr_sprintf(line, "%s.script", name);
	FS.rescan_path(FS.get_path("$game_scripts$")->m_Path, FALSE);
	FS.rescan_layers();
	FS.update_path(file, "$game_scripts$", line);
	if (!FS.exist(file)) return false;
	return ai().script_engine().load_file_into_namespace(file, name);
}
int settings()
{
	string_path file;
	FS.update_path(file, "$game_config$", "system.ltx");
	CInifile fresh(file);
	return int(const_cast<CInifile*>(pSettings)->refresh(fresh));
}
void rescan()
{
	FS.rescan_path(FS.get_path("$game_data$")->m_Path, TRUE);
	FS.rescan_layers();
}
}

bool on()
{
	static const bool key = !!strstr(Core.Params, "-gre_live");
	return key;
}

bool flying() { return gamma_eye.on; }

void frame()
{
	if (!on()) return;
	static bool first = true;
	if (first) first = false, wanted = true;
	if (!wanted) return;
	open();
	if (pipe == INVALID_HANDLE_VALUE) return;
	if (steps && !Device.Paused()) // the frames asked for have passed
	{
		if (!--steps) pause(true);
	}
	talk();
	if (steps && Device.Paused())
	{
		const int left = steps;
		pause(false);
		steps = left + 1;
	}
	fly();
	GammaHost::frame();
	// F8 leaves the player and comes back, as in Unreal
	static bool held = false;
	const bool key = down(VK_F8) && GetForegroundWindow() == Device.m_hWnd;
	if (key && !held && g_pGameLevel && Level().bReady) run(gamma_eye.on ? "gre_live.fly(false)" : "gre_live.fly(true)");
	held = key;
}

void stop()
{
	if (pipe != INVALID_HANDLE_VALUE) CloseHandle(pipe);
	pipe = INVALID_HANDLE_VALUE;
	wanted = false;
}

void register_script(lua_State* L)
{
	if (!on()) return;
	using namespace luabind;
	module(L, "live")
	[
		def("free_camera", free_camera),
		def("flying", flying),
		def("look_from", look_from),
		def("place", eye_place),
		def("look", eye_look),
		def("speed", fly_speed),
		def("pause", pause),
		def("step", step),
		def("ray", ray),
		def("reload", reload),
		def("settings", settings),
		def("rescan", rescan)
	];
}
}
