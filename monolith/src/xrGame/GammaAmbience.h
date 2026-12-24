#pragma once
// Background sounds of the joined world. Each location keeps those the pack gave it, and on the way
// from one to another they pass into each other. In an ordinary level nothing here works.
class CEnvAmbient;

namespace GammaAmbience
{
struct Share
{
	shared_str place; // a location
	float share; // how much of it is heard here, all together make one
};

const xr_vector<Share>& around(); // from the most to the least, the first is there always in the joined world
void frame();
void clear();
}
