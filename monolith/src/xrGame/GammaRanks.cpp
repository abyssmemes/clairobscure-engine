#include "stdafx.h"
#include "GammaRanks.h"
#include "ai/stalker/ai_stalker.h"
#include "character_rank.h"
#include "../xrCore/GammaTables.h"

namespace GammaRanks
{
static Skill skills[8];

static void load()
{
	for (Skill& s : skills) s = Skill();
	GammaTables::File file("people");
	if (!file) return;
	static const LPCSTR names[] = {"novice", "trainee", "experienced", "professional", "veteran", "expert", "master", "legend"};
	auto fill = [&](LPCSTR key, float Skill::* to)
	{
		if (!file.ini->section_exist(key)) return;
		for (u32 i = 0; i < 8; ++i)
			if (file.ini->line_exist(key, names[i])) skills[i].*to = clampr(file.ini->r_float(key, names[i]), .05f, 20.f);
	};
	fill("spread", &Skill::spread);
	fill("sight", &Skill::sight);
	fill("reaction", &Skill::reaction);
	fill("hearing", &Skill::hearing);
	fill("damage", &Skill::damage);
}

const Skill& of(const CAI_Stalker& who)
{
	static u32 seen = u32(-1);
	if (GammaTables::again(seen)) load();
	return skills[clampr(CHARACTER_RANK::ValueToIndex(const_cast<CAI_Stalker&>(who).Rank()), 0, 7)];
}
}
