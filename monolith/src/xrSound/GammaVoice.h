#pragma once
// Living voices: what a friend says now sounds from the place where the friend stands, quieter with distance, dull behind
// a wall, with the echo of the room. The microphone is here too. Nothing is opened until somebody asks.
#include "Sound.h"
namespace GammaVoice
{
enum { Rate = 16000 };
XRSOUND_API bool microphone(bool on, LPCSTR device); // an empty name = the usual one of Windows
XRSOUND_API void microphones(xr_vector<xr_string>& names);
XRSOUND_API u32 listen(s16* to, u32 most); // what the microphone has heard since the last time
XRSOUND_API void put(u32 who, const s16* sound, u32 count);
XRSOUND_API void place(u32 who, const Fvector& p, float loud, float reach);
XRSOUND_API void room(float size, float echo); // 0..1: from a closet to a great hall; how much of it is heard
XRSOUND_API float level(u32 who); // how loud somebody speaks now
XRSOUND_API void drop(u32 who);
XRSOUND_API void close();
}
