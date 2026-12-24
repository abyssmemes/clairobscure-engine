#pragma once
// How cold it is outside and what comes of it. The renderer decides it once a frame by the table gamma_ray\cold.ltx,
// the game adds the breath of people and beasts.
namespace GammaCold
{
XRCORE_API extern float degrees; // outside, by Celsius
XRCORE_API extern float snow; // share of the falling water that is snow
XRCORE_API extern float drizzle; // how thick it is, 0..1
XRCORE_API extern float breath; // how well a breath is seen, 0..1

enum Wish { Drizzle, Snow, Frost, Mine, People, Beasts, Wishes };
XRCORE_API extern float wish[Wishes]; // what the player wants of it, 0 = off

struct Puff
{
	Fvector p;
	float size;
	float alpha, seed, pad[2];
};
struct Body { Fvector p; float radius, height; };
XRCORE_API extern xr_vector<Body> bodies; // people and beasts near by: no hoarfrost on them; height 0 = a fire, nothing freezes around it
XRCORE_API extern xr_vector<Puff> puffs; // ready for the frame being drawn
}
