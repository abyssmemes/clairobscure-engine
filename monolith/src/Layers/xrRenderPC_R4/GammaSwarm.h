#pragma once
// Draws a swarm: every kind of animal has its cycles written down once, then thousands are drawn with one call.
namespace GammaSwarmR4
{
extern ECORE_API int enabled;

void draw(); // with the main picture
void shadow(const Fmatrix& light, float range); // into the shadow map of the sun
bool around(float range); // is there a swarm this close to the camera
void close();
}
