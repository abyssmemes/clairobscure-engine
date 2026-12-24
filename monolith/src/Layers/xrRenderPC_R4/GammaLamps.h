#pragma once
class light;

// Shadows of lamps that stand still. The walls and things at rest around a lamp are drawn once
// and stay in a shadow map of their own; only what moves is drawn over a copy of it each frame.
// Lamps that move themselves (torches in hands, flying balls) get a new map every frame near the camera
// and every few frames further away.
namespace GammaLamps
{
constexpr u32 Pages = 4;
extern ECORE_API int enabled;

enum Way { Usual, Kept, Moving };

Way pick(light& L); // sets the place of the lamp in the map and its matrices
int page(const light& L); // the kept map of a lamp, -1 when nothing around it casts a shadow
bool drawMoving(light& L); // into the map of this frame, over a copy of the kept one
void clear(); // the world or the maps are gone
void close();
void report();
}
