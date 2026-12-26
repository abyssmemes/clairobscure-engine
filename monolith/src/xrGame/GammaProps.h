#pragma once
// What the scene of the editor has more than the built level: sounds, particles and still models. They live from the
// editor's words and go away with the level. Works only with the key -gre_live.
namespace GammaProps
{
	// kind: sound, effect, model, or -sound and -effect to silence what the built level has at this place.
	// data: hex of the bytes that the build of the level would write, nothing takes the thing away
	bool put(LPCSTR kind, LPCSTR name, LPCSTR data);
	void frame();
	void clear();
}
