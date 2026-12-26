#include "stdafx.h"
#include "GammaSquad.h"
#include "agent_manager.h"
#include "agent_member_manager.h"
#include "agent_enemy_manager.h"
#include "ai/stalker/ai_stalker.h"
#include "sound_player.h"
#include "ai/stalker/ai_stalker_space.h"

int GammaSquad::enabled = 1;

const u32 Rest = 700, RolesFor = 9000, Forgets = 20000;
const float Around = 1.2f; // radians, how far to the side of the enemies a flanker wants to be

static float strength(const CEntityAlive& who)
{
	const float health = clampr(who.conditions().GetHealth(), 0.f, 1.f);
	if (const CAI_Stalker* man = smart_cast<const CAI_Stalker*>(&who))
		return (.4f + .6f * health) * (GammaRanks::enabled ? .8f + .06f * float(GammaRanks::rank(*man)) : 1.f);
	return who.human_being() ? .4f + .6f * health : clampr(who.Radius(), .4f, 4.f) * (.4f + .6f * health);
}

// The best of them leads. When the leader falls the squad loses heart for a while, then the next one takes over
void GammaSquad::lead(const xr_vector<CAI_Stalker*>& own)
{
	const u32 now = Device.dwTimeGlobal;
	for (CAI_Stalker* who : own) if (who->ID() == leader) return;
	if (now < shaken) return;
	CAI_Stalker* best = nullptr;
	for (CAI_Stalker* who : own)
		if (!best || GammaRanks::rank(*who) > GammaRanks::rank(*best)) best = who;
	if (!best || best->ID() == leader) return;
	if (enabled > 1) Msg("GRE squad: %s leads, rank %d, %u men", *best->cName(), GammaRanks::rank(*best), own.size());
	leader = best->ID();
}

void GammaSquad::lost(const CAI_Stalker& who)
{
	const u32 now = Device.dwTimeGlobal;
	if (graves.size() > 7) graves.erase(graves.begin());
	graves.push_back({who.Position(), now});
	if (who.ID() != leader) return;
	sure = clampr(sure - .1f - GammaRanks::of(who).lead, 0.f, 1.f);
	shaken = now + 8000;
	leader = u16(-1);
}

bool GammaSquad::holds(u16 id) const
{
	return std::find(holders.begin(), holders.end(), id) != holders.end();
}

bool GammaSquad::covers(const CAI_Stalker& who) const
{
	const u32 now = Device.dwTimeGlobal;
	if (now - at > Forgets) return false;
	return holds(who.ID()) || mover != u16(-1) && mover != who.ID() && now - moves < 6000;
}

bool GammaSquad::may_move(const CAI_Stalker& who)
{
	const u32 now = Device.dwTimeGlobal;
	if (mover != u16(-1) && mover != who.ID() && now - moves < 5000) return false;
	mover = who.ID();
	moves = now;
	return true;
}

void GammaSquad::update(CAgentManager& manager)
{
	if (!enabled) { ready = false; return; }
	const u32 now = Device.dwTimeGlobal;
	if (now - at < Rest) return;
	if (now - at > Forgets) { most = 0; sure = .5f; flankers.clear(); graves.clear(); roles = 0; leader = mover = u16(-1); shaken = 0; }
	at = now;
	ready = false;

	static xr_vector<CAI_Stalker*> own;
	own.clear();
	Fvector middle = {0, 0, 0};
	float ours = 0, theirs = 0;
	for (CMemberOrder* order : manager.member().combat_members())
	{
		CAI_Stalker& who = order->object();
		if (!who.g_Alive() || who.wounded()) continue;
		own.push_back(&who);
		middle.add(who.Position());
		ours += strength(who);
	}
	GammaRanks::fighting(own.size());
	u32 known = 0;
	enemy.set(0, 0, 0);
	for (const CMemberEnemy& foe : manager.enemy().enemies())
	{
		if (!foe.m_object || !foe.m_object->g_Alive()) continue;
		enemy.add(foe.m_enemy_position);
		theirs += strength(*foe.m_object);
		++known;
	}
	holders.clear();
	if (own.empty() || !known) { flankers.clear(); return; }
	most = _max(most, u32(own.size()));
	lead(own);
	const GammaRanks::Skill* head = nullptr;
	for (CAI_Stalker* who : own) if (who->ID() == leader && own.size() > 1) head = &GammaRanks::of(*who);

	const float spirit = .5f + .5f * float(own.size()) / float(most);
	sure += (clampr(1.2f * ours / (ours + theirs) * spirit + (head ? head->lead : 0.f), 0.f, 1.f) - sure) * .25f;
	for (CAI_Stalker* who : own)
		if (sure < GammaRanks::of(*who).nerve * (1.f - .6f * GammaRanks::character(*who, GammaRanks::Brave)) && GammaRanks::fine(*who, 2)) GammaRanks::lose_nerve(*who);
	if (own.size() < 3) { flankers.clear(); return; }
	middle.div(float(own.size()));
	enemy.div(float(known));
	axis.sub(enemy, middle);
	axis.y = 0;
	if (axis.magnitude() < 6.f) return; // hand to hand, there is no front
	axis.normalize();

	// the front goes through the middle of the squad and moves with its confidence
	static xr_vector<float> ahead;
	ahead.clear();
	for (CAI_Stalker* who : own) ahead.push_back(axis.dotproduct(Fvector().sub(who->Position(), enemy)));
	std::nth_element(ahead.begin(), ahead.begin() + ahead.size() / 2, ahead.end());
	front = ahead[ahead.size() / 2] + (sure - .4f) * 25.f;
	front = _min(front, -6.f);

	// a squad led by somebody who knows how falls back by halves, one shoots while the other goes
	if (sure < .35f && own.size() > 3 && head && head->care > 1.1f)
	{
		static xr_vector<u16> order;
		order.clear();
		for (CAI_Stalker* who : own) order.push_back(who->ID());
		std::sort(order.begin(), order.end());
		const u32 turn = now / 6000 & 1;
		for (u32 i = turn; i < order.size(); i += 2) holders.push_back(order[i]);
		if (now / 6000 != (now - Rest) / 6000)
			for (CAI_Stalker* who : own) if (!holds(who->ID())) { who->sound().play(StalkerSpace::eStalkerSoundNeedBackup, 0, 0, 10000, 6000); break; }
	}

	// those who already stand at the sides go around, both sides in turn
	if (sure < .35f) flankers.clear();
	else if (!roles || now - roles > RolesFor || flankers.empty())
	{
		roles = now;
		flankers.clear();
		const Fvector across = {axis.z, 0, -axis.x};
		std::sort(own.begin(), own.end(), [&](const CAI_Stalker* a, const CAI_Stalker* b)
		{
			return across.dotproduct(a->Position()) < across.dotproduct(b->Position());
		});
		const u32 all = own.size();
		// the able ones go around, a good leader sends anybody
		if (!head || head->lead < .2f)
			own.erase(std::remove_if(own.begin(), own.end(), [](CAI_Stalker* who) { return GammaRanks::of(*who).flank < .5f; }), own.end());
		const u32 count = _min(u32(own.size()), all < 4 ? 0u : clampr(all / 4, 1u, 6u));
		for (u32 i = 0; i < count; ++i)
			flankers.push_back(i & 1 ? Flanker{own[i / 2]->ID(), -1.f} : Flanker{own[own.size() - 1 - i / 2]->ID(), 1.f});
	}
	ready = true;

	static u32 said = 0;
	if (enabled > 1 && now - said > 2000)
	{
		said = now;
		float turned = 0;
		for (const Flanker& f : flankers)
			for (CAI_Stalker* who : own)
				if (who->ID() == f.id)
				{
					Fvector to = Fvector().sub(who->Position(), enemy);
					turned += atan2f(axis.z * to.x - axis.x * to.z, -axis.dotproduct(to)) * f.side;
				}
		Msg("GRE squad: %u against %u, sure %.2f, front %.0f m, %u go around, turned %.0f degrees", own.size(), known, sure, -front, flankers.size(),
		    flankers.empty() ? 0.f : rad2deg(turned / flankers.size()));
	}
}

float GammaSquad::price(const CAI_Stalker& who, const Fvector& place) const
{
	if (!ready || Device.dwTimeGlobal - at > Forgets) return 0;
	const GammaRanks::Skill& skill = GammaRanks::of(who);
	if (skill.care > 1.1f) // does not go where a comrade fell
		for (const Spot& spot : graves)
			if (Device.dwTimeGlobal - spot.time < 60000 && spot.place.distance_to_sqr(place) < _sqr(5.f)) return 1.5f;
	if (holds(who.ID())) return 0;
	const Fvector to = Fvector().sub(place, enemy);
	for (const Flanker& f : flankers)
		if (f.id == who.ID())
		{
			const float angle = atan2f(axis.z * to.x - axis.x * to.z, -axis.dotproduct(to)) * f.side;
			return clampr(_abs(angle - Around) / Around, 0.f, 1.f);
		}
	return clampr((axis.dotproduct(to) - front) / 12.f, 0.f, 1.f) * skill.care;
}
