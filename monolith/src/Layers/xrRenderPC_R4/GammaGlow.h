#pragma once
class CEnvironment;

// Days when the air itself glows: the colour of the sun fills the haze, the shadows turn dark and take another tint.
// It is laid over the weather of GAMMA, which stays as it is. The list of such days: configs\gamma_ray\glow.ltx
namespace GammaGlow
{
extern ECORE_API float amount; // 0 turns it off
extern ECORE_API int force; // number of the one to show always, 0 = by the table

struct Air
{
	float share = 0; // 0 while the weather is ordinary
	float density = 0, height = 1, sun = 0, around = 0, low = 1;
	Fvector shade = {1, 1, 1}, ground = {0, 0, 0}; // tint of the shaded air, own light of the mist by the ground
};
const Air& air();

void adjust(CEnvironment& env); // once a frame, when the weather has been blended
}
