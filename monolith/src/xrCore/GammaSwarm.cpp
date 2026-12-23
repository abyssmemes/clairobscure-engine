#include "stdafx.h"
#pragma hdrstop
#include "GammaSwarm.h"

namespace GammaSwarm
{
const Kind kinds[Kinds] =
{
	// the common rat of the pack in its own size, a metre with the tail
	{"monsters\\rat\\rat_1", {"stand_idle_0", "stand_walk_fwd_0", "stand_run_0", "stand_attack_0", "death_init"}, {0, .75f, 2.8f, 0, 0}, .15f, .15f, 4.8f, 1.f, .08f, 2.f, 1},
	{"monsters\\dog\\dog_brown", {"stand_idle_0", "stand_walk_fwd_0", "stand_run_0", "stand_attack_0", "sit_lie_down_0"}, {0, 1.4f, 7.f, 0, 0}, .5f, .7f, 7.5f, 1.f, .3f, 12.f, 1},
	// the rat wolf of the pack, the leader of a swarm
	{"monsters\\rat\\rat_strong1", {"stand_idle_0", "stand_walk_fwd_0", "stand_run_0", "stand_attack_0", "death_init"}, {0, 1.5f, 5.6f, 0, 0}, .28f, .32f, 5.4f, 1.f, .16f, 6.f, 2},
	{"monsters\\mutant_boar\\mutant_boar", {"stand_idle_0", "stand_walk_fwd_0", "stand_run_fwd_0", "stand_attack_0", "stand_lie_down_0"}, {0, 1.6f, 8.f, 0, 0}, .6f, 1.f, 6.8f, 1.f, .5f, 60.f, 5},
	{"monsters\\flesh\\flesh", {"stand_idle_0", "stand_walk_fwd_0", "stand_run_0", "stand_attack_0", "stand_die_0"}, {0, 1.5f, 8.f, 0, 0}, .6f, 1.1f, 6.2f, 1.f, .35f, 40.f, 4},
};
Crowd crowds[Kinds];
float lengths[Kinds][Moves] = {};
}
