#include "stdafx.h"
#include "GammaRanks.h"
#include "ai/stalker/ai_stalker.h"
#include "character_rank.h"
#include "../xrCore/GammaTables.h"
#include "Actor.h"
#include "agent_manager.h"
#include "agent_member_manager.h"
#include "agent_location_manager.h"
#include "danger_cover_location.h"
#include "memory_manager.h"
#include "enemy_manager.h"
#include "visual_memory_manager.h"
#include "stalker_movement_manager_smart_cover.h"
#include "sound_player.h"
#include "ai/stalker/ai_stalker_space.h"
#include "inventory_item.h"
#include "GammaSquad.h"

namespace GammaRanks
{
int enabled = 1;
static Skill skills[8];
static const Skill plain;
static u32 did[4]; // aimed, suppressed, moved, broke

static void load()
{
	for (Skill& s : skills) s = Skill();
	GammaTables::File file("people");
	if (!file) return;
	static const LPCSTR names[] = {"novice", "trainee", "experienced", "professional", "veteran", "expert", "master", "legend"};
	auto fill = [&](LPCSTR key, float Skill::* to, float low = .05f, float high = 20.f)
	{
		if (!file.ini->section_exist(key)) return;
		for (u32 i = 0; i < 8; ++i)
			if (file.ini->line_exist(key, names[i])) skills[i].*to = clampr(file.ini->r_float(key, names[i]), low, high);
	};
	fill("spread", &Skill::spread);
	fill("sight", &Skill::sight);
	fill("reaction", &Skill::reaction);
	fill("hearing", &Skill::hearing);
	fill("damage", &Skill::damage);
	fill("burst", &Skill::burst, .2f, 5.f);
	fill("memory", &Skill::memory, 1.f, 600.f);
	fill("aim", &Skill::aim, 0.f, 5.f);
	fill("suppress", &Skill::suppress, 0.f, 30.f);
	fill("relocate", &Skill::relocate, 0.f, 300.f);
	fill("care", &Skill::care, 0.f, 3.f);
	fill("flank", &Skill::flank, 0.f, 1.f);
	fill("grenade", &Skill::grenade, .2f, 20.f);
	fill("nerve", &Skill::nerve, 0.f, 1.f);
	fill("lead", &Skill::lead, 0.f, 1.f);
}

const Skill& of(const CAI_Stalker& who)
{
	if (!enabled) return plain;
	static u32 seen = u32(-1);
	if (GammaTables::again(seen)) load();
	return skills[rank(who)];
}

int rank(const CAI_Stalker& who)
{
	return clampr(CHARACTER_RANK::ValueToIndex(const_cast<CAI_Stalker&>(who).Rank()), 0, 7);
}

float trait(u16 id, u32 what)
{
	u32 h = (u32(id) + 1) * 2654435761u ^ (what + 1) * 2246822519u;
	h ^= h >> 15; h *= 3266489917u; h ^= h >> 13; h *= 668265263u; h ^= h >> 16;
	return float(h & 0xffff) / 32767.5f - 1.f;
}

float character(const CAI_Stalker& who, u32 what)
{
	static u32 seen = u32(-1);
	static float strong = 0;
	if (GammaTables::again(seen))
	{
		strong = 0;
		GammaTables::File file("life");
		if (file && file.ini->section_exist("characters") && file.ini->line_exist("characters", "strength"))
			strong = clampr(file.ini->r_float("characters", "strength"), 0.f, 1.f);
	}
	return enabled ? strong * trait(who.ID(), what) : 0.f;
}

static u32 crowd = 0;

void fighting(u32 count)
{
	static u32 since = 0, sum = 0;
	sum += count;
	const u32 now = Device.dwTimeGlobal;
	if (now - since < 1400) return; // each squad speaks once in 0.7 s
	crowd = u32(float(sum) * 700.f / float(_max(700u, now - since)));
	if (enabled > 1 && now - since < 10000)
		Msg("GRE ranks: about %u fight, aimed %u, suppressed %u, moved %u, broke %u", crowd, did[0], did[1], did[2], did[3]);
	since = now;
	sum = 0;
}

bool fine(const CAI_Stalker& who, int step)
{
	static const u32 most[] = {20, 50, 100};
	if (crowd <= most[clampr(step, 0, 2)]) return true;
	const CActor* player = Actor();
	return player && (who.memory().enemy().selected() == player || who.Position().distance_to_sqr(player->Position()) < _sqr(15.f));
}

bool running(const CAI_Stalker& who)
{
	return who.mind.broken > Device.dwTimeGlobal;
}

void lose_nerve(CAI_Stalker& who)
{
	const u32 now = Device.dwTimeGlobal;
	if (who.mind.calm > now) return;
	who.mind.broken = now + 6000 + ::Random.randI(5000);
	who.mind.calm = who.mind.broken + 40000;
	++did[3];
}

bool aiming(CAI_Stalker& who, const CEntityAlive& enemy)
{
	const u32 now = Device.dwTimeGlobal;
	Mind& mind = who.mind;
	if (now - mind.seen > 4000) mind.fresh = now, ++did[0];
	mind.seen = now;
	return now - mind.fresh < u32(of(who).aim * (1.f - .3f * character(who, Brave)) * 1000.f);
}

bool wants_to_suppress(CAI_Stalker& who, const CEntityAlive& enemy, Fvector& place)
{
	const Skill& skill = of(who);
	const GammaSquad& squad = who.agent_manager().squad;
	const float most = skill.suppress > 0 && squad.covers(who) ? skill.suppress + 2.f : skill.suppress;
	if (most <= 0 || !enemy.human_being() || !fine(who, 1) || !who.best_weapon()) return false;
	switch (who.best_weapon()->object().ef_weapon_type())
	{
	case 5: case 9: case 11: case 12: return false; // pistols, shotguns and rifles of snipers
	}
	const u32 last = who.memory().visual().visible_object_time_last_seen(&enemy);
	if (last == u32(-1) || Device.dwTimeGlobal > last + u32(most * 1000.f)) return false;
	const CMemoryInfo known = who.memory().memory(&enemy);
	if (!known.m_object) return false;
	place = known.m_object_params.m_position;
	place.y += 1.2f;
	// the barrel looks at an open place and nobody of ours stands before it
	if (who.pick_distance() < _min(8.f, who.Position().distance_to(place) * .6f) || who.can_kill_member()) return false;
	++did[1];
	return true;
}

bool wants_to_move(CAI_Stalker& who)
{
	const u32 now = Device.dwTimeGlobal;
	Mind& mind = who.mind;
	const CCoverPoint* cover = who.agent_manager().member().member(&who).cover();
	// he steps out of the cover to fire all the time: only the way to a new one counts
	if (!cover || mind.cover != cover || cover->position().distance_to(who.Position()) > 3.f)
	{
		mind.cover = cover;
		mind.settled = now;
		return false;
	}
	const Skill& skill = of(who);
	if (skill.relocate <= 0 || !fine(who, 0) || now - mind.seen > 6000) return false; // moves only from a place that fired
	if (now - mind.settled < u32(skill.relocate * (1.f - .4f * character(who, Brave)) * 1000.f)) return false;
	if (!who.agent_manager().squad.may_move(who)) return false;
	mind.settled = now;
	who.agent_manager().location().add(xr_new<CDangerCoverLocation>(cover, now, 15000, 3.f, who.agent_manager().member().mask(&who)));
	if (who.agent_manager().member().combat_members().size() > 1) who.sound().play(StalkerSpace::eStalkerSoundNeedBackup, 0, 0, 10000, 6000);
	++did[2];
	return true;
}
}
