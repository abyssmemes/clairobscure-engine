#pragma once
// Mixer of Clair Obscure: every sound goes through a bus, a bus goes through another one up to the first. The layout is
// configs/gamma_ray/mixer.ltx of the project, the editor changes it while the game runs. Without the file the sound is
// exactly the one of the pack.
//
// [mixer] buses = 3, moods = 1
// [bus_0] name, into, folders = weapons, music\peace (the longest one wins), music = on (all the music of the game),
//         volume, lows, highs (dB), mute, solo, reverb, room, echo, delay, duck = name, duck_by = dB
// [mood_0] name, look_<number of a bus> = volume, lows, highs, mute, reverb, room, echo, delay
#include "Sound.h"

namespace GammaMixer
{
XRSOUND_API void load(LPCSTR text); // the text of mixer.ltx, nothing = no mixer
XRSOUND_API bool volume(LPCSTR bus, float decibels, float seconds); // on top of the layout
XRSOUND_API bool mute(LPCSTR bus, bool on);
XRSOUND_API bool mood(LPCSTR name, float seconds); // an empty name = the layout itself
XRSOUND_API void reset(); // what the game has changed is forgotten
XRSOUND_API void state(xr_string& out); // levels of the buses and the sounds that are heard now, for the editor
XRSOUND_API void changed(xr_string& out); // what the game has changed, for a save: the mood, then lines of name, dB, mute

// The side of the sound
extern bool on;
void start(void* device);
void stop();
void update(float dt);
int bus(LPCSTR sound, bool music, u32& stamp);
u32 current(); // a stamp other than this one asks for the bus again
float gain(int bus);
void attach(u32 source, int bus, u32& stamp); // filter, reverb and echo
bool listens(); // somebody wants the levels
void heard(int bus, float level, LPCSTR sound);
}
