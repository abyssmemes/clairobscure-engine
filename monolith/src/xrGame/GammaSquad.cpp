#include "stdafx.h"
#include "GammaSquad.h"
#include "agent_manager.h"
#include "agent_member_manager.h"
#include "agent_enemy_manager.h"
#include "ai/stalker/ai_stalker.h"

int GammaSquad::enabled = 1;

const u32 Rest = 700, RolesFor = 9000, Forgets = 20000;
const float Around = 1.2f; // radians, how far to the side of the enemies a flanker wants to be

static float strength(const CEntityAlive& who)
{
	const float health = clampr(who.conditions().GetHealth(), 0.f, 1.f);
	return who.human_being() ? .4f + .6f * health : clampr(who.Radius(), .4f, 4.f) * (.4f + .6f * health);
}

void GammaSquad::update(CAgentManager& manager)
{
	if (!enabled) { ready = false; return; }
	const u32 now = Device.dwTimeGlobal;
	if (now - at < Rest) return;
	if (now - at > Forgets) { most = 0; sure = .5f; flankers.clear(); roles = 0; }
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
	u32 known = 0;
	enemy.set(0, 0, 0);
	for (const CMemberEnemy& foe : manager.enemy().enemies())
	{
		if (!foe.m_object || !foe.m_object->g_Alive()) continue;
		enemy.add(foe.m_enemy_position);
		theirs += strength(*foe.m_object);
		++known;
	}
	if (own.size() < 3 || !known) { flankers.clear(); return; }
	middle.div(float(own.size()));
	enemy.div(float(known));
	axis.sub(enemy, middle);
	axis.y = 0;
	if (axis.magnitude() < 6.f) return; // hand to hand, there is no front
	axis.normalize();
	most = _max(most, u32(own.size()));

	const float spirit = .5f + .5f * float(own.size()) / float(most);
	sure += (clampr(1.2f * ours / (ours + theirs) * spirit, 0.f, 1.f) - sure) * .25f;

	// the front goes through the middle of the squad and moves with its confidence
	static xr_vector<float> ahead;
	ahead.clear();
	for (CAI_Stalker* who : own) ahead.push_back(axis.dotproduct(Fvector().sub(who->Position(), enemy)));
	std::nth_element(ahead.begin(), ahead.begin() + ahead.size() / 2, ahead.end());
	front = ahead[ahead.size() / 2] + (sure - .4f) * 25.f;
	front = _min(front, -6.f);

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
		const u32 count = own.size() < 4 ? 0 : clampr(u32(own.size()) / 4, 1u, 6u);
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
	const Fvector to = Fvector().sub(place, enemy);
	for (const Flanker& f : flankers)
		if (f.id == who.ID())
		{
			const float angle = atan2f(axis.z * to.x - axis.x * to.z, -axis.dotproduct(to)) * f.side;
			return clampr(_abs(angle - Around) / Around, 0.f, 1.f);
		}
	return clampr((axis.dotproduct(to) - front) / 12.f, 0.f, 1.f);
}
