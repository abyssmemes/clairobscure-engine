#include "stdafx.h"
#pragma hdrstop
#include "GammaFilm.h"

namespace GammaFilm
{
u64 ticks = 0;
int rate = 60, patient = 0;
void (*sound)(short* stereo, u32 samples) = nullptr;

namespace
{
u64 start = 0, frames = 0;
}

void begin(int framesInSecond)
{
	rate = framesInSecond;
	frames = 0;
	start = ticks = CPU::QPC();
}

void frame()
{
	if (ticks) ticks = start + ++frames * CPU::qpc_freq / rate;
}

void end() { ticks = 0; }
}
