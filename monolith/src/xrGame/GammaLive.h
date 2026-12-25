#pragma once
// The running scene listens to the editor: pieces of Lua come over a local pipe and run between frames, also in
// the menu and in pause. Works only with the key -gre_live. What the commands do lives in gre_live.script.
struct lua_State;

namespace GammaLive
{
	bool on();
	// The free camera flies, so the player does not hear the keys
	bool flying();
	void frame();
	void stop();
	void register_script(lua_State* L);
}
