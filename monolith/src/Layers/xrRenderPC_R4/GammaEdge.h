#pragma once

// Behind the edge of the map stand hills with a forest: a rough ground and flat pictures of the trees of the pack.
// Nobody can get there, so there are no models, no collision and no shadows, only a picture of the distance.
namespace GammaEdge
{
extern ECORE_API int enabled;

void draw(); // with the main picture, after the flat trees of the land
void close();
}
