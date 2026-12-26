#pragma once
// What experience gives to a fighter, by the eight ranks: the table gamma_ray\people.ltx. 1 = as GAMMA has it.
class CAI_Stalker;
namespace GammaRanks
{
struct Skill { float spread = 1, sight = 1, reaction = 1, hearing = 1, damage = 1; };
const Skill& of(const CAI_Stalker& who);
}
