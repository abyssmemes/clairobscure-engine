#include "stdafx.h"
#include "pch_script.h"
#include "GammaLive.h"
#include "GammaProps.h"
#include "ai_space.h"
#include "script_engine.h"
#include "Level.h"
#include "../xrEngine/CameraManager.h"
#include "../xrEngine/xr_input.h"
#include "../xrEngine/GammaHost.h"
#include "Actor_Flags.h"
#include "character_info.h"
#include <set>
#include <string>
#include <vector>

extern ENGINE_API BOOL bShowPauseString;

void LogStackTrace(LPCSTR header, bool printStack); // of xrDebugNew.cpp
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

std::string refused; // what the last fatal error said
lua_State* caller = nullptr;
DWORD thread = 0;
bool talking = false; // a command of the editor runs, its errors go back as the answer
void rescue(const char* reason)
{
	if (!caller || GetCurrentThreadId() != thread) return;
	Msg("! GRE live: %s", reason);
	refused = reason;
	luaL_error(caller, "%s", reason);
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
	if (!bad)
	{
		caller = L;
		thread = GetCurrentThreadId();
		gamma_rescue = rescue;
		talking = true;
		bad = lua_pcall(L, 0, 1, 0);
		talking = false;
		gamma_rescue = nullptr;
	}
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
struct Frame
{
	std::string file, path, name;
	int line = 0;
	std::vector<std::pair<std::string, std::string>> values;
};
struct Error
{
	std::string text;
	u32 count = 1, frame = 0;
	std::vector<Frame> way;
};
std::vector<Error> met;
u32 revision = 0;
bool stop_on_error = true, stopping = false;

// The editor reads UTF-8, the texts of the game are in the Windows page
std::string json(const std::string& s)
{
	std::string out = "\"";
	for (u8 c : s)
	{
		if (c == '"' || c == '\\') out += '\\', out += char(c);
		else if (c < 32) out += ' ';
		else if (c < 128) out += char(c);
		else
		{
			wchar_t w = L'?';
			char part[8];
			MultiByteToWideChar(1251, 0, LPCSTR(&c), 1, &w, 1);
			out.append(part, WideCharToMultiByte(CP_UTF8, 0, &w, 1, part, 8, nullptr, nullptr));
		}
	}
	return out + '"';
}
std::string value(lua_State* L, int at)
{
	string128 line;
	switch (lua_type(L, at))
	{
	case LUA_TNIL: return "nil";
	case LUA_TBOOLEAN: return lua_toboolean(L, at) ? "true" : "false";
	case LUA_TNUMBER: xr_sprintf(line, "%.7g", lua_tonumber(L, at)); return line;
	case LUA_TSTRING:
	{
		std::string s = lua_tostring(L, at);
		return s.size() > 100 ? s.substr(0, 100) + "..." : s;
	}
	case LUA_TTABLE:
	{
		if (at < 0) at = lua_gettop(L) + at + 1;
		int n = 0;
		for (lua_pushnil(L); lua_next(L, at); lua_pop(L, 1))
			if (++n == 1000) { lua_pop(L, 2); break; }
		xr_sprintf(line, n == 1000 ? "table, 1000 or more" : "table, %d", n);
		return line;
	}
	case LUA_TUSERDATA:
		if (auto* object = luabind::detail::is_class_object(L, at)) return object->crep()->name();
	default: return lua_typename(L, lua_type(L, at));
	}
}
void place(Frame& to, std::string source)
{
	// Modules lie in folders inside of scripts
	string_path low;
	xr_strcpy(low, source.c_str());
	xr_strlwr(low);
	for (char* c = low; *c; ++c) if (*c == '/') *c = '\\';
	const std::string all = low;
	const size_t root = all.rfind("scripts\\"), cut = all.find_last_of('\\');
	to.file = root != std::string::npos ? all.substr(root + 8) : cut != std::string::npos ? all.substr(cut + 1) : all;
	string_path path;
	FS.update_path(path, "$game_scripts$", to.file.c_str());
	const auto* found = FS.exist(path);
	if (found && found->vfs == 0xffffffff) to.path = found->real ? found->real : path;
}
// What has gone wrong since the revision, "" when it is known already
std::string errors(int known)
{
	if (known == int(revision)) return "";
	string64 line;
	xr_sprintf(line, "{\"revision\":%u,\"stop\":%s,\"errors\":[", revision, stop_on_error ? "true" : "false");
	std::string out = line;
	for (auto& e : met)
	{
		if (&e != &met.front()) out += ',';
		out += "{\"text\":" + json(e.text) + ",\"count\":" + std::to_string(e.count) + ",\"way\":[";
		for (auto& f : e.way)
		{
			if (&f != &e.way.front()) out += ',';
			out += "{\"file\":" + json(f.file) + ",\"path\":" + json(f.path) + ",\"name\":" + json(f.name) + ",\"line\":" + std::to_string(f.line) + ",\"values\":[";
			for (auto& v : f.values) out += (&v != &f.values.front() ? ",[" : "[") + json(v.first) + "," + json(v.second) + "]";
			out += "]}";
		}
		out += "]}";
	}
	return out + "]}";
}
LPCSTR errors_text(int known)
{
	static std::string kept;
	kept = errors(known);
	return kept.c_str();
}
void forget() { met.clear(); ++revision; }
void stop_on(bool on) { stop_on_error = on; ++revision; }
// A person without a description in character_desc is a fatal error of the engine, so it is asked beforehand
bool has_profile(LPCSTR id)
{
	struct Peek : CCharacterInfo { using CCharacterInfo::data; };
	struct Person : CSpecificCharacter { using CSpecificCharacter::data; };
	static std::set<std::string> all, persons, kinds;
	if (all.empty())
	{
		for (int i = 0; i <= CCharacterInfo::GetMaxIndex(); ++i) all.insert(CCharacterInfo::IndexToId(i).c_str());
		for (int i = 0; i <= CSpecificCharacter::GetMaxIndex(); ++i)
		{
			const shared_str name = CSpecificCharacter::IndexToId(i);
			persons.insert(name.c_str());
			Person p;
			p.Load(name);
			if (!p.data()->m_bNoRandom)
				for (const auto& kind : p.data()->m_Classes) kinds.insert(kind.c_str());
		}
	}
	if (!all.count(id)) return false;
	Peek info;
	info.Load(id);
	if (info.data()->m_CharacterId.size()) return persons.count(info.data()->m_CharacterId.c_str()) != 0;
	return !info.data()->m_Class.size() || kinds.count(info.data()->m_Class.c_str());
}
LPCSTR take_refused()
{
	static std::string last;
	last.swap(refused);
	refused.clear();
	return last.c_str();
}
void immortal(bool on) { psActorFlags.set(AF_GODMODE, on); }
bool is_immortal() { return !!psActorFlags.test(AF_GODMODE); }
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

constexpr DWORD Fallen = 0xE0C1A17B;
static DWORD worker = 0;
static void leave(const char* reason)
{
	if (GetCurrentThreadId() != worker) return;
	refused = reason;
	RaiseException(Fallen, 0, 0, nullptr);
}
static int ours(DWORD code)
{
	if (code == EXCEPTION_ACCESS_VIOLATION)
	{
		refused = "broken data";
		static int told = 0; // the way is long, a few are enough for the log
		LogStackTrace("! GRE live: broken data", ++told <= 5);
	}
	return code == Fallen || code == EXCEPTION_ACCESS_VIOLATION ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH;
}
static bool attempt(void (*work)(void*), void* data)
{
	__try { work(data); return true; }
	__except (ours(GetExceptionCode())) { return false; }
}
bool safely(void (*work)(void*), void* data, const char* about)
{
	if (!on())
	{
		work(data);
		return true;
	}
	const auto before = gamma_rescue;
	worker = GetCurrentThreadId();
	gamma_rescue = leave;
	refused.clear();
	// A script on the way may have swallowed the error, the text tells it all the same
	const bool well = attempt(work, data) && refused.empty();
	gamma_rescue = before;
	if (well) return true;
	const std::string text = std::string(about) + " does not get into the scene: " + refused;
	Msg("! GRE live: %s", text.c_str());
	caught(ai().script_engine().lua(), text.c_str());
	return false;
}

bool caught(lua_State* L, const char* given)
{
	if (talking) return false;
	std::string text = given ? given : lua_isstring(L, -1) ? lua_tostring(L, -1) : "an error without a text";
	for (auto& e : met)
		if (e.text == text)
		{
			if (e.frame == Device.dwFrame) return false; // the same one on its way up
			++e.count;
			e.frame = Device.dwFrame;
			if (e.count < 1000 || !(e.count % 1000)) ++revision;
			return false;
		}
	if (met.size() >= 100) return false;
	Error e;
	e.text = text;
	e.frame = Device.dwFrame;
	lua_Debug at;
	for (int i = 0; e.way.size() < 12 && lua_getstack(L, i, &at); ++i)
	{
		lua_getinfo(L, "nSl", &at);
		if (at.currentline <= 0) continue; // the engine itself
		Frame f;
		place(f, *at.source == '@' ? at.source + 1 : at.short_src);
		f.line = at.currentline;
		f.name = at.name ? at.name : "";
		for (int k = 1; f.values.size() < 24; ++k)
		{
			LPCSTR name = lua_getlocal(L, &at, k);
			if (!name) break;
			if (*name != '(') f.values.emplace_back(name, value(L, -1));
			lua_pop(L, 1);
		}
		e.way.push_back(f);
	}
	// "path:line: what", cut from the front when the path is long
	const size_t end = text.find(": ", 3);
	const size_t colon = end == std::string::npos ? end : text.rfind(':', end - 1);
	if (colon != std::string::npos && colon > 0 && isdigit(u8(text[colon + 1])))
	{
		// The failed function may have left the stack already
		Frame f;
		place(f, text.substr(0, colon));
		f.line = atoi(text.c_str() + colon + 1);
		if (e.way.empty() || e.way[0].file != f.file || e.way[0].line != f.line) e.way.insert(e.way.begin(), f);
	}
	met.push_back(e);
	++revision;
	// The service level only leads to the scene, a stop there would never let it come
	if (stop_on_error && g_pGameLevel && Level().bReady && xr_strcmp(Level().name(), "fake_start")) stopping = true;
	return true;
}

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
	if (stopping && !Device.dwPrecacheFrame) // the picture may be made anew just now, then a bit later
	{
		stopping = false;
		pause(true);
		GammaHost::let_go();
	}
	talk();
	if (steps && Device.Paused())
	{
		const int left = steps;
		pause(false);
		steps = left + 1;
	}
	fly();
	GammaProps::frame();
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
		def("rescan", rescan),
		def("errors", errors_text),
		def("forget", forget),
		def("stop_on_error", stop_on),
		def("let_go", GammaHost::let_go),
		def("immortal", immortal),
		def("is_immortal", is_immortal),
		def("has_profile", has_profile),
		def("scene", GammaProps::put),
		def("refused", take_refused)
	];
	// Blueprints catch errors of their nodes themselves and tell about them here, the stack is still whole
	lua_getglobal(L, "live");
	lua_pushcfunction(L, [](lua_State* L) -> int { caught(L, luaL_checkstring(L, 1)); return 0; });
	lua_setfield(L, -2, "caught");
	lua_pop(L, 1);
}
}
