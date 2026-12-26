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
	// Keeps an error of a script with the way to it and the values around, the message is on the top of the stack if
	// there is no text. True when such an error is met for the first time.
	bool caught(lua_State* L, const char* text = nullptr);
	// A broken thing must not take the whole scene down: a fatal error inside of the work is told and the work is left.
	// Without the editor nothing changes.
	bool safely(void (*work)(void*), void* data, const char* about);
	void register_script(lua_State* L);
}
