#pragma once

// The world is drawn into smaller pictures and brought to the size of the screen before the interface.
// Outside of the drawing of the world every target has the size of the screen.
namespace GammaScale
{
extern int mode; // 0 off, 1 own, 2 DLSS
extern int quality; // 0 full size, 1 quality, 2 balanced, 3 performance
extern float sharp;

bool changed(); // the targets were made for other settings
void begin(u32& width, u32& height); // the size to make them of
void create(); // after the usual ones
void destroy();
void close();

bool active();
void enter();
void resolve(); // the picture goes to rt_Generic_0 of the full size
void leave();
bool shift(Fvector2& clip); // of the camera inside of a pixel
float mips(); // finer textures for the smaller picture
}
