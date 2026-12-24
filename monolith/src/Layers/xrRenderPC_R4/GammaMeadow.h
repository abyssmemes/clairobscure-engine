#pragma once
class CDetailManager;

// Grass of the pack ends about a hundred metres away and open land looks bare behind it. Farther on simple tufts
// stand in the same cells: a few opaque blades with the colour, height and sway of the grass that grows there.
// The land under them is painted in the same colour, so there are no bare gaps and nothing ends at once.
namespace GammaMeadow
{
extern ECORE_API int distance; // metres, 0 turns it off

// Reads the cells and keeps them on the video card. "aside": in another thread, the game goes on meanwhile.
void load(const CDetailManager& grass, bool aside);
void unload(const CDetailManager& grass);
void draw(const CDetailManager& grass); // with the main picture, after the near grass
void ground(const CDetailManager& grass); // far land takes the colour of the grass that grows on it
void close();
}
