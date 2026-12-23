#include "stdafx.h"
#pragma hdrstop
#include "GammaSwarm.h"

namespace GammaSwarm
{
const Kind kinds[Kinds] =
{
	{"monsters\\rat\\rat_normal1", {"stand_idle_0", "stand_walk_fwd_0", "stand_run_0", "stand_attack_0", "death_init"}, {0, 1.1f, 4.2f, 0, 0}, .22f, .22f, 5.2f},
	{"monsters\\dog\\dog_brown", {"stand_idle_0", "stand_walk_fwd_0", "stand_run_0", "stand_attack_0", "sit_lie_down_0"}, {0, 1.4f, 7.f, 0, 0}, .5f, .7f, 7.5f},
};
Crowd crowds[Kinds];
float lengths[Kinds][Moves] = {};
}
