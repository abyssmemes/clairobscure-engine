#pragma once
#include "../xrRender/r__dsgraph_types.h"
class FTreeVisual;
struct SVS;
struct SPS;
class R_constant_table;

// Trees of the same shape and material are drawn with one call. All trees of the level
// lie in one buffer of the video card, a call only sends the numbers of the visible ones.
// The shaders are the ones of the game: the engine adds the reading of the buffer to them.
namespace GammaTrees
{
extern ECORE_API int enabled;

void add(FTreeVisual& tree); // while a level is loaded
void clear();
void destroy();

// A pass has been assembled: makes its version for many trees when it draws trees.
void prepare(LPCSTR name, SVS* vs, SPS* ps, R_constant_table* constants);
// Constants of another shader take their values from the places the pass takes them from.
bool adopt(LPCSTR name, R_constant_table& table, R_constant_table* constants);
void pass(SVS* vs, R_constant_table* constants);
// Returns false when the list has to be drawn one by one.
bool draw(R_dsgraph::mapNormalItems& items);
void report();

// Grass goes the same way: the plants of one kind are one call, their places lie in a buffer.
struct GrassDraw
{
	u32 kind, first, count;
};
// The thread-safe part of the caller writes plants straight into the memory given here.
struct Grass
{
	Fvector4 x, y, z, light, ground;
};
Grass* grassMap(u32 count, u32& first);
void grassUnmap();
u32 grassRound(); // changes when what was put there is gone
bool grassPass(SVS* vs, R_constant_table* constants); // false when this pass has no such version
void grassDraw(const GrassDraw& draw, u32 vBase, u32 vertices, u32 iBase, u32 triangles);
}
