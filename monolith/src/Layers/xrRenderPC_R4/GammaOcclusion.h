#pragma once

// What the picture of the last frames shows to be behind walls and hills is not drawn. The video card shrinks
// the depth to a small map, the processor reads it a frame or two later without waiting and allows for the
// movement of the camera since then. Works together with the hand made occluders of CHOM.
namespace GammaOcclusion
{
extern ECORE_API int enabled;
extern bool looking; // the main view is being collected, shadows need hidden things too

void update(); // before the scene is collected
void capture(); // walls, land and trees are in the depth, people and doors are not yet
bool hidden(const Fbox& box);
void close();
}
