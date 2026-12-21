#pragma once
#include "GammaPlay.h"
#include <type_traits>

// One fresh mapping per Play, named by the editor's session GUID. No pointers,
// handles, STL data or engine objects cross the process boundary.
namespace GammaIPC {
constexpr unsigned protocol=10;
constexpr unsigned pixelBytes=4096*2160*4;
struct Channel {
    unsigned version,abi;
    GUID session;
    char region[64];
    int weather[122]; // Immutable GRW8 at Play start. A zero header selects AXR weather.
    unsigned graphs;
    int clockBefore,clockAfter;
    unsigned checkpointTest;
    LONG graphStep;
    unsigned breakCount;
    char breaks[64][48];
    LONG pauseState; // host: 0 running, 1 waiting. GRE: 2 step, 3 continue.
    char pauseData[1024];
    char graphError[256];
    LONG stopping,inputLock,ready;
    GammaPlay::Input input;
    unsigned width,height,serial,frame,owner,population;
    GammaPlay::Camera camera;
    unsigned char pixels[pixelBytes];
};
static_assert(std::is_trivially_copyable_v<Channel> && sizeof(LONG)==4);
inline bool lock(LONG& word) { return InterlockedCompareExchange(&word,1,0)==0; }
inline void unlock(LONG& word) { InterlockedExchange(&word,0); }
inline bool set(LONG& word) { return InterlockedCompareExchange(&word,0,0)!=0; }
inline void signal(LONG& word) { InterlockedExchange(&word,1); }
}
