#pragma once
#include "../xrCore/GammaWorld.h"

namespace GammaPlace
{
u32 location(u32 game_vertex); // the old location of a game vertex as scripts know it
u32 here(u32 game_vertex); // the same for the player, whose record in A-Life with this game vertex comes late
LPCSTR name(); // of the location where the player is
void pass(); // carries the player to the other side of a door, once a frame
void floor(const Fvector& there); // waits until one can stand in a far place, before a jump to it
}
