#pragma once
// The game inside the window of the editor, the way Godot does it: a borderless window that the editor owns and keeps
// exactly over its page. The keys are "-gre_host <window>" and "-gre_place <x>,<y>,<width>,<height>".
namespace GammaHost
{
	ENGINE_API HWND owner();
	RECT place();
	// The page is closed or too small, nothing has to be drawn
	bool hidden();
	// The pointer stays inside only while the player looks around with it
	ENGINE_API void clip(const RECT& r);
	// How far the loading is: the step from 1, Ready when the scene may be looked at. The editor shows it as a line with
	// per cent instead of the loading screen of the game, and brings the window out at the end.
	enum { Ready = 999 };
	void step(int n);
	// The window that is not shown yet leaves the keys to the editor
	ENGINE_API void giveBack();
	// Free camera: the pointer belongs to the user again
	ENGINE_API void pointer(bool free);
	// Follows the size of the page when it stops to change
	ENGINE_API void frame();
	// The editor gets the focus and the pointer, the player stays in the scene
	ENGINE_API void let_go();
}
