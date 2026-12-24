#pragma once
#include <string>

// What GAMMA's water lacks: the path of the sun and the moon, our clouds in the reflection and rings that spread
// from everyone who walks in it. The water itself stays the one of the pack: a few lines are added to its shader
// while it is loaded, the files are not touched.
namespace GammaWater
{
extern ECORE_API float amount; // 0 gives the pack's own water
extern ECORE_API float wetness; // 0 gives the pack's own rain

bool ours(LPCSTR shader); // a shader of the water of the pack
u32 version(); // changes together with our lines, so that an old compiled shader is not taken
void extend(LPCSTR shader, std::string& text); // adds our lines to the source of the pack
void splash(LPCSTR effect, const Fvector& place); // a particle effect has started; any thread
void step(); // once a frame, after the clouds
void wet(); // before the light: what the rain has wetted stays wet and dries slowly
ID3D11ShaderResourceView* copy(); // colour and shine of what is seen, as they are now
void bind(); // right before the water is drawn
void close();
}
