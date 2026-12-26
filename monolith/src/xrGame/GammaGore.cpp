#include "stdafx.h"
#include "GammaGore.h"
#include "entity_alive.h"
#include "PhysicsSkeletonObject.h"
#include "Hit.h"
#include "Level.h"
#include "Actor.h"
#include "ParticlesObject.h"
#include "ai_object_location.h"
#include "ai/stalker/ai_stalker.h"
#include "ai_space.h"
#include "script_engine.h"
#include "CustomZone.h"
#include "../Include/xrRender/KinematicsAnimated.h"
#include "GammaRanks.h"
#include "inventory.h"
#include "inventory_item.h"
#include "xrServer_Objects_ALife.h"
#include "script_game_object.h"
#include "../xrPhysics/PhysicsShell.h"
#include "../Include/xrRender/Kinematics.h"
#include "../xrCore/GammaTables.h"
#include <map>

namespace GammaGore
{
int enabled = 1;

struct Joint { shared_str name; float strong = 1; };
static struct
{
	bool on = false, living = true;
	float kind[ALife::eHitTypeMax];
	xr_vector<Joint> joints;
	std::map<shared_str, float> tough; // by kinds of creatures
	xr_vector<shared_str> blood;
	float anomaly = 1.5f, life = 90, push = 1, explosion = .6f, limit = 24, marks = .5f, bleed = .06f;
} rules;

struct Wound { std::map<u16, float> harm; u32 at = 0; u16 joint = BI_NONE; Fvector dir = {0, 0, 0}; float force = 0; bool blast = false; };
static std::map<u16, Wound> wounds;
struct Piece { u16 root; u64 bones; Fvector push; float force; };
static std::map<std::string, Piece> coming;
static xr_vector<u16> lying;

static void load()
{
	static u32 seen = u32(-1);
	if (!GammaTables::again(seen)) return;
	rules = {};
	for (float& k : rules.kind) k = 0;
	GammaTables::File file("gore");
	if (!file) return;
	auto& ini = *file.ini;
	auto number = [&](LPCSTR key, float& to, float low, float high) { if (ini.line_exist("rules", key)) to = clampr(ini.r_float("rules", key), low, high); };
	if (!ini.section_exist("rules")) return;
	rules.on = ini.line_exist("rules", "on") && ini.r_bool("rules", "on");
	rules.living = ini.line_exist("rules", "living") && ini.r_bool("rules", "living");
	number("life", rules.life, 5.f, 3600.f); number("push", rules.push, 0.f, 10.f); number("explosion", rules.explosion, 0.f, 50.f);
	number("pieces", rules.limit, 0.f, 200.f); number("marks", rules.marks, 0.f, 3.f); number("bleed", rules.bleed, 0.f, 1.f);
	if (ini.line_exist("rules", "blood"))
	{
		string256 one;
		LPCSTR all = ini.r_string("rules", "blood");
		for (int i = 0, n = _GetItemCount(all); i < n; ++i) rules.blood.push_back(_GetItem(all, i, one));
	}
	static const struct { LPCSTR name; ALife::EHitType type; } kinds[] = {
		{"bullet", ALife::eHitTypeFireWound}, {"explosion", ALife::eHitTypeExplosion}, {"claws", ALife::eHitTypeWound}, {"knife", ALife::eHitTypeWound_2},
		{"strike", ALife::eHitTypeStrike}, {"electricity", ALife::eHitTypeShock}, {"fire", ALife::eHitTypeBurn},
		{"acid", ALife::eHitTypeChemicalBurn}};
	for (const auto& k : kinds)
		if (ini.section_exist("hits") && ini.line_exist("hits", k.name)) rules.kind[k.type] = clampr(ini.r_float("hits", k.name), 0.f, 50.f);
	if (ini.section_exist("hits") && ini.line_exist("hits", "anomaly")) rules.anomaly = clampr(ini.r_float("hits", "anomaly"), 0.f, 50.f);
	if (ini.section_exist("joints"))
		for (const auto& item : ini.r_section("joints").Data)
			if (const float strong = float(atof(*item.second)); strong > 0) rules.joints.push_back({item.first, strong});
	if (ini.section_exist("tough"))
		for (const auto& item : ini.r_section("tough").Data) rules.tough[item.first] = _max(.05f, float(atof(*item.second)));
}

static IKinematics* skeleton(CGameObject& who) { return who.Visual() ? who.Visual()->dcast_PKinematics() : nullptr; }

static u64 below(IKinematics& k, u16 bone)
{
	if (bone >= 64) return 0;
	u64 all = u64(1) << bone;
	for (const auto* child : k.LL_GetData(bone).children) all |= below(k, child->GetSelfID());
	return all;
}

// The joint of the table that the bone hangs on
static const Joint* joint_of(IKinematics& k, u16 bone, u16& at)
{
	for (at = bone; at != BI_NONE && at < k.LL_BoneCount(); at = k.LL_GetData(at).GetParentID())
		for (const Joint& j : rules.joints)
			if (!xr_strcmp(j.name, k.LL_GetData(at).name)) return &j;
	return nullptr;
}

static float tough(CEntityAlive& who)
{
	LPCSTR kind = who.human_being() ? "human" : pSettings->line_exist(who.cNameSect(), "species") ? pSettings->r_string(who.cNameSect(), "species") : "";
	const auto it = rules.tough.find(shared_str(kind));
	return it == rules.tough.end() ? 1.f : it->second;
}

static void blood(CEntityAlive& who, const Fvector& place, const Fvector& dir)
{
	Fmatrix at;
	at.identity();
	at.k.set(dir);
	if (at.k.magnitude() < EPS) at.k.set(0, 1, 0);
	at.k.normalize();
	Fvector::generate_orthonormal_basis(at.k, at.j, at.i);
	at.c = place;
	for (const shared_str& name : rules.blood)
		if (auto* effect = CParticlesObject::Create(name.c_str(), TRUE))
		{
			effect->UpdateParent(at, Fvector().set(0, 0, 0));
			effect->Play(false);
		}
	for (int i = 0; i < 5; ++i)
	{
		Fvector way = {::Random.randF(-1.f, 1.f), ::Random.randF(-1.2f, .2f), ::Random.randF(-1.f, 1.f)};
		way.add(dir).normalize_safe();
		who.PlaceBloodSpot(way, place, rules.marks * ::Random.randF(.5f, 1.2f));
	}
}

static bool tear(CEntityAlive& who, u16 bone, const Fvector& dir, float force)
{
	IKinematics* k = skeleton(who);
	if (!k || bone >= 64 || k->LL_BoneCount() > 64 || !k->LL_GetBoneVisible(bone) || bone == k->LL_GetBoneRoot()) return false;
	const u16 up = k->LL_GetData(bone).GetParentID();
	if (up == BI_NONE) return false;
	k->CalculateBones(TRUE);
	const u64 lost = below(*k, bone) & k->LL_GetBonesVisible();
	Fmatrix parent;
	parent.mul_43(who.XFORM(), k->LL_GetTransform(up));
	Fvector joint;
	who.XFORM().transform_tiny(joint, k->LL_GetTransform(bone).c);
	// near the ground the piece starts a bit higher, or it would be born inside the ground
	float reach = 0, lift = 0;
	for (u16 i = 0; i < k->LL_BoneCount(); ++i)
		if (lost & (u64(1) << i)) reach = _max(reach, k->LL_GetTransform(i).c.distance_to(k->LL_GetTransform(bone).c));
	collide::rq_result under;
	if (Level().ObjectSpace.RayPick(Fvector(joint).add(Fvector().set(0, .6f, 0)), Fvector().set(0, -1, 0), 2.f, collide::rqtStatic, under, &who))
		lift = _max(0.f, .75f + .7f * reach - under.range);

	k->LL_CloseCuts(true);
	k->LL_SetBoneVisible(bone, FALSE, TRUE);
	k->CalculateBones_Invalidate();
	k->CalculateBones(TRUE);
	if (who.PPhysicsShell()) who.PPhysicsShell()->KeepBones(k->LL_GetBonesVisible());
	blood(who, joint, dir);
	if (enabled > 1) Msg("GRE gore: %s lost %s, %s", *who.cName(), *k->LL_GetData(bone).name, who.g_Alive() ? "alive" : "dead");

	// the oldest pieces make room
	while (!lying.empty() && lying.size() >= u32(rules.limit))
	{
		if (auto* old = smart_cast<CPhysicsSkeletonObject*>(Level().Objects.net_Find(lying.front()))) old->SetAutoRemove(0);
		lying.erase(lying.begin());
	}
	if (rules.limit < 1 || !pSettings->section_exist("ph_skeleton_object")) return true;
	CSE_Abstract* e = Level().spawn_item("ph_skeleton_object", Fvector(parent.c).add(Fvector().set(0, lift, 0)), who.ai_location().level_vertex_id(), 0xffff, true);
	if (auto* object = smart_cast<CSE_ALifePHSkeletonObject*>(e))
	{
		static u32 number = 0;
		string64 name;
		xr_sprintf(name, "clair_piece_%u", ++number);
		e->set_name_replace(name);
		parent.getHPB(e->o_Angle);
		object->set_visual(*who.cNameVisual());
		Piece& piece = coming[name];
		piece.root = bone;
		piece.bones = lost;
		piece.push = dir;
		piece.force = clampr(force, .2f, 3.f) * rules.push;
		NET_Packet packet;
		e->Spawn_Write(packet, TRUE);
		Level().Send(packet, net_flags(TRUE));
	}
	F_entity_Destroy(e);
	return true;
}

// People of stories stay whole while they live
static bool needed(CEntityAlive& who)
{
	if (who.story_id() != INVALID_STORY_ID) return true;
	lua_State* L = ai().script_engine().lua();
	lua_getglobal(L, "get_object_story_id");
	bool story = false;
	if (lua_isfunction(L, -1))
	{
		lua_pushnumber(L, who.ID());
		story = lua_pcall(L, 1, 1, 0) == 0 && lua_type(L, -1) != LUA_TNIL;
	}
	lua_pop(L, 1);
	return story;
}

// What the loss does to somebody who still lives
static void suffer(CEntityAlive& who, LPCSTR name)
{
	const bool arm = strstr(name, "arm") || strstr(name, "hand");
	if (strstr(name, "head") || strstr(name, "neck")) { who.conditions().SetHealth(0.f); return; }
	who.conditions().ChangeBleeding(rules.bleed);
	if (CAI_Stalker* man = smart_cast<CAI_Stalker*>(&who))
	{
		if (arm)
		{
			man->mind.broken = man->mind.calm = u32(-1); // nothing to fight with, only to run
			if (PIItem item = man->inventory().ActiveItem()) item->SetDropManual(TRUE);
		}
		else who.conditions().SetHealth(_min(who.conditions().GetHealth(), .08f)); // falls, may still be saved
	}
	else if (!arm || strstr(name, "upperarm")) who.maimed = true;
}

void hit(CEntityAlive& who, const SHit& h, bool killing)
{
	if (!enabled) return;
	load();
	if (!rules.on || who.ID() == 0 || smart_cast<CActor*>(&who)) return;
	IKinematics* k = skeleton(who);
	if (!k || who.use_simplified_visual()) return;
	const u32 now = Device.dwTimeGlobal;
	Wound& w = wounds[who.ID()];
	if (!killing)
	{
		if (h.type() >= ALife::eHitTypeMax || rules.kind[h.type()] <= 0 || h.bone() == BI_NONE) return;
		// small wounds of a living one do not add up for long: a shot of a shotgun does, a minute of pistol shots does not
		if (now - w.at > 400) { if (who.g_Alive()) w.harm.clear(); w.blast = false; }
		w.at = now;
		w.dir = h.direction();
		u16 at;
		const Joint* j = joint_of(*k, h.bone(), at);
		if (h.type() == ALife::eHitTypeExplosion) w.blast = true;
		const float force = h.damage() * rules.kind[h.type()] * (smart_cast<const CCustomZone*>(h.initiator()) ? rules.anomaly : 1.f);
		if (enabled > 1) Msg("GRE gore: %s hit %.2f kind %d bone %s joint %s has %.2f of %.2f", *who.cName(), h.damage(), int(h.type()), *k->LL_GetData(h.bone()).name, j ? *j->name : "-", j ? w.harm[at] + force / j->strong : 0.f, tough(who));
		w.force = force;
		if (w.blast && force > rules.explosion) // the wave reaches every limb, not only the nearest bone
			for (const Joint& other : rules.joints)
				if (const u16 id = k->LL_BoneID(other.name); id != BI_NONE) w.harm[id] += force * ::Random.randF(.1f, 1.f) / other.strong;
		if (j) w.harm[at] += force / j->strong;
	}
	if (who.g_Alive() && !killing && !rules.living) return;
	const float need = tough(who);
	int torn = 0;
	for (auto& [bone, harm] : w.harm)
	{
		if (harm < need || torn >= (w.blast ? 4 : 1)) continue;
		harm = 0;
		LPCSTR name = *k->LL_GetData(bone).name;
		const bool alive = who.g_Alive() && !killing;
		if (alive && needed(who)) return;
		if (tear(who, bone, w.dir, w.force))
		{
			++torn;
			if (alive) suffer(who, name);
		}
	}
}

void fell(CEntityAlive& who)
{
	IKinematics* k = skeleton(who);
	if (k && who.PPhysicsShell() && enabled) who.PPhysicsShell()->KeepBones(k->LL_GetBonesVisible());
}

void loaded(CEntityAlive& who)
{
	load();
	IKinematics* k = skeleton(who);
	if (!rules.on || !k || k->LL_BoneCount() > 64) return;
	k->LL_CloseCuts(true);
	for (const Joint& j : rules.joints)
		if (const u16 id = k->LL_BoneID(j.name); id != BI_NONE && !k->LL_GetBoneVisible(id)) who.maimed = true;
}

bool cut(CEntityAlive& who, LPCSTR joint, const Fvector& dir, float force)
{
	if (!enabled) return false;
	load();
	IKinematics* k = skeleton(who);
	const u16 bone = k ? k->LL_BoneID(joint) : BI_NONE;
	if (bone == BI_NONE || !tear(who, bone, dir, force)) return false;
	if (who.g_Alive()) suffer(who, joint);
	return true;
}

void read(CPhysicsSkeletonObject& piece, CSE_Abstract* e)
{
	if (strncmp(*piece.cName(), "clair_piece_", 12)) return;
	if (auto* moving = piece.Visual() ? piece.Visual()->dcast_PKinematicsAnimated() : nullptr) // without a pose all the bones lie in one point
		for (LPCSTR pose : {"death_init", "waunded_1_idle_0", "stand_idle_0"})
			if (const MotionID id = moving->ID_Cycle_Safe(pose); id.valid()) { moving->PlayCycle(id); break; }
	if (IKinematics* k = skeleton(piece)) k->LL_CloseCuts(true);
	const auto it = coming.find(*piece.cName());
	auto* po = smart_cast<CSE_PHSkeleton*>(e);
	if (it == coming.end() || !po) return;
	po->saved_bones.root_bone = it->second.root;
	po->saved_bones.bones_mask = it->second.bones;
}

void born(CPhysicsSkeletonObject& piece)
{
	if (strncmp(*piece.cName(), "clair_piece_", 12)) return;
	lying.push_back(piece.ID());
	piece.SetAutoRemove(u32(rules.life * 1000.f));
	const auto it = coming.find(*piece.cName());
	if (it == coming.end()) return;
	const Piece p = it->second;
	coming.erase(it);
	if (CPhysicsShell* shell = piece.PPhysicsShell())
	{
		shell->SetIgnoreDynamic();
		Fvector way = p.push;
		way.y += .35f;
		way.normalize_safe();
		shell->Enable();
		shell->set_LinearVel(way.mul(3.f * p.force));
		shell->set_AngularVel(Fvector().set(::Random.randF(-6.f, 6.f), ::Random.randF(-6.f, 6.f), ::Random.randF(-6.f, 6.f)));
	}
}

void forget(u16 id) { wounds.erase(id); }
}
