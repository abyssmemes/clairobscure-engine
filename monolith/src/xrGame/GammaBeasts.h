#pragma once
// Who of the beasts gives way to whom. Strength of the pack against strength of the pack, and for some pairs
// a bonus of the kind, so nobody is above everybody. The numbers live in configs\gamma_ray\beasts.ltx, the
// script gre_beasts reads the same ones for the packs far from the player.

class CEntityAlive;
class CBaseMonster;

namespace GammaBeasts
{
	enum Mood { Nothing, Brave, Afraid };

	extern int enabled;
	// What a beast thinks of another one it already noticed
	Mood mood(CBaseMonster& who, const CEntityAlive& other, bool afraid);
	// Kinds that were indifferent to each other but hunt or fear one another
	bool enemies(const CEntityAlive& who, const CEntityAlive& other);
	// How far it smells a body, 0 for those who do not eat them
	float nose(CBaseMonster& who);
	// How much more than a usual bite it takes
	float appetite(CBaseMonster& who);
	// Somebody has eaten: when nothing is left the script takes the body away
	void eaten(const CEntityAlive& corpse);
}
