#pragma once
#include <functional>
// Shares equal pieces of one job among the cores. The caller works too and returns when all is done.
namespace GammaWork
{
XRCORE_API void parallel(u32 count, const std::function<void(u32)>& piece);
}
