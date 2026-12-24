#include "pch_script.h"
#include "ai_space.h"
#include "script_engine.h"
#include "GammaStageScript.h"
#include "../xrEngine/GammaStage.h"
#include "../xrEngine/Render.h"
#include "../xrEngine/xr_input.h"

using namespace luabind;

// What the scripts of the menu may do with the stage, the loading picture and the folder of the saves.
namespace
{
void hush();
void drop()
{
	for (auto& m : gamma_stage.models)
		if (m.made) ::Render->model_Delete(m.made);
	gamma_stage.models.clear();
}
void clear()
{
	const bool still = gamma_stage.still;
	drop();
	hush();
	xr_vector<float> ground;
	if (gamma_stage.scenery.size()) ground.swap(gamma_stage.ground);
	gamma_stage = GammaStage();
	gamma_stage.ground.swap(ground);
	gamma_stage.still = still;
}
void show(bool on) { gamma_stage.on = on; }
void still(bool on) { gamma_stage.still = on; }
void scenery(LPCSTR name) { gamma_stage.scenery = name; }
void camera(float x, float y, float z, float a, float b, float c, float fov)
{
	gamma_stage.eye.set(x, y, z);
	gamma_stage.look.set(a, b, c);
	gamma_stage.fov = fov;
}
void sun(float x, float y, float z) { gamma_stage.sun.set(x, y, z); }
void put(LPCSTR name, float value)
{
	static const struct { LPCSTR name; float GammaStage::* at; } all[] = {
		{"shift", &GammaStage::shift}, {"rise", &GammaStage::rise}, {"power", &GammaStage::power}, {"around", &GammaStage::around},
		{"rim", &GammaStage::rim}, {"fog", &GammaStage::fog}, {"fog_height", &GammaStage::fogHeight}, {"sky", &GammaStage::sky},
		{"colour", &GammaStage::colour}, {"shade", &GammaStage::shade}, {"grain", &GammaStage::grain}, {"reach", &GammaStage::reach},
		{"night", &GammaStage::night}, {"cover", &GammaStage::cover}, {"rain", &GammaStage::rain}, {"flash", &GammaStage::flash},
		{"wind", &GammaStage::wind}, {"leaves", &GammaStage::leaves}, {"flies", &GammaStage::flies}, {"dust", &GammaStage::dust}};
	for (auto& i : all)
		if (!xr_strcmp(i.name, name)) gamma_stage.*i.at = value;
}
int model(LPCSTR visual, LPCSTR motions, LPCSTR hide)
{
	GammaStage::Model m;
	m.visual = visual;
	m.motions = motions;
	m.hide = hide;
	for (u32 i = 0; i < gamma_stage.models.size(); ++i)
		if (gamma_stage.models[i].failed && gamma_stage.models[i].hidden)
		{
			gamma_stage.models[i] = m; // a free place
			return int(i);
		}
	gamma_stage.models.push_back(m);
	return int(gamma_stage.models.size()) - 1;
}
void take_away(u32 i)
{
	if (i >= gamma_stage.models.size()) return;
	auto& m = gamma_stage.models[i];
	if (m.made) ::Render->model_Delete(m.made);
	m = GammaStage::Model();
	m.failed = m.hidden = true;
}
void hide(u32 i, bool on)
{
	if (i < gamma_stage.models.size()) gamma_stage.models[i].hidden = on;
}
// Puts a weapon of the game into the hands of a model.
int hold(int who, LPCSTR section)
{
	const int i = model(pSettings->r_string(section, "visual"), "idle", "wpn_scope,wpn_silencer,wpn_launcher");
	auto& m = gamma_stage.models[i];
	m.holder = who;
	if (pSettings->line_exist(section, "position") && pSettings->line_exist(section, "orientation"))
	{
		const Fvector p = pSettings->r_fvector3(section, "position"), a = pSettings->r_fvector3(section, "orientation");
		m.grip.setHPB(deg2rad(a.x), deg2rad(a.y), deg2rad(a.z));
		m.grip.c = p;
	}
	return i;
}
float ground(float x, float z)
{
	constexpr int Half = GammaStage::Ground, Side = Half * 2 + 1;
	if (gamma_stage.ground.size() != Side * Side || _abs(x) >= Half || _abs(z) >= Half) return 1000;
	const int i = iFloor(x) + Half, j = iFloor(z) + Half;
	const float u = x - floorf(x), v = z - floorf(z), *g = &gamma_stage.ground[j * Side + i];
	if (_max(_max(g[0], g[1]), _max(g[Side], g[Side + 1])) > 500) return 1000; // the end of the floor
	return (g[0] * (1 - u) + g[1] * u) * (1 - v) + (g[Side] * (1 - u) + g[Side + 1] * u) * v;
}

// --- what is heard in the menu
struct Heard { ref_sound s; bool loop; };
xr_vector<Heard*> heard;
int sound(LPCSTR name, float volume, bool loop)
{
	string_path path;
	if (!FS.exist(path, "$game_sounds$", name, ".ogg")) return -1;
	u32 i = 0;
	while (i < heard.size() && (heard[i]->loop || heard[i]->s._feedback())) ++i;
	if (i == heard.size()) heard.push_back(xr_new<Heard>());
	Heard& h = *heard[i];
	h.s.destroy();
	h.loop = loop;
	h.s.create(name, strstr(name, "music") == name ? st_Music : st_Effect, sg_SourceType);
	h.s.play(nullptr, sm_2D | (loop ? sm_Looped : 0));
	h.s.set_volume(volume);
	return int(i);
}
void volume(u32 i, float v)
{
	if (i < heard.size() && heard[i]->s._feedback()) heard[i]->s.set_volume(v);
}
void hush()
{
	for (Heard* h : heard)
	{
		h->s.destroy();
		xr_delete(h);
	}
	heard.clear();
}
void place(u32 i, float x, float y, float z, float yaw, float pitch, float size)
{
	if (i >= gamma_stage.models.size()) return;
	auto& m = gamma_stage.models[i];
	m.at.set(x, y, z);
	m.yaw = yaw;
	m.pitch = pitch;
	m.size = size;
}
void loading(LPCSTR visual, LPCSTR motions, LPCSTR hide, LPCSTR name, LPCSTR text, float yaw, float size)
{
	GammaLoading::Item i;
	i.visual = visual;
	i.motions = motions;
	i.hide = hide;
	i.name = name;
	i.text = text;
	i.yaw = yaw;
	i.size = size;
	gamma_loading.items.push_back(i);
}
void fill()
{
	gamma_loading.items.clear();
	hush();
	::luabind::functor<void> f;
	if (!ai().script_engine().functor("clair_loading.fill", f)) return;
	try { f(); }
	catch (...) { Msg("! GRE loading: the list of things was not made"); }
}

// Every world keeps its saves in a folder of its own; an empty name gives the common one back.
void saves(LPCSTR world)
{
	static string_path common = "";
	FS_Path* p = FS.get_path("$game_saves$");
	if (!common[0]) xr_strcpy(common, p->m_Path);
	string_path folder;
	xr_strcpy(folder, common);
	if (world && world[0]) xr_strcat(folder, world), xr_strcat(folder, "\\");
	xr_strlwr(folder);
	if (!xr_strcmp(folder, p->m_Path)) return;
	VerifyPath(folder);
	xr_free(p->m_Path);
	p->m_Path = xr_strdup(folder);
	FS.rescan_path(p->m_Path, p->m_Flags.is(FS_Path::flRecurse));
	Msg("* GRE worlds: saves are in %s", folder);
}
LPCSTR saves_folder() { return FS.get_path("$game_saves$")->m_Path; }
void folder(LPCSTR path)
{
	string_path p;
	xr_strcpy(p, path);
	VerifyPath(p);
}
bool held(int button) { return pInput && pInput->iGetAsyncBtnState(button); }
bool in_game() { return !!g_pGameLevel; }
}

void GammaStageScript::register_script(lua_State* L)
{
	gamma_loading.fill = fill;
	module(L, "clair")
	[
		def("clear", clear),
		def("drop_models", drop),
		def("show", show),
		def("still", still),
		def("scenery", scenery),
		def("camera", camera),
		def("sun", sun),
		def("set", put),
		def("model", model),
		def("place", place),
		def("remove", take_away),
		def("hide", hide),
		def("hold", hold),
		def("ground", ground),
		def("sound", sound),
		def("volume", volume),
		def("hush", hush),
		def("loading", loading),
		def("saves", saves),
		def("saves_folder", saves_folder),
		def("folder", folder),
		def("held", held),
		def("in_game", in_game)
	];
}
