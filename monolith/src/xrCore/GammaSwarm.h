#pragma once
// Bodies of a swarm. The game moves them, the renderer draws all of one kind with one call.
namespace GammaSwarm
{
enum Move { Stand, Walk, Run, Bite, Die, Moves };

struct Kind
{
	LPCSTR model;
	LPCSTR moves[Moves]; // cycles of the model
	float stride[Moves]; // metres in a second the cycle was made for, 0 when it stays in place
	float radius, height, run;
	float size; // of the model
	float bite, push; // power of a hit and how hard it shoves
	int tough; // bullets it takes
};
XRCORE_API extern const Kind kinds[];
enum { Rat, Dog, Wolf, Boar, Flesh, Kinds };

// Rows of the matrix now and a frame ago, then the cycle and its seconds.
struct Body
{
	Fvector4 now[3], before[3];
	float time, timeBefore;
	u32 move;
	float shade;
};
struct Crowd
{
	xr_vector<Body> bodies;
	Fbox box;
};
XRCORE_API extern Crowd crowds[]; // one for a kind, ready for the frame being drawn
XRCORE_API extern float lengths[][Moves]; // seconds of the cycles, 0 until the renderer has read the model
}
