#include "stdafx.h"
#include "pch_script.h"
#include "GammaCoop.h"
#include "GammaLink.h"
#include "GammaRouter.h"
#include "GammaTalk.h"
#include "GammaThings.h"
#include "UsableScriptObject.h"
#include "script_game_object.h"
#include "../xrCore/GammaTables.h"
#include "../xrSound/GammaVoice.h"
#include "ai_space.h"
#include "script_engine.h"
#include "alife_simulator.h"
#include "alife_object_registry.h"
#include "alife_graph_registry.h"
#include "alife_storage_manager.h"
#include "xrServer_Objects_ALife_Monsters.h"
#include "level_graph.h"
#include "game_level_cross_table.h"
#include "Level.h"
#include "Actor.h"
#include "../xrCore/os_clipboard.h"
#include "ActorCondition.h"
#include "ai/stalker/ai_stalker.h"
#include "ai/monsters/basemonster/base_monster.h"
#include "stalker_movement_manager_smart_cover.h"
#include "CharacterPhysicsSupport.h"
#include "PHMovementControl.h"
#include "Inventory.h"
#include "Weapon.h"
#include "Missile.h"
#include "Explosive.h"
#include "ParticlesObject.h"
#include "../xrPhysics/PhysicsShell.h"
#include "ai_object_location.h"
#include "hit.h"
#include "character_community.h"
#include "../Include/xrRender/KinematicsAnimated.h"
#include "../Include/xrRender/Kinematics.h"
#include "../Include/xrRender/animation_blend.h"
#include "../xrEngine/XR_IOConsole.h"
#include "../xrEngine/CameraBase.h"
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

namespace GammaCoop
{
Role role = Alone;
char player_name[64] = "";
int most = 8, hurting = 0, shown = 0, port = 27310, router = 1;
namespace
{
enum : u8 { Hello = 'H', World = 'W', Ready = 'R', You = 'Y', Info = 'I', Gone = 'G', Died = 'D', States = 'S', Shot = 'F', Hurt = 'T', Words = 'L', Refuse = 'N', Voice = 'V', Body = 'B', Use = 'U', Throw = 'M', Boom = 'E' };
enum : u16 { Version = 2 };

s16 turn(float a) { return s16(iFloor(angle_normalize_signed(a) / PI * 32767.f)); }
float turned(s16 a) { return float(a) / 32767.f * PI; }

struct Move { u8 part; u16 slot, idx, time; u8 speed; }; // time in 1/100 s, speed in 1/32
struct Pose
{
	u32 when = 0;
	Fvector place = {0, 0, 0};
	s16 h = 0, p = 0, b = 0, look = 0, tilt = 0;
	u8 health = 255;
	u8 count = 0;
	Move moves[6];
};
void write(Out& o, u16 id, const Pose& s)
{
	o.put(id).put(s.place).put(s.h).put(s.p).put(s.b).put(s.look).put(s.tilt).put(s.health).put(s.count);
	for (u8 i = 0; i < s.count; ++i) o.put(s.moves[i].part).put(s.moves[i].slot).put(s.moves[i].idx).put(s.moves[i].time).put(s.moves[i].speed);
}
bool read(In& r, u16& id, Pose& s)
{
	id = r.get<u16>(), s.place = r.place(), s.h = r.get<s16>(), s.p = r.get<s16>(), s.b = r.get<s16>(), s.look = r.get<s16>(), s.tilt = r.get<s16>();
	s.health = r.get<u8>(), s.count = r.get<u8>();
	if (s.count > 6) r.good = false;
	for (u8 i = 0; r.good && i < s.count; ++i)
		s.moves[i].part = r.get<u8>(), s.moves[i].slot = r.get<u16>(), s.moves[i].idx = r.get<u16>(), s.moves[i].time = r.get<u16>(), s.moves[i].speed = r.get<u8>();
	return r.good;
}

struct About // what a body is; goes again when it changes
{
	bool person = false; // a player
	std::string section, visual, name, side, gun;
	bool operator==(const About& o) const { return person == o.person && section == o.section && visual == o.visual && name == o.name && side == o.side && gun == o.gun; }
};

struct Follower // a body here that lives there
{
	About about;
	std::vector<Pose> poses; // the last ones, by time
	float step = 100; // usual ms between them
	u16 asked = Nobody; // the weapon that is on its way to the hands
	u32 since = 0;
	bool born = false; // made here for this
	u32 slow = 0;
};
std::map<u16, Follower> bodies; // by our numbers
std::map<u16, u16> ours; // a guest: the number of the host -> ours
std::map<u16, u16> fallen; // a guest: the dead, as above
struct Falling { u16 by; u32 since; };
std::map<u16, u32> husks; // bodies of players who have got up elsewhere
std::map<u16, Falling> falling; // must die as soon as they are here
u16 mine = Nobody; // a guest: who I am for the host

struct Friend
{
	std::string name;
	bool ready = false, given = false;
	u16 body = Nobody; // the host: its number here
	About about;
	std::map<u16, About> told;
	std::map<u16, u32> sent;
	std::set<u16> dead; // it knows that they are
	u32 things = 0;
	bool settled = false;
	Fvector spot = {0, 0, 0}; // where the friend was last
};
std::map<u32, Friend> friends; // by the line
u32 the_host = 0;
std::map<u32, float> clocks; // of the other computers, against ours
std::unique_ptr<GammaLink::Line> line;
GammaLink::Invite invitation;
std::string my_name = "friend", trouble, saving;
u32 save_time = 0, looked = 0, spoken = 0;
u32 waiting_world = 0;
bool foes = false; // players hurt each other
bool undying = false; // a match: the fallen player lies and gets up without friends too
xr_map<u16, u8> sides; // bodies in a match by the numbers of this game
int side_of(u16 id) { const auto i = sides.find(id); return i == sides.end() ? 0 : i->second; }
bool rivals(u16 a, u16 b) { const int x = side_of(a), y = side_of(b); return x && y ? x != y : foes; }
bool in_world = false, lying = false;
About told_me;
CTimer timer;

CInifile* table() { static GammaTables::File file("coop"); return file.ini; }
float number(LPCSTR part, LPCSTR key, float usual) { return table() && table()->line_exist(part, key) ? table()->r_float(part, key) : usual; }
bool playing() { return g_pGameLevel && Level().bReady && Actor() && ai().get_alife() && Device.dwPrecacheFrame == 0; }
const CALifeSimulator& life() { return ai().alife(); }

template <class... A> void lua(LPCSTR name, A... args)
{
	string128 full;
	strconcat(sizeof(full), full, "gre_coop.", name);
	luabind::functor<void> f;
	if (ai().script_engine().functor(full, f)) f(args...);
}
void event(LPCSTR what, u32 who, LPCSTR text) { lua("event", what, int(who), text); }

// --- what a body does now
void capture(CEntityAlive& e, Pose& s)
{
	s.when = Device.dwTimeGlobal;
	s.place = e.Position();
	float h, p, b;
	e.XFORM().getHPB(h, p, b);
	s.h = turn(h), s.p = turn(p), s.b = turn(b), s.look = s.h, s.tilt = 0;
	if (auto* a = smart_cast<CActor*>(&e)) a->cam_Active()->vDirection.getHP(h, p), s.look = turn(h), s.tilt = turn(-p);
	else if (auto* a = smart_cast<CAI_Stalker*>(&e)) s.look = turn(-a->movement().m_head.current.yaw), s.tilt = turn(a->movement().m_head.current.pitch);
	s.health = u8(iFloor(clampr(e.GetfHealth(), 0.f, 1.f) * 254) + (e.g_Alive() ? 1 : 0));
	s.count = 0;
	auto* k = smart_cast<IKinematicsAnimated*>(e.Visual());
	if (!k) return;
	for (u8 part = 0; part < MAX_PARTS && s.count < 6; ++part)
	{
		if (!k->partitions().part(part)) continue;
		CBlend* best = nullptr;
		for (u32 i = 0, n = k->LL_PartBlendsCount(part); i < n; ++i)
		{
			CBlend* one = k->LL_PartBlend(part, i);
			if (one->channel == 0 && one->blend_state() == CBlend::eAccrue) best = one; // the last is the newest
		}
		if (!best || !best->motionID.valid()) continue;
		Move& m = s.moves[s.count++];
		m.part = part, m.slot = best->motionID.slot, m.idx = best->motionID.idx;
		m.time = u16(clampr(best->timeCurrent * 100.f, 0.f, 65535.f));
		m.speed = best->playing ? u8(clampr(best->speed * 32.f, 0.f, 255.f)) : 0;
	}
}
void act(CEntityAlive& e, const Pose& s)
{
	auto* k = smart_cast<IKinematicsAnimated*>(e.Visual());
	if (!k) return;
	for (u8 i = 0; i < s.count; ++i)
	{
		const Move& m = s.moves[i];
		if (m.part >= MAX_PARTS || !k->partitions().part(m.part)) continue;
		if (m.slot >= k->LL_MotionsSlotCount() || m.idx >= const_cast<shared_motions&>(k->LL_MotionsSlot(m.slot)).motion_defs()->size()) continue;
		const MotionID id(m.slot, m.idx);
		CBlend* now = nullptr;
		for (u32 n = 0; n < k->LL_PartBlendsCount(m.part); ++n)
		{
			CBlend* one = k->LL_PartBlend(m.part, n);
			if (one->channel == 0 && one->blend_state() == CBlend::eAccrue) now = one;
		}
		const float time = m.time / 100.f;
		if (!now || now->motionID != id)
		{
			CMotionDef* def = k->LL_GetMotionDef(id);
			now = k->LL_PlayCycle(m.part, id, TRUE, def->Accrue(), def->Falloff(), def->Speed(), def->StopAtEnd(), nullptr, nullptr, 0);
			if (!now) continue;
			now->timeCurrent = _min(time, now->timeTotal);
			if (m.part == 0 || i == 0)
				if (auto* steps = smart_cast<CStepManager*>(&e)) steps->on_animation_start(id, now);
		}
		else
		{
			float off = time - now->timeCurrent;
			if (now->timeTotal > 0 && !now->stop_at_end) off -= floorf(off / now->timeTotal + .5f) * now->timeTotal;
			if (_abs(off) > .3f) now->timeCurrent = _min(time, now->timeTotal);
			else now->timeCurrent = clampr(now->timeCurrent + off * .2f, 0.f, now->timeTotal);
		}
		now->speed = m.speed / 32.f;
		if (m.speed) now->playing = TRUE;
	}
}

About tell(CEntityAlive& e)
{
	About a;
	a.section = *e.cNameSect();
	a.visual = *e.cNameVisual();
	a.name = e.Name() ? e.Name() : "";
	const Follower* f = nullptr;
	const auto it = bodies.find(e.ID());
	if (it != bodies.end()) f = &it->second;
	a.person = e.ID() == 0 || (f && f->about.person);
	if (auto* owner = smart_cast<CInventoryOwner*>(&e))
	{
		a.side = *owner->CharacterInfo().Community().id();
		if (const PIItem item = owner->inventory().ActiveItem()) a.gun = *item->object().cNameSect();
	}
	if (f) a.gun = f->about.gun; // while it is still on its way
	return a;
}
void put(Out& o, const About& a) { o.put(u8(a.person)).text(a.section.c_str()).text(a.visual.c_str()).text(a.name.c_str()).text(a.side.c_str()).text(a.gun.c_str()); }
About get(In& r) { About a; a.person = !!r.get<u8>(); a.section = r.text(); a.visual = r.text(); a.name = r.text(); a.side = r.text(); a.gun = r.text(); return a; }

void send(u32 to, const Out& o, bool sure) { if (line) line->send(to, o.b.data(), o.b.size(), sure); }

// --- bodies
CSE_ALifeDynamicObject* record(u16 id) { return ai().get_alife() ? ai().alife().objects().object(id, true) : nullptr; }

void dress(CSE_ALifeDynamicObject* o, const About& a)
{
	if (a.visual.size()) if (auto* look = o->visual()) look->set_visual(a.visual.c_str());
	if (auto* t = smart_cast<CSE_ALifeTraderAbstract*>(o))
	{
		if (a.name.size()) t->m_character_name = a.name.c_str();
		CHARACTER_COMMUNITY side;
		if (a.side.size() && CHARACTER_COMMUNITY::IdToIndex(a.side.c_str(), CHARACTER_COMMUNITY_INDEX(-1), true) != CHARACTER_COMMUNITY_INDEX(-1))
			side.set(a.side.c_str()), t->m_community_index = side.index();
	}
}
// A body for somebody from another computer
u16 make(const About& a, const Fvector& place)
{
	LPCSTR section = a.section.c_str();
	if (a.person) section = table() && table()->line_exist("rules", "body") ? table()->r_string("rules", "body") : pSettings->section_exist("person") ? "person" : "stalker";
	if (!pSettings->section_exist(section)) { Msg("! GRE coop: there is no section %s for a body", section); return Nobody; }
	const auto& graph = ai().level_graph();
	u32 cell = graph.vertex_id(place);
	if (!graph.valid_vertex_id(cell)) cell = Actor()->ai_location().level_vertex_id();
	if (!graph.valid_vertex_id(cell)) { Msg("! GRE coop: no ground for %s", section); return Nobody; }
	auto& sim = const_cast<CALifeSimulator&>(life());
	auto* e = smart_cast<CSE_ALifeDynamicObject*>(sim.spawn_item(section, place, cell, ai().cross_table().vertex(cell).game_vertex_id(), Nobody, false));
	if (!e) { Msg("! GRE coop: %s is not born", section); return Nobody; }
	dress(e, a);
	e->m_flags.set(CSE_ALifeObject::flCanSave, FALSE);
	e->can_switch_online(true), e->can_switch_offline(false);
	Follower& f = bodies[e->ID];
	f = Follower();
	f.about = a, f.born = true, f.since = Device.dwTimeGlobal;
	const u16 id = e->ID;
	sim.register_object(e, true);
	if (!e->m_bOnline) sim.switch_online(e);
	Msg("* GRE coop: %s \"%s\" is %u here", section, a.name.c_str(), id);
	return id;
}
void unmake(u16 id)
{
	GammaTalk::gone(id);
	const auto it = bodies.find(id);
	const bool made = it != bodies.end() && it->second.born;
	if (it != bodies.end()) bodies.erase(it);
	auto* e = record(id);
	if (!e) return;
	auto& sim = const_cast<CALifeSimulator&>(life());
	if (made) let_go(e);
	else if (e->m_bOnline && role == Guest) sim.switch_offline(e);
}
void hold(CEntityAlive& e, Follower& f) // the same thing in the hands
{
	auto* owner = smart_cast<CInventoryOwner*>(&e);
	if (!owner) return;
	CInventory& bag = owner->inventory();
	const PIItem active = bag.ActiveItem();
	if (f.about.gun.empty())
	{
		if (bag.GetActiveSlot() != NO_ACTIVE_SLOT) bag.Activate(NO_ACTIVE_SLOT, true);
		return;
	}
	if (active && f.about.gun == *active->object().cNameSect()) return;
	if (const PIItem item = bag.Get(f.about.gun.c_str(), true))
	{
		f.asked = Nobody;
		const u16 slot = item->BaseSlot();
		if (slot == NO_ACTIVE_SLOT) return;
		if (bag.ItemFromSlot(slot) != item)
		{
			if (const PIItem old = bag.ItemFromSlot(slot)) bag.Ruck(old);
			bag.Slot(slot, item, true);
		}
		bag.Activate(slot, true);
		return;
	}
	if (f.asked != Nobody && record(f.asked)) return;
	if (!f.about.person || !pSettings->section_exist(f.about.gun.c_str())) return;
	auto* self = record(e.ID());
	if (!self) return;
	auto* item = smart_cast<CSE_ALifeDynamicObject*>(const_cast<CALifeSimulator&>(life()).spawn_item(f.about.gun.c_str(), e.Position(), self->m_tNodeID, self->m_tGraphID, e.ID(), false));
	if (item) item = let_in(item);
	if (auto* o = item) o->m_flags.set(CSE_ALifeObject::flCanSave, FALSE), f.asked = item->ID;
}

void know(u16 id, const About& a) // the same body has changed
{
	const auto it = bodies.find(id);
	if (it == bodies.end()) return;
	const std::string old = it->second.about.visual;
	it->second.about = a;
	auto* e = smart_cast<CEntityAlive*>(Level().Objects.net_Find(id));
	if (e && a.visual.size() && old != a.visual && FS.exist("$game_meshes$", (a.visual + ".ogf").c_str())) e->cNameVisual_set(a.visual.c_str());
}
void feed(u32 from, u16 id, Pose& s)
{
	const auto it = bodies.find(id);
	if (it == bodies.end()) return;
	Follower& f = it->second;
	const float now = float(Device.dwTimeGlobal), off = now - float(s.when);
	auto clock = clocks.find(from);
	if (clock == clocks.end()) clock = clocks.emplace(from, off).first;
	clock->second = off < clock->second ? off : clock->second + (off - clock->second) * .002f; // the quickest way is the true one
	s.when = u32(float(s.when) + clock->second);
	if (!f.poses.empty())
	{
		if (s.when <= f.poses.back().when) return;
		f.step += (_min(float(s.when - f.poses.back().when), 600.f) - f.step) * .2f;
	}
	f.poses.push_back(s);
	if (f.poses.size() > 12) f.poses.erase(f.poses.begin());
}
float mix(s16 a, s16 b, float t) { return turned(a) + angle_normalize_signed(turned(b) - turned(a)) * t; }

u16 local(u16 theirs) { const auto it = ours.find(theirs); return it == ours.end() ? u16(Nobody) : it->second; }
u16 remote(u16 id) // our number -> of the host
{
	if (role == Host) return id;
	if (id == 0) return mine;
	for (const auto& e : ours) if (e.second == id) return e.first;
	return Nobody;
}
u16 known(u16 theirs) { return role == Host ? theirs : theirs == mine ? 0 : local(theirs); }
CEntityAlive* alive(u16 id) { return id == Nobody ? nullptr : smart_cast<CEntityAlive*>(Level().Objects.net_Find(id)); }
Friend* owner(u16 body, u32& peer) { for (auto& e : friends) if (e.second.body == body) { peer = e.first; return &e.second; } return nullptr; }

// --- the world of the host for a new friend
std::string save_path(LPCSTR name, LPCSTR ext)
{
	string_path p;
	FS.update_path(p, "$game_saves$", (std::string(name) + ext).c_str());
	return p;
}
bool file(const std::string& path, Bytes& b)
{
	FILE* f = fopen(path.c_str(), "rb");
	if (!f) return false;
	fseek(f, 0, SEEK_END);
	b.resize(size_t(ftell(f)));
	fseek(f, 0, SEEK_SET);
	const bool good = b.empty() || fread(b.data(), 1, b.size(), f) == b.size();
	fclose(f);
	return good;
}
const char* const kinds[] = {".scop", ".scoc"};
void give_world()
{
	bool wanted = false;
	for (auto& e : friends) wanted |= e.second.settled && !e.second.given;
	if (!wanted || !playing()) return;
	if (saving.empty())
	{
		saving = "clair_together";
		save_time = Device.dwTimeGlobal;
		for (LPCSTR ext : kinds) DeleteFileA(save_path(saving.c_str(), ext).c_str());
		Console->Execute(("save " + saving).c_str());
		return;
	}
	if (Device.dwTimeGlobal - save_time < 1500) return;
	Out o(World);
	Bytes b;
	if (!file(save_path(saving.c_str(), ".scop"), b) || b.empty())
	{
		if (Device.dwTimeGlobal - save_time > 30000) { Msg("! GRE coop: the world is not saved, friends cannot come"); saving.clear(); }
		return;
	}
	o.put(u32(b.size())).raw(b.data(), b.size());
	b.clear();
	file(save_path(saving.c_str(), ".scoc"), b);
	o.put(u32(b.size())).raw(b.data(), b.size());
	for (auto& e : friends)
		if (e.second.settled && !e.second.given)
			e.second.given = true, send(e.first, o, true), Msg("* GRE coop: the world goes to %s, %u KB", e.second.name.c_str(), u32(o.b.size() / 1024));
	for (LPCSTR ext : kinds) DeleteFileA(save_path(saving.c_str(), ext).c_str());
	saving.clear();
}
void take_world(In r)
{
	const std::string name = "clair_visit";
	for (LPCSTR ext : kinds)
	{
		const std::string body = r.raw(r.get<u32>());
		if (!r.good) { trouble = "world"; return; }
		const std::string path = save_path(name.c_str(), ext);
		VerifyPath(path.c_str());
		IWriter* f = FS.w_open(path.c_str()); // so the engine knows that the file is there
		if (!f) { trouble = "disk"; return; }
		if (!body.empty()) f->w(body.data(), body.size());
		FS.w_close(f);
	}
	if (in_world && playing()) event("leaving", 0, "");
	in_world = false;
	if (g_pGameLevel) Console->Execute("disconnect");
	Console->Execute(("start server(" + name + "/single/alife/load) client(localhost)").c_str());
	event("coming", 0, "");
}

// --- the host tells everybody about those who are near
void tell_friends()
{
	const float reach = number("rules", "reach", 300.f);
	struct Near { CEntityAlive* e; Pose pose; About about; bool ready = false; };
	static std::vector<Near> all;
	all.clear();
	for (u32 i = 0, n = Level().Objects.o_count(); i < n; ++i)
	{
		CObject* o = Level().Objects.o_get_by_iterator(i);
		auto* e = o && !o->getDestroy() ? smart_cast<CEntityAlive*>(o) : nullptr;
		if (e && e->g_Alive() && (e->ID() == 0 && !lying || smart_cast<CAI_Stalker*>(e) || smart_cast<CBaseMonster*>(e))) all.push_back({e});
	}
	const u32 now = Device.dwTimeGlobal;
	for (auto& pair : friends)
	{
		Friend& f = pair.second;
		if (!f.ready) continue;
		if (const CEntityAlive* body = alive(f.body)) f.spot = body->Position();
		if (now - f.things > 400)
		{
			f.things = now;
			for (u32 i = 0, n = Level().Objects.o_count(); i < n; ++i)
			{
				CObject* o = Level().Objects.o_get_by_iterator(i);
				auto* e = o && !o->getDestroy() ? smart_cast<CEntityAlive*>(o) : nullptr;
				if (!e || e->g_Alive() || !e->ID() || husks.count(e->ID()) || f.dead.count(e->ID()) || e->Position().distance_to(f.spot) > 100) continue;
				f.dead.insert(e->ID());
				Out b(Body);
				b.put(e->ID()).put(e->Position()).put(s16(0));
				put(b, tell(*e));
				send(pair.first, b, true);
			}
			Things::tell(pair.first, f.spot);
		}
		Out o(States);
		o.put(now);
		const size_t empty = o.b.size();
		std::map<u16, u32> still;
		for (Near& n : all)
		{
			const u16 id = n.e->ID();
			if (id == f.body) continue;
			const bool person = id == 0 || bodies.count(id);
			const float far_off = n.e->Position().distance_to(f.spot);
			const auto last = f.sent.find(id);
			if (!person && far_off > (last == f.sent.end() ? reach : reach * 1.15f)) continue;
			const u32 before = last == f.sent.end() ? 0 : last->second;
			still[id] = before;
			const u32 pause = far_off < 30 ? 50 : far_off < 80 ? 90 : far_off < 160 ? 180 : 400;
			if (before && now - before < pause) continue;
			if (!n.ready) capture(*n.e, n.pose), n.about = tell(*n.e), n.ready = true;
			const auto told = f.told.find(id);
			if (told == f.told.end() || !(told->second == n.about))
			{
				Out i(Info);
				i.put(id).put(n.pose.place).put(n.pose.h);
				put(i, n.about);
				send(pair.first, i, true);
				f.told[id] = n.about;
			}
			write(o, id, n.pose);
			still[id] = now;
			if (o.b.size() > 1000) { send(pair.first, o, false); o.b.resize(empty); }
		}
		if (o.b.size() > empty) send(pair.first, o, false);
		for (const auto& e : f.sent) if (!still.count(e.first) && f.told.erase(e.first)) send(pair.first, Out(Gone).put(e.first), true);
		f.sent.swap(still);
	}
}
void tell_host()
{
	if (!the_host || mine == Nobody || lying) return;
	CActor* me = Actor();
	About a = tell(*me);
	a.name = my_name;
	if (!(a == told_me)) { Out o(Info); put(o, a); send(the_host, o, true); told_me = a; }
	Pose s;
	capture(*me, s);
	Out o(States);
	o.put(s.when);
	write(o, 0, s);
	send(the_host, o, false);
}

void put_hit(Out& o, u16 victim, const SHit& h, u16 from)
{
	o.put(victim).put(from).put(h.dir).put(h.power).put(h.boneID).put(h.p_in_bone_space).put(h.impulse).put(u16(h.hit_type)).put(h.armor_piercing);
}
void hurt(In& r, u32 peer)
{
	const u16 victim = r.get<u16>(), from = r.get<u16>();
	SHit h;
	h.dir = r.place(), h.power = r.get<float>(), h.boneID = r.get<u16>(), h.p_in_bone_space = r.place(), h.impulse = r.get<float>();
	h.hit_type = ALife::EHitType(r.get<u16>()), h.armor_piercing = r.get<float>();
	if (!r.good || !_valid(h.power) || !_valid(h.impulse) || !_valid(h.armor_piercing) || h.hit_type >= ALife::eHitTypeMax) return;
	if (role == Host)
	{
		const auto f = friends.find(peer);
		if (f == friends.end() || (from != f->second.body && from != Nobody)) return; // only for oneself
		u32 to = 0;
		if (victim == 0 || owner(victim, to))
			if (!rivals(known(victim), known(from))) return;
		if (to) { Out o(Hurt); put_hit(o, victim, h, from); send(to, o, true); return; }
	}
	CEntityAlive* who = alive(known(victim));
	CObject* by = alive(known(from));
	if (!who || !who->g_Alive()) return;
	if (h.boneID != BI_NONE && (!who->Visual() || h.boneID >= who->Visual()->dcast_PKinematics()->LL_BoneCount())) h.boneID = 0;
	h.who = by ? by : who;
	h.whoID = h.who->ID(), h.weaponID = Nobody;
	who->Hit(&h);
}

bool same_kind(CSE_ALifeDynamicObject* e, const About& a)
{
	auto* c = smart_cast<CSE_ALifeCreatureAbstract*>(e);
	return c && c->g_Alive() && a.section == *e->s_name && e->ID != 0;
}
void appear(In& r) // a guest: somebody of the host is near
{
	const u16 theirs = r.get<u16>();
	const Fvector place = r.place();
	const float h = turned(r.get<s16>());
	const About a = get(r);
	if (!r.good || theirs == mine) return;
	const u16 old = local(theirs);
	if (old != Nobody && record(old)) { know(old, a); return; }
	auto* e = a.person ? nullptr : record(theirs);
	if (!e || !same_kind(e, a) || bodies.count(theirs)) { const u16 id = make(a, place); if (id != Nobody) ours[theirs] = id; return; }
	ours[theirs] = theirs;
	Follower& f = bodies[theirs];
	f = Follower();
	f.about = a, f.since = Device.dwTimeGlobal;
	const u32 cell = ai().level_graph().vertex_id(place);
	if (!e->m_bOnline && ai().level_graph().valid_vertex_id(cell))
	{
		e->o_Position = place, e->o_Angle.set(0, -h, 0);
		e->m_tNodeID = cell, e->m_tGraphID = ai().cross_table().vertex(cell).game_vertex_id();
		dress(e, a);
		const_cast<CALifeSimulator&>(life()).switch_online(e);
	}
}

void kill(CEntityAlive& who, u16 by)
{
	who.SetfHealth(0);
	who.KillEntity(alive(by) ? by : who.ID());
}
void pass_voice(u16 from, u32 except, const u8* data, size_t size) // the host: to those who are near
{
	const CEntityAlive* who = alive(from);
	if (!who) return;
	Out o(Voice);
	o.put(from).raw(data, size);
	for (const auto& f : friends)
		if (f.first != except && f.second.ready)
			if (const auto* ear = alive(f.second.body)) if (ear->Position().distance_to(who->Position()) < GammaTalk::reach * 1.1f) send(f.first, o, false);
}

// --- grenades and explosions. Each belongs to the computer where it was made: there it hurts, for the others it only flies and bursts
struct Echo { Fmatrix from; Fvector speed, turn; u32 fuse, since; u16 by; bool flies; u32 token = 0; };
std::map<u16, Echo> echoes;
void share(u32 except, const Fvector& at, const Out& o) // to those who may see it
{
	if (role == Guest) { if (the_host) send(the_host, o, true); return; }
	for (const auto& e : friends) if (e.first != except && e.second.ready && e.second.spot.distance_to(at) < 250) send(e.first, o, true);
}
void fly()
{
	for (auto i = echoes.begin(); i != echoes.end();)
	{
		Echo& e = i->second;
		CObject* o = Level().Objects.net_Find(i->first);
		const u32 age = Device.dwTimeGlobal - e.since;
		if (!o && age > 3000 || age > 60000) { i = echoes.erase(i); continue; }
		auto* m = e.flies ? smart_cast<CMissile*>(o) : nullptr;
		if (m && m->PPhysicsShell() && m->PPhysicsShell()->isActive())
		{
			e.flies = false;
			m->PPhysicsShell()->SetGlTransformDynamic(e.from);
			m->PPhysicsShell()->set_LinearVel(e.speed);
			m->PPhysicsShell()->set_AngularVel(e.turn);
			m->XFORM().set(e.from);
			m->m_told = e.token;
			m->PPhysicsShell()->set_DynamicScales(1.f, 1.f);
			m->PPhysicsShell()->add_ObjectContactCallback(CMissile::ExitContactCallback); // flies out of the one who threw it
			m->PPhysicsShell()->set_CallbackData(smart_cast<CPhysicsShellHolder*>(Level().Objects.net_Find(e.by)));
			m->PPhysicsShell()->SetAllGeomTraced();
			m->PPhysicsShell()->SetAirResistance(0.f, 0.f);
			if (auto* x = smart_cast<CExplosive*>(m)) x->SetInitiator(e.by);
			m->set_destroy_time((e.fuse > age ? e.fuse - age : 0) + 1500); // its owner says when and where, this is for a lost word
		}
		++i;
	}
}
void catch_throw(In& r, u32 peer)
{
	const In whole = r;
	const std::string section = r.text();
	const u16 by = r.get<u16>();
	Echo e;
	e.from.identity();
	e.from.i = r.place(), e.from.j = r.place(), e.from.k = r.place(), e.from.c = r.place(), e.speed = r.place(), e.turn = r.place(), e.fuse = r.get<u32>(), e.token = r.get<u32>();
	if (!r.good || e.fuse > 60000 || e.speed.magnitude() > 200 || !pSettings->section_exist(section.c_str())) return;
	if (role == Host) share(peer, e.from.c, Out(Throw).raw(whole.at, whole.left));
	u32 cell = ai().level_graph().vertex_id(e.from.c);
	if (!ai().level_graph().valid_vertex_id(cell)) return;
	auto* o = smart_cast<CSE_ALifeDynamicObject*>(const_cast<CALifeSimulator&>(life()).spawn_item(section.c_str(), e.from.c, cell, ai().cross_table().vertex(cell).game_vertex_id(), Nobody, false));
	if (!o) return;
	if (!smart_cast<CSE_ALifeItemGrenade*>(o)) { CSE_Abstract* old = o; const_cast<CALifeSimulator&>(life()).server().FreeID(o->ID, 0); F_entity_Destroy(old); return; }
	e.since = Device.dwTimeGlobal, e.flies = true;
	const u16 who = known(role == Host ? friends[peer].body : by);
	e.by = who == Nobody ? 0 : who;
	const u16 id = o->ID;
	let_in(o);
	echoes[id] = e;
}
void catch_boom(In& r, u32 peer)
{
	const In whole = r;
	const std::string section = r.text();
	const u16 id = r.get<u16>();
	const Fvector at = r.place(), up = r.place();
	const u32 token = r.get<u32>();
	if (!r.good || !pSettings->section_exist(section.c_str())) return;
	if (role == Host) share(peer, at, Out(Boom).raw(whole.at, whole.left));
	if (token) for (auto& e : echoes) if (e.second.token == token)
	{
		CObject* o = Level().Objects.net_Find(e.first);
		auto* m = smart_cast<CMissile*>(o);
		auto* x = smart_cast<CExplosive*>(o);
		if (!m || !x || o->getDestroy()) return;
		m->set_destroy_time(60000);
		x->SetInitiator(e.second.by);
		x->GenExplodeEvent(at, up);
		return;
	}
	// a barrel or a mine that stands in both games
	CObject* o = Level().Objects.net_Find(id);
	auto* same = o && !o->getDestroy() && !xr_strcmp(*o->cNameSect(), section.c_str()) ? smart_cast<CExplosive*>(o) : nullptr;
	if (same)
	{
		echoes[id] = {Fmatrix().identity(), Fvector().set(0, 0, 0), Fvector().set(0, 0, 0), 0, Device.dwTimeGlobal, 0, false};
		if (same->Initiator() == Nobody) same->SetInitiator(0);
		same->GenExplodeEvent(at, up);
		return;
	}
	LPCSTR name = section.c_str();
	if (pSettings->line_exist(name, "explode_particles"))
	{
		Fmatrix m;
		m.identity();
		m.j.set(up).normalize_safe();
		Fvector::generate_orthonormal_basis(m.j, m.i, m.k);
		m.c.set(at);
		auto* p = CParticlesObject::Create(pSettings->r_string(name, "explode_particles"), TRUE);
		p->UpdateParent(m, Fvector().set(0, 0, 0));
		p->Play(false);
	}
	if (pSettings->line_exist(name, "snd_explode"))
	{
		static std::map<std::string, ref_sound> sounds;
		string256 first;
		LPCSTR line = pSettings->r_string(name, "snd_explode"); // a file, or a section with layers
		if (pSettings->section_exist(line) && pSettings->line_exist(line, "snd_1_layer")) line = pSettings->r_string(line, "snd_1_layer");
		_GetItem(line, 0, first);
		auto& s = sounds[first];
		if (!s._handle()) s.create(first, st_Effect, sg_SourceType);
		if (s._handle()) s.play_no_feedback(nullptr, 0, 0, const_cast<Fvector*>(&at));
	}
}

u32 content() // the same things must exist in both games, or the world of one can not be read by the other
{
	static u32 sum = 0;
	if (!sum) for (const auto& s : pSettings->sections()) sum = sum * 31 + crc32(*s->Name, s->Name.size());
	return sum;
}
void listen(GammaLink::Event& e)
{
	if (e.what == GammaLink::What::Joined)
	{
		if (role == Host) friends[e.peer] = Friend();
		else
		{
			the_host = e.peer;
			send(the_host, Out(Hello).put(u16(Version)).put(content()).text(my_name.c_str()), true);
			event("joined", 0, "");
		}
		return;
	}
	if (e.what == GammaLink::What::Left)
	{
		clocks.erase(e.peer);
		if (role == Guest) { trouble = the_host ? "lost" : "nobody"; return; }
		const auto f = friends.find(e.peer);
		if (f == friends.end()) return;
		const std::string name = f->second.name;
		if (f->second.body != Nobody && g_pGameLevel) unmake(f->second.body);
		friends.erase(f);
		Things::forget(e.peer);
		event("left", e.peer, name.c_str());
		return;
	}
	if (e.data.empty()) return;
	In r{e.data.data() + 1, e.data.size() - 1};
	const u8 kind = e.data[0];
	if (role == Host)
	{
		const auto it = friends.find(e.peer);
		if (it == friends.end()) return;
		Friend& f = it->second;
		if (kind == Hello)
		{
			if (r.get<u16>() != Version) { send(e.peer, Out(Refuse).text("version"), true); return; }
			if (r.get<u32>() != content()) { send(e.peer, Out(Refuse).text("content"), true); return; }
			f.name = r.text().substr(0, 40);
			if (f.name.empty()) f.name = "friend";
			f.settled = true;
			event("comes", e.peer, f.name.c_str());
			return;
		}
		if (!playing()) return;
		if (kind == Ready)
		{
			const Fvector place = r.place();
			About a = get(r);
			if (!r.good) return;
			if (f.body != Nobody) unmake(f.body);
			a.person = true, a.name = f.name;
			f.spot = place;
			f.body = make(a, place);
			f.about = a, f.ready = f.body != Nobody;
			f.told.clear(), f.sent.clear(), f.dead.clear();
			Things::forget(e.peer);
			send(e.peer, Out(You).put(f.body).put(u8(foes)), true);
			event("here", e.peer, f.name.c_str());
			return;
		}
		if (!f.ready) return;
		if (kind == Info) { About a = get(r); if (r.good) a.person = true, a.name = f.name, f.about = a, know(f.body, a); return; }
		if (kind == States)
		{
			Pose s;
			u16 id;
			s.when = r.get<u32>();
			if (read(r, id, s)) feed(e.peer, f.body, s);
			return;
		}
		if (kind == Died)
		{
			r.get<u16>();
			const u16 by = r.get<u16>(), id = f.body;
			if (id == Nobody) return;
			f.body = Nobody;
			if (auto* who = alive(id)) kill(*who, by);
			husks[id] = Device.dwTimeGlobal;
			event("died", e.peer, f.name.c_str());
			return;
		}
	}
	else
	{
		if (kind == World) { take_world(r); return; }
		if (kind == Refuse) { trouble = r.text(); return; }
		if (!playing() || !in_world) return;
		if (kind == You) { mine = r.get<u16>(), foes = !!r.get<u8>(); event("here", 0, my_name.c_str()); return; }
		if (kind == Info) { appear(r); return; }
		if (kind == Body) // lies dead there
		{
			In whole = r;
			const u16 theirs = r.get<u16>();
			if (!r.good || fallen.count(theirs)) return;
			const Fvector place = r.place();
			r.get<s16>();
			const About a = get(r);
			if (!r.good) return;
			auto* e = smart_cast<CSE_ALifeCreatureAbstract*>(record(theirs));
			if (e && !e->g_Alive() && a.section == *e->s_name) { fallen[theirs] = theirs; return; }
			appear(whole);
			if (const u16 id = local(theirs); id != Nobody) falling[theirs] = {Nobody, Device.dwTimeGlobal};
			return;
		}
		if (kind == Gone)
		{
			const u16 theirs = r.get<u16>(), id = local(theirs);
			if (falling.count(theirs)) return;
			ours.erase(theirs);
			if (id != Nobody) unmake(id);
			return;
		}
		if (kind == Died)
		{
			const u16 theirs = r.get<u16>(), by = r.get<u16>(), id = local(theirs);
			if (r.good && id != Nobody) falling[theirs] = {by, Device.dwTimeGlobal};
			return;
		}
		if (kind == States)
		{
			const u32 when = r.get<u32>();
			while (r.good && r.left)
			{
				Pose s;
				u16 id;
				s.when = when;
				if (read(r, id, s)) feed(e.peer, local(id), s);
			}
			return;
		}
	}
	if (!playing()) return;
	if (Things::heard(e.peer, kind, r, role == Host)) return;
	if (kind == Use)
	{
		const u16 id = r.get<u16>();
		if (role == Host) for (const auto& o : friends) if (o.first != e.peer && o.second.ready) send(o.first, Out(Use).put(id), true);
		auto* what = smart_cast<CGameObject*>(Level().Objects.net_Find(id));
		if (r.good && what && what->lua_game_object() && what->lua_game_object()->m_door) what->callback(GameObject::eUseObject)(what->lua_game_object(), Actor()->lua_game_object());
		return;
	}
	if (kind == Voice)
	{
		u16 from = r.get<u16>();
		if (role == Host) from = friends[e.peer].body, pass_voice(from, e.peer, r.at, r.left);
		if (r.good && known(from) != Nobody) GammaTalk::heard(known(from), r.at, r.left);
		return;
	}
	if (kind == Hurt) { hurt(r, e.peer); return; }
	if (kind == Throw) { catch_throw(r, e.peer); return; }
	if (kind == Boom) { catch_boom(r, e.peer); return; }
	if (kind == Shot)
	{
		const In whole = r;
		u16 from = r.get<u16>();
		const Fvector at = r.place(), dir = r.place();
		if (!r.good) return;
		if (role == Host)
		{
			from = friends[e.peer].body;
			for (const auto& o : friends) if (o.first != e.peer && o.second.ready) send(o.first, Out(Shot).put(from).put(at).put(dir), true);
		}
		auto* who = alive(known(from));
		auto* bag = who && who->g_Alive() ? smart_cast<CInventoryOwner*>(who) : nullptr;
		auto* gun = bag && bag->inventory().ActiveItem() ? smart_cast<CWeapon*>(bag->inventory().ActiveItem()) : nullptr;
		if (gun) gun->echo_shot(at, dir);
		return;
	}
	if (kind == Words)
	{
		const std::string name = r.text(), text = r.raw(r.left);
		lua("heard", int(e.peer), name.c_str(), text.c_str());
	}
}

void forget_world()
{
	GammaTalk::close();
	echoes.clear();
	bodies.clear(), ours.clear(), clocks.clear(), fallen.clear(), falling.clear(), husks.clear();
	Things::clear();
	mine = Nobody, told_me = About(), in_world = lying = false;
	for (auto& e : friends) e.second.body = Nobody, e.second.ready = false, e.second.told.clear(), e.second.sent.clear(), e.second.dead.clear();
}
}

static void connect_things()
{
	Things::world.send = [](u32 peer, const Out& o) { send(role == Guest ? the_host : peer, o, true); };
	Things::world.here = [](u16 theirs) { const auto i = fallen.find(theirs); if (i != fallen.end()) return i->second; const u16 id = known(theirs); if (id != Nobody) return id; return smart_cast<CSE_ALifeInventoryBox*>(record(theirs)) ? theirs : u16(Nobody); };
	Things::world.there = [](u16 id) { for (const auto& e : fallen) if (e.second == id) return e.first; return remote(id); };
}

void leave()
{
	if (!on()) return;
	Role was = role;
	if (was == Guest && in_world && playing()) event("leaving", 0, ""); // the last moment to write the character down
	if (g_pGameLevel && ai().get_alife()) while (!bodies.empty()) unmake(bodies.begin()->first);
	forget_world();
	friends.clear();
	the_host = 0, saving.clear();
	line.reset();
	GammaRouter::close();
	role = Alone;
	Msg("* GRE coop: closed");
	if (was == Guest && g_pGameLevel) Console->Execute("disconnect");
	event("closed", 0, trouble.c_str());
}
void level_gone()
{
	undying = false, sides.clear();
	if (!on()) { lying = false; return; }
	if (role == Guest && in_world) // went away without a word
	{
		if (Actor()) event("leaving", 0, "");
		forget_world();
		the_host = 0;
		line.reset();
		role = Alone;
		event("closed", 0, "");
		return;
	}
	forget_world();
	if (role == Host) for (auto& e : friends) e.second.given = false; // the friends go to the next world too
}

void fall() // a guest: those who died there die here
{
	for (auto i = falling.begin(); i != falling.end();)
	{
		const u16 id = local(i->first);
		auto* who = alive(id);
		if (id != Nobody && !who && Device.dwTimeGlobal - i->second.since < 10000) { ++i; continue; }
		if (id != Nobody)
		{
			if (bodies[id].about.person) husks[id] = Device.dwTimeGlobal;
			bodies.erase(id), ours.erase(i->first);
		}
		if (who) { fallen[i->first] = id; if (who->g_Alive()) kill(*who, known(i->second.by)); }
		i = falling.erase(i);
	}
}

void frame()
{
	if (!on()) return;
	line->poll(listen);
	if (!trouble.empty())
	{
		Msg("! GRE coop: %s", trouble.c_str());
		leave();
		trouble.clear();
		return;
	}
	if (!playing()) return;
	for (auto i = husks.begin(); i != husks.end();)
	{
		if (Device.dwTimeGlobal - i->second < 10000) { ++i; continue; }
		if (auto* e = record(i->first)) let_go(e);
		i = husks.erase(i);
	}
	fly();
	if (role == Host)
	{
		GammaTalk::frame([](const Bytes& piece) { pass_voice(0, 0, piece.data(), piece.size()); });
		give_world();
		tell_friends();
		return;
	}
	if (!in_world && the_host && Device.dwTimeGlobal > 0)
	{
		string_path name;
		xr_strcpy(name, *Level().name());
		in_world = true;
		for (LPCSTR ext : kinds) DeleteFileA(save_path("clair_visit", ext).c_str());
		Out o(Ready);
		About a = tell(*Actor());
		o.put(Actor()->Position());
		put(o, a);
		send(the_host, o, true);
	}
	GammaTalk::frame([](const Bytes& piece) { if (mine != Nobody) send(the_host, Out(Voice).put(mine).raw(piece.data(), piece.size()), false); });
	if (Device.dwTimeGlobal - spoken >= 50) spoken = Device.dwTimeGlobal, tell_host();
	fall();
	static u32 asked = 0;
	if (mine != Nobody && Device.dwTimeGlobal - asked >= 200) asked = Device.dwTimeGlobal, Things::ask();
}

void used(const CGameObject& what, CObject* who)
{
	if (!on() || who != Actor() || !what.lua_game_object() || !what.lua_game_object()->m_door) return;
	const Out o = Out(Use).put(what.ID()); // doors came with the world, their numbers are the same
	if (role == Guest) { if (the_host) send(the_host, o, true); }
	else for (const auto& e : friends) if (e.second.ready) send(e.first, o, true);
}

bool follows(u16 id) { return on() && bodies.count(id); }

bool drive(CCustomMonster& who)
{
	if (!on()) return false;
	const auto it = bodies.find(who.ID());
	if (it == bodies.end() || !who.g_Alive()) return false;
	Follower& f = it->second;
	who.CEntityAlive::UpdateCL();
	if (!f.poses.empty())
	{
		// a little behind, so that there are always two poses to go between
		const u32 behind = u32(clampr(f.step * 1.6f, 60.f, 700.f)), time = Device.dwTimeGlobal - behind;
		size_t i = f.poses.size() - 1;
		while (i > 0 && f.poses[i].when > time) --i;
		const Pose& a = f.poses[i];
		const Pose& b = f.poses[_min(i + 1, f.poses.size() - 1)];
		const float t = b.when > a.when ? clampr(float(time) - float(a.when), 0.f, float(b.when - a.when)) / float(b.when - a.when) : 0.f;
		Fvector place;
		place.lerp(a.place, b.place, a.place.distance_to_sqr(b.place) > 400.f ? 1.f : t);
		Fmatrix m;
		m.setHPB(mix(a.h, b.h, t), mix(a.p, b.p, t), mix(a.b, b.b, t));
		m.c = place;
		who.XFORM().set(m);
		who.character_physics_support()->movement()->SetPosition(place);
		who.movement().m_body.current.yaw = who.movement().m_body.target.yaw = -mix(a.h, b.h, t);
		if (auto* s = smart_cast<CAI_Stalker*>(&who))
		{
			s->movement().m_head.current.yaw = s->movement().m_head.target.yaw = -mix(a.look, b.look, t);
			s->movement().m_head.current.pitch = s->movement().m_head.target.pitch = mix(a.tilt, b.tilt, t);
		}
		if (f.slow != a.when) f.slow = a.when, act(who, a);
		while (i > 1) f.poses.erase(f.poses.begin()), --i;
	}
	if (auto* steps = smart_cast<CStepManager*>(&who)) steps->update(false);
	who.character_physics_support()->in_UpdateCL();
	return true;
}
bool rest(CCustomMonster& who, u32 dt)
{
	if (!on()) return false;
	const auto it = bodies.find(who.ID());
	if (it == bodies.end() || !who.g_Alive()) return false;
	Follower& f = it->second;
	who.CGameObject::shedule_Update(dt);
	if (!f.poses.empty()) who.SetfHealth(_max(.01f, f.poses.back().health / 255.f));
	CCustomMonster::net_update n;
	n.dwTimeStamp = Level().timeServer();
	n.o_model = who.movement().m_body.current.yaw;
	n.p_pos = who.Position();
	n.fHealth = who.GetfHealth();
	who.NET.clear(), who.NET.push_back(n);
	hold(who, f);
	if (auto* owner = smart_cast<CInventoryOwner*>(&who)) owner->UpdateInventoryOwner(dt);
	who.character_physics_support()->in_shedule_Update(dt);
	return true;
}
bool tends(CSE_ALifeDynamicObject* o)
{
	if (!guest()) return false;
	if (smart_cast<CSE_ALifeOnlineOfflineGroup*>(o)) return true;
	auto* c = smart_cast<CSE_ALifeCreatureAbstract*>(o);
	if (!c || !c->g_Alive() || smart_cast<CSE_ALifeCreatureActor*>(o)) return false; // the dead lie where they are for everybody
	if (o->m_bOnline && !bodies.count(o->ID)) const_cast<CALifeSimulator&>(life()).switch_offline(o);
	return true;
}
float away(const Fvector& place)
{
	const auto* me = life().graph().actor();
	float best = me->o_Position.distance_to(place);
	if (role == Host)
		for (const auto& e : friends)
			if (e.second.body != Nobody)
				if (const auto* o = record(e.second.body)) best = _min(best, o->o_Position.distance_to(place));
	return best;
}
bool hit(CEntityAlive& who, const SHit& h)
{
	if (!on() || !who.g_Alive()) return false;
	const u16 id = who.ID(), by = h.whoID;
	if (role == Host)
	{
		u32 peer = 0;
		if (!owner(id, peer)) return false;
		if (by == 0 && !rivals(id, by)) return true;
		Out o(Hurt);
		put_hit(o, id, h, by == 0 || alive(by) ? by : u16(Nobody));
		send(peer, o, true);
		return true;
	}
	if (!bodies.count(id)) return false;
	if (by != 0) return true; // what the others do is counted there
	const u16 theirs = remote(id);
	if (theirs == Nobody || mine == Nobody || (bodies[id].about.person && !rivals(id, 0))) return true;
	Out o(Hurt);
	put_hit(o, theirs, h, mine);
	send(the_host, o, true);
	return true;
}
void fired(CWeapon& gun, const Fvector& from, const Fvector& dir)
{
	if (!on() || !gun.H_Parent()) return;
	const u16 id = gun.H_Parent()->ID();
	if (bodies.count(id)) return;
	Out o(Shot);
	o.put(remote(id)).put(from).put(dir);
	if (role == Guest) { if (id == 0 && the_host) send(the_host, o, true); return; }
	for (const auto& e : friends) if (e.second.ready && (e.second.sent.count(id) || id == 0)) send(e.first, o, true);
}
void thrown(CMissile& what, const Fmatrix& from, const Fvector& speed, const Fvector& turn)
{
	if (!on() || !playing() || echoes.count(what.ID())) return;
	const u32 now = Device.dwTimeGlobal, end = what.destroy_time();
	CObject* root = what.H_Root();
	const u16 by = root ? root->ID() : 0;
	if (bodies.count(by)) return;
	Out o(Throw);
	o.text(*what.cNameSect()).put(remote(by)).put(from.i).put(from.j).put(from.k).put(from.c).put(speed).put(turn).put(u32(end == u32(-1) || end < now ? 3000 : end - now));
	what.m_told = u32(::Random.randI(1, 0x7fffffff));
	o.put(what.m_told);
	share(0, from.c, o);
}
bool blast(CExplosive& what, const Fvector& at, const Fvector& up)
{
	if (!on() || !playing()) return false;
	CGameObject* o = what.cast_game_object();
	if (echoes.erase(o->ID())) return true;
	auto* m = smart_cast<CMissile*>(o);
	share(0, at, Out(Boom).text(*o->cNameSect()).put(o->ID()).put(at).put(up).put(m ? m->m_told : u32(0)));
	return false;
}
void died(CEntityAlive& who, u16 killer)
{
	if (!on()) return;
	const u16 id = who.ID();
	if (role == Guest) { if (id == 0 && the_host) send(the_host, Out(Died).put(mine).put(remote(killer)), true); return; }
	bodies.erase(id);
	for (auto& e : friends) if (e.second.ready && e.second.told.erase(id)) e.second.sent.erase(id), send(e.first, Out(Died).put(id).put(killer), true);
}

bool down() { return lying && (on() || undying); }
bool mates(u16 a, u16 b) { return !sides.empty() && a != b && !foes && side_of(a) && side_of(a) == side_of(b); }
bool fell(u16 killer)
{
	if (!(on() || undying) || !playing()) return false;
	CActor* me = Actor();
	me->SetfHealth(.05f);
	if (lying) return true;
	lying = true;
	me->conditions().ClearWounds();
	if (role == Guest) { if (the_host) send(the_host, Out(Died).put(mine).put(remote(killer)), true); }
	else for (auto& e : friends) if (e.second.ready && e.second.told.erase(0)) e.second.sent.erase(0), send(e.first, Out(Died).put(u16(0)).put(killer), true);
	event("fell", killer, my_name.c_str());
	return true;
}

bool visitor(bool keep)
{
	if (role != Guest) return false;
	if (keep) event("keep", 0, "");
	return true;
}

// --- for scripts
namespace
{
u16 net(u16 p) { return u16(p >> 8 | p << 8); }
void wide(LPCSTR ip, int port) // how the router is seen from outside
{
	u32 b[4];
	if (sscanf(ip, "%u.%u.%u.%u", b, b + 1, b + 2, b + 3) != 4) return;
	invitation.wide.ip = b[0] | b[1] << 8 | b[2] << 16 | b[3] << 24;
	invitation.wide.port = net(u16(port));
}
void ask_router(LPCSTR description) { if (role == Host) GammaRouter::open(line->port(), description); }
LPCSTR router_says() // the address goes to the invitation at once
{
	const auto a = GammaRouter::answer();
	if (a.state == GammaRouter::State::Open) wide(a.ip.c_str(), a.port);
	static const char* const names[] = {"", "asking", "open", "none", "refused", "behind"};
	return names[int(a.state)];
}
void copy(LPCSTR text) { os_clipboard::copy_to_clipboard(text); }
LPCSTR paste()
{
	static string1024 text;
	text[0] = 0;
	os_clipboard::paste_from_clipboard(text, sizeof(text));
	return text;
}
void set_side(int id, int n) { if (n) sides[u16(id)] = u8(n); else sides.erase(u16(id)); }
void match(bool v) { undying = v, sides.clear(); if (!v && !on()) lying = false; }
void rise() // where the script has put the player
{
	if (!lying) return;
	lying = false, told_me = About();
	if (role == Guest) mine = Nobody, in_world = false; // comes in again
}
bool open(int port, int most, bool hurting, LPCSTR name)
{
	leave();
	trouble.clear();
	line.reset(new GammaLink::Line());
	invitation = GammaLink::Invite();
	invitation.key = GammaLink::fresh_key();
	if (!line->host(u16(port), invitation.key, u32(clampr(most, 1, 29)))) if (!line->host(0, invitation.key, u32(clampr(most, 1, 29)))) { line.reset(); return false; }
	invitation.home = GammaLink::home_address();
	invitation.home.port = net(line->port());
	connect_things();
	foes = hurting, my_name = name && *name ? name : "friend";
	role = Host;
	Msg("* GRE coop: open for friends, port %u, friendly fire %s", line->port(), foes ? "on" : "off");
	return true;
}
bool join(LPCSTR text, LPCSTR name)
{
	GammaLink::Invite to;
	if (!to.read(text)) return false;
	leave();
	trouble.clear();
	line.reset(new GammaLink::Line());
	if (!line->join(to)) { line.reset(); return false; }
	forget_world();
	my_name = name && *name ? name : "friend";
	connect_things();
	the_host = 0, role = Guest;
	Msg("* GRE coop: going to a friend");
	return true;
}
LPCSTR invite_text() { static std::string text; text = role == Host ? invitation.text() : std::string(); return text.c_str(); }
int state() { return int(role); }
bool friendly_fire(bool v)
{
	foes = v;
	for (auto& e : friends) if (e.second.ready) send(e.first, Out(You).put(e.second.body).put(u8(foes)), true);
	return foes;
}
void say(int to, LPCSTR name, LPCSTR text)
{
	if (!on()) return;
	Out o(Words);
	o.text(name).raw(text, xr_strlen(text));
	if (role == Guest) send(the_host, o, true);
	else for (const auto& e : friends) if ((!to || u32(to) == e.first) && e.second.settled) send(e.first, o, true);
}
void people(luabind::functor<void> f) // number of the line, name, body here, ms on the way, in the world
{
	for (const auto& e : friends) f(int(e.first), e.second.name.c_str(), int(e.second.body), int(line->ping(e.first)), e.second.ready);
}
void persons(luabind::functor<void> f) // the bodies of all other players
{
	for (const auto& e : bodies) if (e.second.about.person) f(int(e.first), e.second.about.name.c_str());
}
int here(int theirs) { return int(role == Guest ? Things::here(u16(theirs)) : known(u16(theirs))); }
int there(int id) { return int(role == Guest ? Things::there(u16(id)) : remote(u16(id))); }
bool follower(int id) { return follows(u16(id)); }
void microphones(luabind::functor<void> f)
{
	xr_vector<xr_string> names;
	GammaVoice::microphones(names);
	for (const auto& n : names) f(n.c_str());
}
void talk(bool on) { GammaTalk::hold(on); }
void mute(int body, bool on) { GammaTalk::mute(u16(body), on); }
float loud(int body) { return GammaTalk::loud(body < 0 ? u16(0xffff) : u16(body)); }
int ping() { return line && the_host ? int(line->ping(the_host)) : 0; }
}
void register_script(lua_State* L)
{
	using namespace luabind;
	module(L, "clair_net")
	[
		def("open", open), def("join", join), def("leave", leave), def("invite", invite_text), def("state", state),
		def("friendly_fire", friendly_fire), def("say", say), def("people", people), def("persons", persons), def("here", here),
		def("there", there), def("follower", follower), def("ping", ping), def("copy", copy), def("paste", paste), def("rise", rise), def("down", down), def("match", match), def("side", set_side), def("talk", talk), def("mute", mute), def("loud", loud), def("microphones", microphones), def("wide", wide), def("ask_router", ask_router), def("router", router_says)
	];
}
}
