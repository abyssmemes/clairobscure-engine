#pragma once

// How much video memory the game may take. Windows tells how much of the card is left for us;
// textures, the only big thing that can be read again at any moment, give way first.
namespace GammaMemory
{
extern ECORE_API int limit; // MB of video memory for the whole game, 0 = what the card can give

u32 textures(u32 wanted, u64 held); // MB the full textures may take now, of the wanted ones; held is in bytes
void update();
void close();
}
