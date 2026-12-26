#include "stdafx.h"
#pragma hdrstop
#include "GammaHeap.h"
#include "GammaSampler.h"
#include <dbghelp.h>
#include <algorithm>
#include <atomic>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

extern "C" __declspec(dllimport) USHORT NTAPI RtlCaptureStackBackTrace(ULONG skip, ULONG count, PVOID* to, PULONG hash);

namespace GammaHeap
{
bool on = false;
u32 hold = 0;

namespace
{
constexpr s64 Step = 128 * 1024;
constexpr u32 Depth = 28;

struct Held
{
	u64 bytes = 0;
	u32 calls = 0;
	void* stack[Depth] = {};
	u32 depth = 0;
};

std::mutex guard;
std::unordered_map<u32, Held>* ways; // never deleted: memory is given back until the very end
std::unordered_map<void*, std::pair<u32, u64>>* pieces;
std::atomic<u16> marks[1 << 20]; // how many remembered pieces share a mark, so that most frees ask nothing
thread_local s64 left = Step;
thread_local bool inside = false;

u32 mark(void* p) { return u32((size_t(p) >> 4) * 0x9E3779B1u) >> 12; }

LPCSTR name(void* at, char (&text)[256])
{
	alignas(SYMBOL_INFO) char memory[sizeof(SYMBOL_INFO) + 200] = {};
	auto* s = (SYMBOL_INFO*)memory;
	s->SizeOfStruct = sizeof(SYMBOL_INFO);
	s->MaxNameLen = 199;
	DWORD64 away = 0;
	xr_strcpy(text, SymFromAddr(GetCurrentProcess(), DWORD64(at), &away, s) ? s->Name : "?");
	return text;
}

void report()
{
	std::vector<Held> all;
	u64 total = 0;
	{
		std::lock_guard<std::mutex> lock(guard);
		for (auto& w : *ways) if (w.second.bytes) all.push_back(w.second);
	}
	std::sort(all.begin(), all.end(), [](auto& a, auto& b) { return a.bytes > b.bytes; });
	std::unordered_map<std::string, u64> with;
	char text[256];
	GammaSampler::lock();
	for (auto& h : all)
	{
		total += h.bytes;
		std::vector<std::string> names;
		for (u32 i = 0; i < h.depth; ++i) names.push_back(name(h.stack[i], text));
		std::sort(names.begin(), names.end());
		names.erase(std::unique(names.begin(), names.end()), names.end());
		for (auto& n : names) with[n] += h.bytes;
	}
	u64 kinds[3] = {}, big = 0;
	MEMORY_BASIC_INFORMATION m;
	for (char* at = nullptr; VirtualQuery(at, &m, sizeof(m)); at = (char*)m.BaseAddress + m.RegionSize)
		if (m.State == MEM_COMMIT) kinds[m.Type == MEM_PRIVATE ? 0 : m.Type == MEM_MAPPED ? 1 : 2] += m.RegionSize;
	Msg("GRE heap: the game holds %u MB of its own, %u MB of files and %u MB of programs; %u MB are ours", u32(kinds[0] >> 20), u32(kinds[1] >> 20), u32(kinds[2] >> 20), u32(total >> 20));
	{
		// Whole allocations of the system by size and kind of access
		std::map<std::pair<u32, u32>, std::pair<u32, u64>> sizes;
		void* base = nullptr;
		u64 size = 0;
		u32 access = 0;
		const auto close = [&]
		{
			if (!size) return;
			u32 power = 0;
			while (u64(1) << (power + 1) <= size) ++power;
			auto& s = sizes[{access, power}];
			++s.first;
			s.second += size;
		};
		for (char* at = nullptr; VirtualQuery(at, &m, sizeof(m)); at = (char*)m.BaseAddress + m.RegionSize)
		{
			if (m.State != MEM_COMMIT || m.Type != MEM_PRIVATE) continue;
			if (m.AllocationBase != base || m.Protect != access)
			{
				close();
				size = 0;
				base = m.AllocationBase;
				access = m.Protect;
			}
			size += m.RegionSize;
		}
		close();
		for (auto& s : sizes) if (s.second.second > 20 << 20)
			Msg("GRE heap pieces: access %03x, from %u KB: %u pieces, %u MB", s.first.first, u32((u64(1) << s.first.second) >> 10), s.second.first, u32(s.second.second >> 20));
	}
	std::vector<std::pair<std::string, u64>> list(with.begin(), with.end());
	std::sort(list.begin(), list.end(), [](auto& a, auto& b) { return a.second > b.second; });
	for (u32 i = 0; i < list.size() && i < 160 && list[i].second > 8 << 20; ++i) Msg("GRE heap: %6u MB %.120s", u32(list[i].second >> 20), list[i].first.c_str());
	for (u32 i = 0; i < all.size() && i < 40; ++i)
	{
		string4096 line = "";
		for (u32 k = 0; k < all[i].depth && k < 14; ++k)
		{
			name(all[i].stack[k], text);
			text[60] = 0;
			xr_strcat(line, text);
			xr_strcat(line, " < ");
		}
		Msg("GRE heap way: %5u MB in %u: %s", u32(all[i].bytes >> 20), all[i].calls, line);
	}
	GammaSampler::unlock();
}
}

void taken(void* p, size_t size)
{
	if (inside || !p || (left -= s64(size)) > 0) return;
	inside = true;
	const u64 bytes = u64(Step - left);
	left = Step;
	Held h;
	ULONG hash = 0;
	h.depth = RtlCaptureStackBackTrace(2, Depth, h.stack, &hash);
	{
		std::lock_guard<std::mutex> lock(guard);
		Held& w = (*ways)[hash];
		if (!w.depth) w = h;
		w.bytes += bytes;
		++w.calls;
		(*pieces)[p] = {u32(hash), bytes};
		++marks[mark(p)];
	}
	inside = false;
}

void given(void* p)
{
	if (inside || !p || !marks[mark(p)]) return;
	inside = true;
	{
		std::lock_guard<std::mutex> lock(guard);
		auto i = pieces->find(p);
		if (i != pieces->end())
		{
			Held& w = (*ways)[i->second.first];
			w.bytes -= i->second.second;
			--w.calls;
			pieces->erase(i);
			--marks[mark(p)];
		}
	}
	inside = false;
}

namespace
{
struct Kept
{
	u8* p;
	u32 size;
	void* stack[Depth];
	u32 depth;
	bool told;
};
constexpr u32 Room = 40000;
Kept* kept; // a ring
u32 keptAt = 0;
std::mutex keptGuard;

void look(Kept& k)
{
	if (!k.p || k.told) return;
	for (u32 i = 0; i + 4 <= k.size; i += 4)
	{
		const u32 value = *(u32*)(k.p + i);
		if (value == 0xDDDDDDDD) continue;
		k.told = true;
		string4096 line = "";
		char text[256];
		GammaSampler::lock();
		for (u32 n = 0; n < k.depth && n < 16; ++n)
		{
			name(k.stack[n], text);
			text[80] = 0;
			xr_strcat(line, text);
			xr_strcat(line, " < ");
		}
		GammaSampler::unlock();
		Msg("! GRE hold: %u bytes at %p were given back and then written, +%u is %08x. Given back by %s", k.size, k.p, i, value, line);
		return;
	}
}
}

bool held(void* p, size_t size)
{
	if (inside || !p || size + 72 < hold || size > hold + 72) return false;
	inside = true;
	memset(p, 0xDD, size);
	void* old;
	{
		std::lock_guard<std::mutex> lock(keptGuard);
		Kept& k = kept[keptAt++ % Room];
		look(k);
		old = k.p;
		k.p = (u8*)p;
		k.size = u32(size);
		k.told = false;
		ULONG hash;
		k.depth = RtlCaptureStackBackTrace(2, Depth, k.stack, &hash);
	}
	if (old) _aligned_free(old);
	inside = false;
	return true;
}

void start()
{
	if (const char* size = getenv("GRE_HOLD"); size && atoi(size) > 0)
	{
		kept = new Kept[Room]();
		hold = atoi(size);
		std::thread([]
		{
			inside = true;
			for (;;)
			{
				Sleep(500);
				std::lock_guard<std::mutex> lock(keptGuard);
				for (u32 i = 0; i < Room; ++i) look(kept[i]);
			}
		}).detach();
	}
	const char* value = getenv("GRE_HEAP");
	const u32 seconds = value ? atoi(value) : 0;
	if (!seconds) return;
	ways = new std::unordered_map<u32, Held>();
	pieces = new std::unordered_map<void*, std::pair<u32, u64>>();
	on = true;
	std::thread([seconds]
	{
		inside = true;
		for (;;)
		{
			Sleep(seconds * 1000);
			report();
		}
	}).detach();
}
}
