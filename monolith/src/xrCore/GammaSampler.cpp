#include "stdafx.h"
#pragma hdrstop
#include "GammaSampler.h"
#include <dbghelp.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <map>
#include <thread>
#include <unordered_map>
#include <vector>
#include <string>
#include <sstream>
#pragma comment(lib, "dbghelp.lib")

namespace
{
constexpr u32 Depth = 64;

struct Count
{
	u32 own = 0, with = 0;
};

// Where the thread is now and who called it. Nothing here may allocate: the thread may hold the heap.
u32 look(HANDLE thread, u64* to)
{
	CONTEXT c;
	c.ContextFlags = CONTEXT_FULL;
	if (!GetThreadContext(thread, &c)) return 0;
	u32 n = 0;
	__try
	{
		while (n < Depth && c.Rip)
		{
			DWORD64 base = 0, frame = 0;
			PVOID data = nullptr;
			auto* f = RtlLookupFunctionEntry(c.Rip, &base, nullptr);
			to[n++] = f ? base + f->BeginAddress : 1;
			if (f)
				RtlVirtualUnwind(UNW_FLAG_NHANDLER, base, c.Rip, f, &c, &data, &frame, nullptr);
			else
			{
				c.Rip = *(u64*)c.Rsp;
				c.Rsp += 8;
			}
		}
	}
	__except (EXCEPTION_EXECUTE_HANDLER)
	{
	}
	return n;
}

xrCriticalSection symbols; // the library of symbols knows only one thread at a time
std::atomic<u32> frames{0};
std::atomic<bool> lastLong{false};

void work(HANDLE thread, u32 seconds, LPCSTR name)
{
	const HANDLE self = GetCurrentProcess();
	GammaSampler::lock();
	GammaSampler::unlock();
	// GRE_INSIDE=A::a,B::b shows the shares inside of those functions only
	std::vector<std::pair<std::string, u64>> rooms;
	if (const char* names = getenv("GRE_INSIDE"))
	{
		symbols.Enter();
		std::stringstream all(names);
		for (std::string one; std::getline(all, one, ',');)
		{
			alignas(SYMBOL_INFO) char memory[sizeof(SYMBOL_INFO) + 256] = {};
			auto* s = (SYMBOL_INFO*)memory;
			s->SizeOfStruct = sizeof(SYMBOL_INFO);
			s->MaxNameLen = 255;
			if (SymFromName(self, one.c_str(), s)) rooms.push_back({one, s->Address});
			else Msg("! GRE inside: no %s", one.c_str());
		}
		symbols.Leave();
	}
	u64 scripts = 0;
	if (!strcmp(name, "main"))
	{
		symbols.Enter();
		alignas(SYMBOL_INFO) char memory[sizeof(SYMBOL_INFO) + 256] = {};
		auto* s = (SYMBOL_INFO*)memory;
		s->SizeOfStruct = sizeof(SYMBOL_INFO);
		s->MaxNameLen = 255;
		if (SymFromName(self, "lua_pcall", s)) scripts = s->Address;
		symbols.Leave();
	}
	for (;;)
	{
		std::vector<std::unordered_map<u64, u32>> inside(rooms.size());
		std::unordered_map<u64, Count> found;
		std::map<std::array<u64, 9>, u32> ways; // the last calls together
		u32 total = 0;
		std::vector<std::vector<u64>> now; // stacks of the frame that is still going on
		std::unordered_map<u64, u32> slow;
		u32 slowTotal = 0, frame = frames;
		for (const u32 until = GetTickCount() + seconds * 1000; GetTickCount() < until;)
		{
			Sleep(2);
			u64 stack[Depth];
			if (SuspendThread(thread) == DWORD(-1)) return;
			const u32 n = look(thread, stack);
			if (GammaSampler::script && scripts && std::find(stack, stack + n, scripts) != stack + n) GammaSampler::script();
			ResumeThread(thread);
			if (!n) continue;
			if (const u32 next = frames; next != frame)
			{
				if (lastLong)
					for (auto& s : now)
					{
						++slowTotal;
						std::sort(s.begin(), s.end());
						s.erase(std::unique(s.begin(), s.end()), s.end());
						for (const u64 at : s) ++slow[at];
					}
				now.clear();
				frame = next;
			}
			now.emplace_back(stack, stack + n);
			++total;
			++found[stack[0]].own;
			std::array<u64, 9> way{};
			for (u32 i = 0; i < n && i < way.size(); ++i) way[i] = stack[i];
			++ways[way];
			std::sort(stack, stack + n);
			for (u32 i = 0; i < n; ++i)
				if (!i || stack[i] != stack[i - 1]) ++found[stack[i]].with;
			for (u32 r = 0; r < rooms.size(); ++r)
				if (std::binary_search(stack, stack + n, rooms[r].second))
					for (u32 i = 0; i < n; ++i)
						if (!i || stack[i] != stack[i - 1]) ++inside[r][stack[i]];
		}
		std::vector<std::pair<u64, Count>> list(found.begin(), found.end());
		std::sort(list.begin(), list.end(), [](const auto& a, const auto& b) { return a.second.with > b.second.with; });
		symbols.Enter();
		Msg("GRE sampler: %s, %u samples in %u s", name, total, seconds);
		for (u32 i = 0; i < list.size() && i < 130 && list[i].second.with * 200 > total; ++i)
		{
			alignas(SYMBOL_INFO) char memory[sizeof(SYMBOL_INFO) + 256] = {};
			auto* s = (SYMBOL_INFO*)memory;
			s->SizeOfStruct = sizeof(SYMBOL_INFO);
			s->MaxNameLen = 255;
			DWORD64 away = 0;
			if (list[i].first == 1 || !SymFromAddr(self, list[i].first, &away, s)) xr_strcpy(s->Name, 255, "scripts or unknown");
			Msg("GRE sampler: %5.1f%% own %5.1f%% %.110s", 100.f * list[i].second.with / total, 100.f * list[i].second.own / total, s->Name);
		}
		for (u32 r = 0; r < rooms.size(); ++r)
		{
			const u32 whole = inside[r][rooms[r].second];
			std::vector<std::pair<u64, u32>> parts(inside[r].begin(), inside[r].end());
			std::sort(parts.begin(), parts.end(), [](const auto& a, const auto& b) { return a.second > b.second; });
			Msg("GRE inside: %s %s, %.1f%% of all", name, rooms[r].first.c_str(), 100.f * whole / std::max(1u, total));
			for (u32 i = 0; i < parts.size() && i < 110 && parts[i].second * 100 > whole; ++i)
			{
				alignas(SYMBOL_INFO) char memory[sizeof(SYMBOL_INFO) + 256] = {};
				auto* s = (SYMBOL_INFO*)memory;
				s->SizeOfStruct = sizeof(SYMBOL_INFO);
				s->MaxNameLen = 255;
				DWORD64 away = 0;
				if (parts[i].first != 1 && SymFromAddr(self, parts[i].first, &away, s))
					Msg("GRE inside: %5.1f%% %.120s", 100.f * parts[i].second / whole, s->Name);
			}
		}
		std::vector<std::pair<u64, u32>> slowest(slow.begin(), slow.end());
		std::sort(slowest.begin(), slowest.end(), [](const auto& a, const auto& b) { return a.second > b.second; });
		Msg("GRE slow: %s, %u samples in long frames", name, slowTotal);
		for (u32 i = 0; i < slowest.size() && i < 140 && slowest[i].second * 100 > slowTotal; ++i)
		{
			alignas(SYMBOL_INFO) char memory[sizeof(SYMBOL_INFO) + 256] = {};
			auto* s = (SYMBOL_INFO*)memory;
			s->SizeOfStruct = sizeof(SYMBOL_INFO);
			s->MaxNameLen = 255;
			DWORD64 away = 0;
			if (slowest[i].first == 1 || !SymFromAddr(self, slowest[i].first, &away, s)) xr_strcpy(s->Name, 255, "scripts or unknown");
			Msg("GRE slow: %5.1f%% %.110s", 100.f * slowest[i].second / slowTotal, s->Name);
		}
		std::vector<std::pair<std::array<u64, 9>, u32>> often(ways.begin(), ways.end());
		std::sort(often.begin(), often.end(), [](const auto& a, const auto& b) { return a.second > b.second; });
		for (u32 i = 0; i < often.size() && i < 25; ++i)
		{
			string4096 text = "";
			for (const u64 at : often[i].first)
			{
				alignas(SYMBOL_INFO) char memory[sizeof(SYMBOL_INFO) + 64] = {};
				auto* s = (SYMBOL_INFO*)memory;
				s->SizeOfStruct = sizeof(SYMBOL_INFO);
				s->MaxNameLen = 63;
				DWORD64 away = 0;
				if (at < 2 || !SymFromAddr(self, at, &away, s)) xr_strcpy(s->Name, 63, at ? "?" : "");
				xr_strcat(text, s->Name);
				xr_strcat(text, " < ");
			}
			Msg("GRE ways: %s %5.1f%% %s", name, 100.f * often[i].second / total, text);
		}
		symbols.Leave();
		FlushLog(); // a game that hangs would not write it itself
	}
}
}

void GammaSampler::lock()
{
	symbols.Enter();
	static bool ready = false;
	if (ready) return;
	SymSetOptions(SYMOPT_UNDNAME | SYMOPT_DEFERRED_LOADS);
	SymInitialize(GetCurrentProcess(), nullptr, TRUE);
	ready = true;
}

void GammaSampler::unlock() { symbols.Leave(); }

void GammaSampler::frame(float ms)
{
	lastLong = ms > 50.f;
	++frames;
}

void GammaSampler::start(LPCSTR name)
{
	const char* value = getenv("GRE_SAMPLER");
	const u32 seconds = value ? atoi(value) : 0;
	if (!seconds) return;
	HANDLE thread = nullptr;
	if (DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &thread, THREAD_ALL_ACCESS, FALSE, 0))
		std::thread(work, thread, seconds, name).detach();
}

void (*GammaSampler::script)() = nullptr;
bool GammaSampler::active()
{
	static const bool on = getenv("GRE_SAMPLER") != nullptr;
	return on;
}

GammaSampler::Part::Part(LPCSTR name) : name(name), from(CPU::QPC()) {}

GammaSampler::Part::~Part()
{
	if (!active()) return;
	const float ms = float(CPU::QPC() - from) * 1000.f / float(CPU::qpc_freq);
	static std::atomic<u32> said{0};
	if (ms > 15.f && said++ < 400) Msg("GRE long part: %s %.0f ms", name, ms);
}
