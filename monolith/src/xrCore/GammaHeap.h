#pragma once
// Tells in the log who holds the memory of the game: one allocation out of every 128 KB is remembered with its callers.
// Off unless the environment variable GRE_HEAP holds the period of reports in seconds.
// GRE_HOLD=1080 looks for those who write into memory that they gave back: pieces of about this size wait before they
// are given out anew, and the log names who had given back the spoiled one.
namespace GammaHeap
{
extern bool on;
void taken(void* p, size_t size);
void given(void* p);
extern u32 hold;
bool held(void* p, size_t size); // true: it is kept here and must not be freed now
XRCORE_API void start();
}
