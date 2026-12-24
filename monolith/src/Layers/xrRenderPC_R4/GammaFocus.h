#pragma once

// The eye looks at a thing close by, and what is behind it gets soft. Further than a few steps nothing happens
// and nothing is drawn. The blur of the reload, the bag and the PDA stays with GAMMA.
namespace GammaFocus
{
extern float amount;

void draw(); // over rt_Generic_0, before the edges are smoothed
void close();
}
