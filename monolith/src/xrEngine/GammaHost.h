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
	// Free camera: the pointer belongs to the user again
	ENGINE_API void pointer(bool free);
	// Follows the size of the page when it stops to change
	ENGINE_API void frame();
}
