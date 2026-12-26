#include "pch_script.h"
#include "ai_space.h"
#include "level_graph.h"
#include "game_level_cross_table.h"
#include "alife_simulator.h"
#include "../xrServerEntities/xrServer_Objects_ALife.h"
#include "script_engine.h"
#include "script_game_object.h"
#include "Weapon.h"
#include "Inventory.h"
#include "InventoryOwner.h"
#include "../xrServerEntities/xrServer_Objects_ALife_Items.h"
#include "GammaStageScript.h"
#include "../xrEngine/GammaStage.h"
#include "../xrEngine/Render.h"
#include "../xrEngine/xr_input.h"
#include "GammaTune.h"
#include "../xrSound/GammaMixer.h"
#include "../xrCore/GammaTables.h"

using namespace luabind;

namespace
{
void table(LPCSTR name, LPCSTR text) { GammaTables::put(name, text); }
void table_set(LPCSTR name, LPCSTR section, LPCSTR key, LPCSTR value) { GammaTables::set(name, section, key, value); }
void look(LPCSTR name) { GammaTables::look(name); }
void mixer_load(LPCSTR text) { GammaMixer::load(text); }
bool bus_volume(LPCSTR bus, float decibels, float seconds) { return GammaMixer::volume(bus, decibels, seconds); }
bool bus_mute(LPCSTR bus, bool on) { return GammaMixer::mute(bus, on); }
bool sound_mood(LPCSTR name, float seconds) { return GammaMixer::mood(name, seconds); }
void mixer_reset() { GammaMixer::reset(); }
LPCSTR mixer_state() { static xr_string text; GammaMixer::state(text); return text.c_str(); }
LPCSTR mixer_changed() { static xr_string text; GammaMixer::changed(text); return text.c_str(); }
}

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
// Other motions for one that is on the stage already
void act(u32 i, LPCSTR motions)
{
	if (i >= gamma_stage.models.size()) return;
	gamma_stage.models[i].motions = motions;
	gamma_stage.models[i].again = true;
}
float pace(u32 i) { return i < gamma_stage.models.size() && gamma_stage.models[i].ready ? gamma_stage.models[i].pace : -1; }
void pose(u32 i, float seconds) { if (i < gamma_stage.models.size()) gamma_stage.models[i].pose = seconds; }
void lean(u32 i, float roll) { if (i < gamma_stage.models.size()) gamma_stage.models[i].roll = roll; }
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
// Music goes by its own volume and stays near the other sounds, however low those are set
float beside() { return psSoundVMusic * _max(psSoundVEffects, .08f); }
// The player's own music keeps quiet with the rest while the game is out of sight
struct Tune : pureAppActivate, pureAppDeactivate
{
	float loud = 0;
	bool playing = false;
	void OnAppActivate() override { gamma_tune::pause(false); }
	void OnAppDeactivate() override { gamma_tune::pause(true); }
	void stop()
	{
		if (!playing) return;
		playing = false;
		gamma_tune::stop();
		Device.seqAppActivate.Remove(this);
		Device.seqAppDeactivate.Remove(this);
	}
} tune;
bool tune_play(LPCSTR path, float loud)
{
	tune.stop();
	const long hr = gamma_tune::open(path);
	if (hr < 0)
	{
		Msg("! GRE music: %s can not be played, 0x%08x", path, hr);
		return false;
	}
	tune.loud = loud;
	tune.playing = true;
	Device.seqAppActivate.Add(&tune);
	Device.seqAppDeactivate.Add(&tune);
	gamma_tune::volume(loud * beside());
	gamma_tune::pause(!Device.b_is_Active);
	return true;
}
// Is it still going? The volume of the settings is followed on the way.
bool tune_on()
{
	if (!tune.playing) return false;
	gamma_tune::volume(tune.loud * beside());
	return !Device.b_is_Active || !gamma_tune::ended();
}
void tune_stop() { tune.stop(); }
bool sounding(int i) { return i >= 0 && u32(i) < heard.size() && heard[i]->s._feedback(); }
void music(int i, float v) { if (sounding(i)) heard[i]->s.set_volume(v * _max(psSoundVEffects, .08f)); }
void silence(int i) { if (i >= 0 && u32(i) < heard.size()) heard[i]->s.destroy(); }
void volume(u32 i, float v)
{
	if (i < heard.size() && heard[i]->s._feedback()) heard[i]->s.set_volume(v);
}
void hush()
{
	tune.stop();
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
	string_path own;
	if (!FS.exist(own, "$game_scripts$", "clair_loading.script")) return;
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
// Puts a thing on at once: right after loading the usual way through the server comes ten seconds late. Slot 0 is the belt.
void wear(CScriptGameObject* what, u32 slot)
{
	CInventoryItem* item = what ? smart_cast<CInventoryItem*>(&what->object()) : nullptr;
	CInventoryOwner* who = item && item->object().H_Parent() ? smart_cast<CInventoryOwner*>(item->object().H_Parent()) : nullptr;
	if (!who || slot > LAST_SLOT) return;
	CInventory& all = who->inventory();
	if (!slot)
	{
		if (!all.InBelt(item) && all.CanPutInBelt(item)) all.Belt(item);
		return;
	}
	PIItem old = all.ItemFromSlot(u16(slot));
	if (old == item) return;
	if (old) all.Ruck(old);
	all.Slot(u16(slot), item, true);
}
void folder(LPCSTR path)
{
	string_path p;
	xr_strcpy(p, path);
	VerifyPath(p);
}
// Files of people, worlds and their saves may be taken away and put in place, nothing else may.
bool ours(LPCSTR path)
{
	string_path root, low;
	auto level = [](char* s) { xr_strlwr(s); for (; *s; ++s) if (*s == '/') *s = '\\'; };
	xr_strcpy(low, path);
	level(low);
	if (strstr(low, "..")) return false;
	for (LPCSTR folder : {"clair\\people\\", "clair\\worlds\\", "savedgames\\w"})
	{
		FS.update_path(root, "$app_data_root$", folder);
		level(root);
		if (strstr(low, root) == low) return true;
	}
	return false;
}
bool erase(LPCSTR path)
{
	if (!ours(path)) return false;
	const DWORD a = GetFileAttributesA(path);
	if (a == INVALID_FILE_ATTRIBUTES) return false;
	return a & FILE_ATTRIBUTE_DIRECTORY ? !!RemoveDirectoryA(path) : !!DeleteFileA(path);
}
bool put_in_place(LPCSTR from, LPCSTR to)
{
	return ours(from) && ours(to) && MoveFileExA(from, to, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
}
// A thing with a name, settings of its own, a look and a size, as if it had been in the spawn of the world.
CSE_Abstract* born(LPCSTR section, Fvector place, u32 cell, float turn, LPCSTR name, LPCSTR settings, LPCSTR visual, float radius)
{
	auto* sim = const_cast<CALifeSimulator*>(ai().get_alife());
	const auto* graph = ai().get_level_graph();
	if (!sim || !graph || !graph->valid_vertex_id(cell) || !pSettings->section_exist(section)) return nullptr;
	auto* object = sim->spawn_item(section, place, cell, ai().cross_table().vertex(cell).game_vertex_id(), ALife::_OBJECT_ID(-1), false);
	auto* dynamic = smart_cast<CSE_ALifeDynamicObject*>(object);
	if (!dynamic) return nullptr;
	object->o_Angle.set(0, turn, 0);
	if (name && *name) object->set_name_replace(name);
	if (settings && *settings) object->m_ini_string = settings;
	if (visual && *visual) if (auto* look = object->visual()) look->set_visual(visual);
	if (radius > 0)
		if (auto* shape = object->shape())
		{
			CShapeData::shape_def ball;
			ball.type = 0;
			ball.data.sphere.P.set(0, 0, 0);
			ball.data.sphere.R = radius;
			shape->assign_shapes(&ball, 1);
		}
	sim->register_object(dynamic, true);
	return object;
}
// How many cells the ground of the level has
u32 cells() { const auto* graph = ai().get_level_graph(); return graph ? graph->header().vertex_count() : 0; }
// The knot of the big map that a cell of the ground belongs to
int knot(u32 cell)
{
	const auto* graph = ai().get_level_graph();
	return graph && ai().get_cross_table() && graph->valid_vertex_id(cell) ? int(ai().cross_table().vertex(cell).game_vertex_id()) : -1;
}
// A thing that comes with its owner from another world: called before alife():register().
void prepare(CSE_Abstract* object, float condition, int addons, int elapsed, int type, LPCSTR upgrades)
{
	if (auto* item = smart_cast<CSE_ALifeInventoryItem*>(object))
	{
		if (condition >= 0) item->m_fCondition = condition;
		string128 name;
		for (int i = 0, n = _GetItemCount(upgrades); i < n; ++i)
			if (_GetItem(upgrades, i, name)[0]) item->m_upgrades.push_back(name);
	}
	if (auto* weapon = smart_cast<CSE_ALifeItemWeapon*>(object))
	{
		if (addons >= 0) weapon->m_addon_flags.assign(u8(addons));
		if (elapsed >= 0) weapon->a_elapsed = u16(elapsed);
		if (type >= 0) weapon->ammo_type = u8(type);
	}
	else if (auto* ammo = smart_cast<CSE_ALifeItemAmmo*>(object))
		if (elapsed > 0) ammo->a_elapsed = u16(elapsed);
}
int addons(CScriptGameObject* object)
{
	const CWeapon* weapon = object ? smart_cast<CWeapon*>(&object->object()) : nullptr;
	return weapon ? weapon->GetAddonsState() : -1;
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
		def("act", act),
		def("pace", pace),
		def("lean", lean),
		def("pose", pose),
		def("hide", hide),
		def("hold", hold),
		def("ground", ground),
		def("born", born),
		def("knot", knot),
		def("cells", cells),
		def("sound", sound),
		def("wear", wear),
		def("sounding", sounding),
		def("silence", silence),
		def("music", music),
		def("tune", tune_play),
		def("tune_on", tune_on),
		def("tune_stop", tune_stop),
		def("volume", volume),
		def("hush", hush),
		def("loading", loading),
		def("saves", saves),
		def("saves_folder", saves_folder),
		def("folder", folder),
		def("erase", erase),
		def("put_in_place", put_in_place),
		def("prepare", prepare),
		def("addons", addons),
		def("held", held),
		def("in_game", in_game),
		def("table", table),
		def("table_set", table_set),
		def("look", look),
		def("mixer_load", mixer_load),
		def("mixer_state", mixer_state),
		def("mixer_changed", mixer_changed),
		def("mixer_reset", mixer_reset),
		def("bus_volume", bus_volume),
		def("bus_mute", bus_mute),
		def("sound_mood", sound_mood)
	];
}
