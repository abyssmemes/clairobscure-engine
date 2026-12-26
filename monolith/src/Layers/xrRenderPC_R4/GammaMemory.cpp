#include "stdafx.h"
#pragma hdrstop
#include "GammaMemory.h"
#include "GammaFrameLog.h"
#include <dxgi1_4.h>
#include <psapi.h>
#pragma comment(lib, "psapi.lib")

namespace GammaMemory
{
int limit = 0;
int others = 0, card = 0;

namespace
{
constexpr u64 Reserve = 300ull << 20; // for what comes at once: a new place, a window of another program
constexpr u32 Least = 256; // MB, below this the picture falls apart

IDXGIAdapter3* adapter = nullptr;
bool tried = false;
u64 used = 0, given = 0; // bytes, of the whole game
u64 outside = 0; // what the card keeps in the memory of the computer
u32 asked = 0, reported = 0, allowed = 0;

void look()
{
	if (!tried)
	{
		tried = true;
		IDXGIDevice* device = nullptr;
		IDXGIAdapter* any = nullptr;
		if (SUCCEEDED(HW.pDevice->QueryInterface(__uuidof(IDXGIDevice), (void**)&device)) && SUCCEEDED(device->GetAdapter(&any)))
			any->QueryInterface(__uuidof(IDXGIAdapter3), (void**)&adapter);
		_RELEASE(any);
		_RELEASE(device);
		if (!adapter) Msg("* GRE memory: the size of the video memory is unknown, only the limit of textures works");
	}
	DXGI_QUERY_VIDEO_MEMORY_INFO info = {};
	if (!adapter || FAILED(adapter->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &info))) return;
	used = info.CurrentUsage;
	given = info.Budget;
	card = int((limit ? _min(given, u64(limit) << 20) : given) >> 20);
	if (SUCCEEDED(adapter->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_NON_LOCAL, &info))) outside = info.CurrentUsage;
}
}

u32 textures(u32 wanted, u64 held)
{
	allowed = wanted;
	if (!given) return wanted;
	const u64 all = limit ? _min(given, u64(limit) << 20) : given;
	const u64 rest = used > held ? used - held : 0, taken = rest + Reserve;
	others = int(rest >> 20);
	allowed = _min(wanted, _max(all > taken ? u32((all - taken) >> 20) : 0, Least));
	return allowed;
}

u32 spare()
{
	const u64 all = limit ? _min(given, u64(limit) << 20) : given, taken = used + Reserve;
	return all > taken ? u32((all - taken) >> 20) : 0;
}

void update()
{
	const u32 now = Device.dwTimeContinual;
	if (!asked || now - asked > 500)
	{
		asked = now;
		look();
	}
	if (!GammaFrameLog::period || now - reported < u32(GammaFrameLog::period) * 1000) return;
	reported = now;
	MEMORYSTATUSEX m = {sizeof(m)};
	GlobalMemoryStatusEx(&m);
	PROCESS_MEMORY_COUNTERS p = {};
	GetProcessMemoryInfo(GetCurrentProcess(), &p, sizeof(p));
	Msg("GRE memory: video %u of %u MB, textures may take %u MB; the game %u MB (in use %u, for the card %u), free on the computer %u of %u MB", u32(used >> 20),
		u32(given >> 20), allowed, u32(Memory.mem_usage() >> 20), u32(p.WorkingSetSize >> 20), u32(outside >> 20), u32(m.ullAvailPhys >> 20), u32(m.ullTotalPhys >> 20));
	FlushLog();
}

void close()
{
	_RELEASE(adapter);
	tried = false;
	given = used = 0;
}
}
