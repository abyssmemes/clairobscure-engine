#pragma once
#include "../xrRender/r__dsgraph_types.h"

// Walls and things of the level that share a material lie side by side in the chunks of GammaGeometry.
// What is visible of them in a row is drawn with one call.
namespace GammaBatches
{
extern ECORE_API int enabled;

// Returns false when the list has to be drawn one by one.
bool draw(R_dsgraph::mapNormalItems& items);
}
