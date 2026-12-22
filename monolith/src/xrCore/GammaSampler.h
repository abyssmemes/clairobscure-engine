#pragma once
// Tells in the log which functions the calling thread spends its time in.
// Off unless the environment variable GRE_SAMPLER holds the period in seconds.
namespace GammaSampler
{
XRCORE_API void start(LPCSTR name);
XRCORE_API bool active();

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
