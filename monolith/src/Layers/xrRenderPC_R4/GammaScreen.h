#pragma once
#include <string>

// Cheaper screen effects of the pack. Its reflections and corner shadows are worked out for every point of the picture,
// also where the result is then multiplied by nothing. A line in its shaders leaves such points at once.
namespace GammaScreen
{
extern float corners; // share of the picture size that corner shadows are worked out at, .5 to 1
bool ours(LPCSTR shader);
u32 version(); // changes together with our lines, so that an old compiled shader is not taken
void extend(LPCSTR shader, std::string& text);
}
