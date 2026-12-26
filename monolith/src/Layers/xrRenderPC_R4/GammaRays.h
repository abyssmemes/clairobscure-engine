#pragma once

// Rays of light, DXR. The picture is drawn by DX11 as always; beside it lives a DX12 device that keeps the world around
// the player in the form the card casts rays through, and gives back three pictures: the shadow of the sun, the light
// that comes from surfaces and corners, and reflections. Without a suitable card nothing of it is made.
namespace GammaRays
{
extern ECORE_API int mode; // 0 off, 1 rays help the light of the pack, 2 all scattered light is counted by paths
extern ECORE_API int bounces; // of a path in the second mode
extern ECORE_API float sun, light, mirrors; // strength of each part, 0 turns it off
extern ECORE_API float reach; // metres
extern ECORE_API int able; // for the page of settings: 0 not known yet, 1 the card can, -1 it cannot

extern bool recording; // the engine is asked what it would draw, nothing is drawn
void record(dxRender_Visual* visual, const Fmatrix& place);
ID3D11ShaderResourceView* water(); // what water mirrors, null when rays do not count it

bool active(); // the light from surfaces is counted here
void trace(); // the scene is in the buffers, no light yet
void draw(); // the light is collected, before the frame is put together
void forget(); // the level goes away
void close();
}
