#pragma once

// The air in front of the camera as a grid of cells: mist by the ground, rays of the sun through its own shadows,
// glow around lamps. It replaces both kinds of sun shafts of GAMMA. The far haze of the weather stays as it is.
// Where, when and how thick: configs\gamma_ray\mist.ltx
namespace GammaMist
{
extern ECORE_API float amount; // 0 turns it off and brings the old shafts back

bool active(); // this frame is drawn with it
void step(); // once a frame, before the sun
void shade(const Fmatrix& sun, u32 cascade); // the shadow map of the sun has just been drawn
void draw(); // over the finished scene
void close();
}
