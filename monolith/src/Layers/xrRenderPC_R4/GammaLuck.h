#pragma once
#include <ctime>

// Things that happen now and then: the same answer for the same day, another one tomorrow.
namespace GammaLuck
{
inline float chance(u32 a, u32 b)
{
	u32 h = a * 374761393u + b * 668265263u;
	h = (h ^ (h >> 13)) * 1274126177u;
	return float((h ^ (h >> 16)) & 0xffffff) / 0xffffff;
}

inline u32 seed()
{
	static const u32 value = u32(time(nullptr));
	return value;
}

// A new day starts at noon: an evening and its night share their luck.
inline u32 day(float hour)
{
	static u32 count = 0;
	static float before = hour;
	if (before < 12 && hour >= 12) ++count;
	before = hour;
	return seed() + count;
}
}
