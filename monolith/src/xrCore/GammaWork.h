#pragma once
#include <functional>
// Shares equal pieces of one job among the cores. The caller works too and returns when all is done.
namespace GammaWork
{
XRCORE_API void parallel(u32 count, const std::function<void(u32)>& piece);
// A part of a mapped file is brought into memory by another thread, instead of page by page when somebody looks there.
XRCORE_API void readAhead(const void* from, size_t size);
}
