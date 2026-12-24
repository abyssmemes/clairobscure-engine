#pragma once
// Tells in the log who holds the memory of the game: one allocation out of every 128 KB is remembered with its callers.
// Off unless the environment variable GRE_HEAP holds the period of reports in seconds.
namespace GammaHeap
{
extern bool on;
void taken(void* p, size_t size);
void given(void* p);
XRCORE_API void start();
}
