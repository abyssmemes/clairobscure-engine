#pragma once
// What experience gives to a fighter, by the eight ranks: the table gamma_ray\people.ltx. 1 = as GAMMA has it.
class CAI_Stalker;
class CEntityAlive;
namespace GammaRanks
{
struct Skill
{
	float spread = 1, sight = 1, reaction = 1, hearing = 1, damage = 1, burst = 1, grenade = 1;
	float memory = 120; // seconds a place where a bullet came in is held for a bad one
	float aim = 0; // seconds from seeing an enemy to the first shot
	float suppress = 0; // seconds of fire at the place where the enemy hid
	float flank = 1; // from a half on goes around the enemy, less waits longer in cover
	float relocate = 0; // seconds in one cover under fire, 0 = stays there
	float care = 1; // how much the plan of the squad and an open way mean
	float nerve = 0; // breaks and runs when the squad is less sure than this
	float lead = 0; // what the squad gains while this one leads it
};
// What a fighter keeps in mind between thoughts
struct Mind { u32 seen = 0, fresh = 0, settled = 0, broken = 0, calm = 0; const void* cover = nullptr; };

// A person has a character from birth to death: -1 a coward .. 1 a brave one, and so on
enum { Brave, Greedy, Loyal };
float trait(u16 id, u32 what);
float character(const CAI_Stalker& who, u32 what); // the same with the strength from the table life.ltx, 0 without it

extern int enabled; // 2 also writes to the log
const Skill& of(const CAI_Stalker& who);
int rank(const CAI_Stalker& who); // 0 novice .. 7 legend
// Big fights switch fine things off by steps, last of all beside the player and for those who fight the player
bool fine(const CAI_Stalker& who, int step);
void fighting(u32 count); // each squad says how many of its members fight
bool running(const CAI_Stalker& who); // lost the nerve
void lose_nerve(CAI_Stalker& who);
bool aiming(CAI_Stalker& who, const CEntityAlive& enemy); // sees the enemy, not ready to fire yet
bool wants_to_suppress(CAI_Stalker& who, const CEntityAlive& enemy, Fvector& place);
bool wants_to_move(CAI_Stalker& who);
}
