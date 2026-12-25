#include "stdafx.h"
#pragma hdrstop
#include "GammaWork.h"
#include <atomic>
#include <condition_variable>
#include <mutex>
#include <thread>

namespace GammaWork
{
namespace
{
struct Crew
{
	std::mutex busy, guard;
	std::condition_variable wake, ready;
	const std::function<void(u32)>* piece = nullptr;
	std::atomic<u32> next{0};
	u32 count = 0, job = 0, inside = 0;

	void pieces()
	{
		for (u32 i = next++; i < count; i = next++) (*piece)(i);
	}

	void work()
	{
		u32 known = 0;
		std::unique_lock<std::mutex> lock(guard);
		for (;;)
		{
			wake.wait(lock, [&] { return piece && job != known; });
			known = job;
			++inside;
			lock.unlock();
			pieces();
			lock.lock();
			if (!--inside) ready.notify_one();
		}
	}

	Crew()
	{
		const u32 cores = std::thread::hardware_concurrency();
		for (u32 i = 0; i < std::min(6u, std::max(cores / 2, 2u) - 1); ++i) std::thread([this] { work(); }).detach();
	}
};
}

void readAhead(const void* from, size_t size)
{
	struct Range { PVOID address; SIZE_T size; };
	using Prefetch = BOOL(WINAPI*)(HANDLE, ULONG_PTR, Range*, ULONG);
	static const auto prefetch = (Prefetch)GetProcAddress(GetModuleHandleA("kernel32.dll"), "PrefetchVirtualMemory");
	if (!prefetch || !size) return;
	// If the file is closed meanwhile, the call only fails
	std::thread([=]
	{
		Range range = {(PVOID)from, size};
		prefetch(GetCurrentProcess(), 1, &range, 0);
	}).detach();
}

void parallel(u32 count, const std::function<void(u32)>& piece)
{
	static Crew& crew = *new Crew; // the threads outlive everything
	if (count < 2 || !crew.busy.try_lock())
	{
		for (u32 i = 0; i < count; ++i) piece(i);
		return;
	}
	{
		std::lock_guard<std::mutex> lock(crew.guard);
		crew.piece = &piece;
		crew.count = count;
		crew.next = 0;
		++crew.job;
	}
	crew.wake.notify_all();
	crew.pieces();
	{
		std::unique_lock<std::mutex> lock(crew.guard);
		crew.ready.wait(lock, [&] { return !crew.inside; });
		crew.piece = nullptr;
	}
	crew.busy.unlock();
}
}
