#pragma once

// Chooses what of the walls and the land is seen by the main camera. The rules are the ones of the engine
// (CRender::add_Static), but the tree of the visuals is kept in one compact array and several cores walk it.
class CFrustum;
class dxRender_Visual;
namespace GammaCull
{
extern ECORE_API int enabled;

void add(dxRender_Visual* root, const CFrustum& view); // everything seen goes to the lists of the renderer
void close();
}
