#pragma once
// Clock of a film. While a film is being made every frame lasts the same time, however long it was drawn,
// so the picture is even and the sound fits it to a sample.
namespace GammaFilm
{
XRCORE_API extern u64 ticks; // of the film clock, 0 while the clock is the ordinary one
XRCORE_API extern int rate; // frames in a second
XRCORE_API extern void (*sound)(short* stereo, u32 samples); // next samples at 48 kHz, null without them

XRCORE_API extern int patient; // every picture waits for all its models and textures, for films and pictures

XRCORE_API void begin(int framesInSecond);
XRCORE_API void frame();
XRCORE_API void end();
}
