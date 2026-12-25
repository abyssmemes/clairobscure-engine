#pragma once
// Tells in the log which functions the calling thread spends its time in.
// Off unless the environment variable GRE_SAMPLER holds the period in seconds.
namespace GammaSampler
{
XRCORE_API void start(LPCSTR name);
XRCORE_API bool active();
// Asks the scripts, while they are at work, which line it is. Set by the owner of the scripts.
XRCORE_API extern void (*script)();
// The library of names knows only one thread at a time.
void lock();
void unlock();
// End of a frame of the main thread. What it did in the long ones is reported apart.
XRCORE_API void frame(float ms);

// Names a piece of work in the log when it alone took long enough to be felt.
class XRCORE_API Part
{
	LPCSTR name;
	u64 from;
public:
	explicit Part(LPCSTR name);
	~Part();
};
}
