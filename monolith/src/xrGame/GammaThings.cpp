#include "stdafx.h"
#include "GammaThings.h"
#include "Missile.h"
#include "ai_space.h"
#include "alife_simulator.h"
#include "alife_object_registry.h"
#include "level_graph.h"
#include "game_level_cross_table.h"
#include "Level.h"
#include "Actor.h"
#include "Inventory.h"
#include "Weapon.h"
#include "WeaponAmmo.h"
#include "eatable_item.h"
#include "InventoryBox.h"
#include "inventory_item.h"
#include "ai_object_location.h"
#include "UIGameCustom.h"
#include "ui/UIActorMenu.h"
#include "xrServer_Objects_ALife_Items.h"
#include <map>
#include <set>

namespace GammaCoop
{
CSE_ALifeDynamicObject* let_in(CSE_ALifeDynamicObject* e)
{
	auto& sim = const_cast<CALifeSimulator&>(ai().alife());
	const auto* parent = e->ID_Parent == Nobody ? nullptr : ai().alife().objects().object(e->ID_Parent, true);
	if (!parent || !parent->m_bOnline) { sim.register_object(e, true); return e; }
	NET_Packet p;
	p.w_begin(M_SPAWN);
	p.w_stringZ(*e->s_name);
	e->Spawn_Write(p, FALSE);
	sim.server().FreeID(e->ID, 0);
	CSE_Abstract* old = e;
	F_entity_Destroy(old);
	ClientID who;
	who.set(0xffff);
	u16 kind;
	p.r_begin(kind);
	return smart_cast<CSE_ALifeDynamicObject*>(sim.server().Process_spawn(p, who));
}
void let_go(CSE_ALifeDynamicObject* e)
{
	if (!e->m_bOnline) { const_cast<CALifeSimulator&>(ai().alife()).release(e, true); return; }
	NET_Packet p;
	p.w_begin(M_EVENT);
	p.w_u32(Level().timeServer());
	p.w_u16(GE_DESTROY);
	p.w_u16(e->ID);
	Level().Send(p, net_flags(TRUE, TRUE));
}
}
namespace GammaCoop::Things
{
World world = {};
namespace
{
constexpr float ground_far = 60, holder_far = 40; // the host tells of things this near
constexpr float ground_near = 40, holder_near = 25; // a guest is sure to know everything this near
constexpr size_t much = 60; // things in one go

std::map<u32, std::map<u16, u16>> told; // the host: friend -> thing -> where it was
std::map<u16, u16> ours; // a guest: thing of the host -> here
std::map<u16, u16> theirs; // and back
std::map<u16, u32> strange; // a thing here that the host does not know, since when
std::set<u16> pockets, offered; // of the guest; put down and waiting for the word of the host
std::map<u16, u8> uses; // how much is left in a thing that is on its way
std::vector<u16> dropped; // go as soon as no window shows them
std::map<u16, u32> leaving; // already told to go
struct Late { Bytes b; u32 since; };
std::vector<Late> late; // a guest: things whose box is not there yet

CSE_ALifeDynamicObject* record(u16 id) { return id == Nobody ? nullptr : ai().alife().objects().object(id, true); }
CALifeSimulator& life() { return const_cast<CALifeSimulator&>(ai().alife()); }
bool box(const CObject* o) { return !!smart_cast<const CInventoryBox*>(o); }

// Where a thing lies: Nobody is the ground. False: it is in somebody's pockets
bool lies(CObject* o, u16& holder)
{
	holder = Nobody;
	CObject* p = o->H_Parent();
	if (!p) return true;
	if (p->H_Parent()) return false;
	holder = p->ID();
	if (box(p)) return true;
	const auto* who = smart_cast<const CEntityAlive*>(p);
	return who && p->ID() != 0 && !who->g_Alive();
}
template <class F> void each(F f) // things that lie near, boxes first
{
	auto& all = Level().Objects;
	for (int boxes = 1; boxes >= 0; --boxes)
		for (u32 i = 0, n = all.o_count(); i < n; ++i)
		{
			CObject* o = all.o_get_by_iterator(i);
			if (!o || o->getDestroy() || leaving.count(o->ID())) continue;
			auto* item = smart_cast<CInventoryItem*>(o);
			if (boxes ? !box(o) : !item) continue;
			if (auto* m = item ? smart_cast<CMissile*>(o) : nullptr) if (m->m_told || m->destroy_time() != u32(-1)) continue; // flies and will burst
			u16 holder;
			if (lies(o, holder)) f(o, item, holder);
		}
}
const Fvector& spot(CObject* o) { return o->H_Parent() ? o->H_Parent()->Position() : o->Position(); }

void write(Out& o, CObject* what, CInventoryItem* item)
{
	o.text(*what->cNameSect()).put(what->Position());
	float condition = item ? item->GetCondition() : 1;
	u16 count = 0;
	u8 kind = 0, addons = 0, left = 0xff;
	std::string ups;
	if (auto* gun = smart_cast<CWeapon*>(what)) count = u16(gun->GetAmmoElapsed()), kind = gun->GetAmmoType(), addons = gun->GetAddonsState();
	else if (auto* ammo = smart_cast<CWeaponAmmo*>(what)) count = ammo->m_boxCurr;
	else if (auto* food = smart_cast<CEatableItem*>(what)) left = food->GetRemainingUses();
	if (item) for (const auto& u : item->get_upgrades()) ups += (ups.empty() ? "" : ",") + std::string(*u);
	o.put(condition).put(count).put(kind).put(addons).put(left).text(ups.c_str());
}
struct About { std::string section, ups; Fvector place; float condition; u16 count; u8 kind, addons, left; };
bool read(In& r, About& a)
{
	a.section = r.text(), a.place = r.place(), a.condition = r.get<float>(), a.count = r.get<u16>();
	a.kind = r.get<u8>(), a.addons = r.get<u8>(), a.left = r.get<u8>(), a.ups = r.text();
	return r.good && _valid(a.condition) && a.section.size() < 200 && pSettings->section_exist(a.section.c_str());
}
u16 make(const About& a, u16 holder)
{
	LPCSTR section = a.section.c_str();
	CObject* in = holder == Nobody ? nullptr : Level().Objects.net_Find(holder);
	if (holder != Nobody && !in) return Nobody;
	const Fvector place = in ? in->Position() : a.place;
	u32 cell = ai().level_graph().vertex_id(place);
	if (!ai().level_graph().valid_vertex_id(cell)) cell = Actor()->ai_location().level_vertex_id();
	if (!ai().level_graph().valid_vertex_id(cell)) return Nobody;
	auto* e = smart_cast<CSE_ALifeDynamicObject*>(life().spawn_item(section, place, cell, ai().cross_table().vertex(cell).game_vertex_id(), holder, false));
	if (!e) return Nobody;
	auto* item = smart_cast<CSE_ALifeInventoryItem*>(e);
	if (!item && !smart_cast<CSE_ALifeInventoryBox*>(e)) { CSE_Abstract* old = e; life().server().FreeID(e->ID, 0); F_entity_Destroy(old); return Nobody; } // only things may be made by a word from outside
	if (item)
	{
		item->m_fCondition = clampr(a.condition, 0.f, 1.f);
		string256 up;
		for (int i = 0, n = _GetItemCount(a.ups.c_str()); i < n; ++i)
			if (_GetItem(a.ups.c_str(), i, up)[0] && pSettings->section_exist(up)) item->m_upgrades.push_back(up);
	}
	if (auto* gun = smart_cast<CSE_ALifeItemWeapon*>(e)) gun->m_addon_flags.assign(a.addons), gun->a_elapsed = a.count, gun->ammo_type = a.kind;
	else if (auto* ammo = smart_cast<CSE_ALifeItemAmmo*>(e)) { if (a.count) ammo->a_elapsed = a.count; }
	e = let_in(e);
	if (!e) return Nobody;
	if (a.left != 0xff) uses[e->ID] = a.left;
	return e->ID;
}
void drop(u16 id) { if (std::find(dropped.begin(), dropped.end(), id) == dropped.end()) dropped.push_back(id); }
void sweep()
{
	if (!dropped.empty() && !(CurrentGameUI() && CurrentGameUI()->GetActorMenu().GetMenuMode() != mmUndefined))
	{
		for (const u16 id : dropped) if (auto* e = record(id)) leaving[id] = Device.dwTimeGlobal, let_go(e);
		dropped.clear();
	}
	for (auto i = leaving.begin(); i != leaving.end();) if (Device.dwTimeGlobal - i->second > 3000) i = leaving.erase(i); else ++i;
	for (auto i = uses.begin(); i != uses.end();)
	{
		CObject* o = Level().Objects.net_Find(i->first);
		if (o) if (auto* food = smart_cast<CEatableItem*>(o)) food->SetRemainingUses(i->second);
		if (o || !record(i->first)) i = uses.erase(i); else ++i;
	}
}
void bind(u16 host, u16 id) { ours[host] = id, theirs[id] = host, strange.erase(id), offered.erase(id); }
void unbind(u16 host)
{
	const auto i = ours.find(host);
	if (i != ours.end()) theirs.erase(i->second), ours.erase(i);
}
u16 holder_here(u16 host) // Nobody and good: the ground
{
	const auto i = ours.find(host);
	return i != ours.end() ? i->second : world.here(host);
}
u16 holder_there(u16 id)
{
	const auto i = theirs.find(id);
	return i != theirs.end() ? i->second : world.there(id);
}
}
u16 here(u16 host) { return holder_here(host); }
u16 there(u16 id) { return holder_there(id); }

void clear() { told.clear(), ours.clear(), theirs.clear(), strange.clear(), pockets.clear(), offered.clear(), uses.clear(), dropped.clear(), leaving.clear(), late.clear(); }
void forget(u32 peer) { told.erase(peer); }

void tell(u32 peer, const Fvector& near_to)
{
	sweep();
	auto& known = told[peer];
	// what is not where it was
	Out gone(Gone);
	for (auto i = known.begin(); i != known.end();)
	{
		CObject* o = Level().Objects.net_Find(i->first);
		u16 holder;
		const auto* e = record(i->first);
		const bool same = o && !o->getDestroy() ? lies(o, holder) && holder == i->second : e && e->ID_Parent == i->second;
		if (same && std::find(dropped.begin(), dropped.end(), i->first) == dropped.end()) { ++i; continue; }
		gone.put(i->first);
		i = known.erase(i);
	}
	if (gone.b.size() > 1) world.send(peer, gone);
	size_t left = much;
	each([&](CObject* o, CInventoryItem* item, u16 holder)
	{
		if (!left || known.count(o->ID()) || spot(o).distance_to(near_to) > (holder == Nobody ? ground_far : holder_far)) return;
		if (std::find(dropped.begin(), dropped.end(), o->ID()) != dropped.end()) return;
		Out add(Add);
		add.put(o->ID()).put(holder);
		write(add, o, item);
		world.send(peer, add);
		known[o->ID()] = holder, --left;
	});
}

bool add(In r);
void ask()
{
	sweep();
	const u32 now = Device.dwTimeGlobal;
	late.erase(std::remove_if(late.begin(), late.end(), [&](const Late& l) { return add(In{l.b.data(), l.b.size()}) || now - l.since > 15000; }), late.end());
	// taken away from where they lay
	for (auto i = ours.begin(); i != ours.end();)
	{
		const u16 host = i->first, id = i->second;
		++i;
		const auto* e = record(id);
		CObject* o = Level().Objects.net_Find(id);
		u16 holder;
		if (e && (!o || box(o) || lies(o, holder))) continue;
		unbind(host);
		world.send(0, Out(Take).put(host).put(id));
	}
	std::set<u16> seen;
	const Fvector me = Actor()->Position();
	each([&](CObject* o, CInventoryItem* item, u16 holder)
	{
		const u16 id = o->ID();
		if (theirs.count(id) || offered.count(id)) return;
		if (pockets.count(id) || spot(o).distance_to(me) < (holder == Nobody && !box(o) ? ground_near : holder_near)) seen.insert(id);
		else return;
		const auto since = strange.emplace(id, now).first->second;
		const u16 there = holder == Nobody ? u16(Nobody) : holder_there(holder);
		if (pockets.count(id) || (box(o) && now - since > 3000))
		{
			if (holder != Nobody && there == Nobody) return; // the box itself is still on its way
			Out put(Put);
			put.put(id).put(there);
			write(put, o, item);
			world.send(0, put);
			offered.insert(id);
			return;
		}
		// made here by the death of somebody or by a script: the host has its own
		if (!box(o) && now - since > 3000) drop(id);
	});
	for (auto i = strange.begin(); i != strange.end();) if (!seen.count(i->first)) i = strange.erase(i); else ++i;
	for (auto i = pockets.begin(); i != pockets.end();) if (!seen.count(*i) || offered.count(*i)) i = pockets.erase(i); else ++i;
	for (const PIItem it : Actor()->inventory().m_all) pockets.insert(it->object().ID());
}

bool add(In r) // false: there is nowhere to put it yet
{
	const u16 id = r.get<u16>(), holder = r.get<u16>();
	About a;
	if (!read(r, a) || ours.count(id)) return true;
	const u16 in = holder == Nobody ? u16(Nobody) : holder_here(holder);
	if (holder != Nobody && (in == Nobody || !Level().Objects.net_Find(in))) return false;
	// the same one came with the world
	const auto* e = record(id);
	if (e && !theirs.count(id) && a.section == *e->s_name && e->ID_Parent == in) { bind(id, id); return true; }
	const u16 made = make(a, in);
	if (made != Nobody) bind(id, made);
	return true;
}

bool heard(u32 peer, u8 kind, In& r, bool host)
{
	if (host)
	{
		auto& known = told[peer];
		if (kind == Take)
		{
			const u16 id = r.get<u16>(), there = r.get<u16>();
			CObject* o = Level().Objects.net_Find(id);
			u16 holder;
			const bool free = r.good && known.count(id) && o && !o->getDestroy() && !box(o) && smart_cast<CInventoryItem*>(o) && lies(o, holder)
				&& std::find(dropped.begin(), dropped.end(), id) == dropped.end();
			known.erase(id);
			if (free) drop(id); else world.send(peer, Out(Lost).put(there));
			return true;
		}
		if (kind == Put)
		{
			const u16 there = r.get<u16>(), holder = r.get<u16>();
			About a;
			if (!read(r, a)) return true;
			CObject* in = holder == Nobody ? nullptr : Level().Objects.net_Find(holder);
			const auto* who = in ? smart_cast<const CEntityAlive*>(in) : nullptr;
			const u16 id = holder == Nobody || box(in) || (who && !who->g_Alive()) ? make(a, holder) : u16(Nobody);
			if (id != Nobody) known[id] = holder;
			world.send(peer, Out(Given).put(there).put(id));
			return true;
		}
		return false;
	}
	if (kind == Add)
	{
		if (!add(r)) late.push_back({Bytes(r.at, r.at + r.left), Device.dwTimeGlobal});
		return true;
	}
	if (kind == Things::Gone)
	{
		while (r.left)
		{
			const u16 id = r.get<u16>();
			late.erase(std::remove_if(late.begin(), late.end(), [&](const Late& l) { return In{l.b.data(), l.b.size()}.get<u16>() == id; }), late.end());
			const auto i = ours.find(id);
			if (!r.good || i == ours.end()) continue;
			const u16 here = i->second;
			unbind(id);
			drop(here);
		}
		return true;
	}
	if (kind == Given)
	{
		const u16 here = r.get<u16>(), id = r.get<u16>();
		offered.erase(here);
		if (r.good && id != Nobody) bind(id, here);
		return true;
	}
	if (kind == Lost) { const u16 here = r.get<u16>(); if (r.good && here) drop(here); return true; } // somebody was faster
	return false;
}
}
