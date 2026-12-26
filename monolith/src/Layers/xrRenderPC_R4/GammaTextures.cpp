#include "stdafx.h"
#pragma hdrstop
#include "GammaTextures.h"
#include "GammaSmall.h"
#include "GammaMemory.h"
#include "GammaFrameLog.h"
#include "../xrRender/SH_Texture.h"
#include <algorithm>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace GammaTextures
{
int enabled = 1;
int budget = 3000;
int largest = 0;
int needs[4] = {};

struct Entry
{
	enum State { Small, Queued, Loading, Full, Failed };

	CTexture* owner = nullptr; // null when the texture is gone
	std::string name;
	State state = Small;
	bool urgent = false;
	u32 used = 0, smallBytes = 0, fullBytes = 0;
	ID3DBaseTexture* tiny = nullptr;
	ID3DShaderResourceView* smallView = nullptr;
	ID3DBaseTexture* full = nullptr;
	ID3DShaderResourceView* fullView = nullptr;
	bool level = false; // belongs to the immovable world, so its distance is known
	bool whole = false; // stretched over a whole location, never reduced
	u32 real = 0; // largest side of the file
	u32 beside = 0; // when it was last close to the player
	u32 side = 0, asked = 0; // largest side of what is loaded and of what is asked for, 0 is no limit
	ID3DBaseTexture* next = nullptr; // read, but not shown yet
	ID3DShaderResourceView* nextView = nullptr;
	u32 nextBytes = 0, nextSide = 0;

	~Entry()
	{
		_RELEASE(nextView);
		_RELEASE(next);
		_RELEASE(smallView);
		_RELEASE(tiny);
		_RELEASE(fullView);
		_RELEASE(full);
	}
};

namespace
{
using Ref = std::shared_ptr<Entry>;
constexpr u32 SmallSide = 128;
constexpr u32 MiddleSide = 512; // enough for what stands farther than some tens of metres
constexpr u32 KeepNear = 20000; // ms
constexpr u32 Hold = 30000; // ms
constexpr u32 Workers = 2;

thread_local u32 wantSide = 0;
thread_local bool wasReduced = false, wasSkipped = false;
thread_local u32 reducedWidth = 0, reducedHeight = 0;

std::mutex guard;
std::condition_variable wake;
std::vector<Ref> entries;
std::deque<Ref> queue;
u32 reading = 0;
std::vector<Ref> done;
std::vector<std::thread> threads;
bool stopping = false;
u64 fullBytes = 0, peakBytes = 0;
u32 allowed = 3000; // MB now, the budget or less when the card is short of memory
u32 cap = 0, tight = 0, loose = 0; // the largest side of all when even the seen textures do not fit, since when
u32 reads = 0, drops = 0, reported = 0, frame = 0;
u32 clock = 1, last = 0; // stands still while the world is not drawn, so that a pause drops nothing
bool seen = false;

// The side a texture should have now, 0 is the whole of it.
u32 fitting(const Entry& e, bool afar)
{
	if (e.whole) return 0;
	const u32 side = e.level && afar ? MiddleSide : 0;
	const u32 most = cap && largest ? _min(cap, u32(largest)) : cap + largest; // one of them is nothing
	return most && (!side || most < side) ? most : side;
}

// What the textures of this place would take with other limits.
void count()
{
	u64 bytes[4] = {};
	for (auto& e : entries)
	{
		if (e->state == Entry::Small || e->state == Entry::Failed) continue;
		const u32 most = e->level && !e->whole && clock - e->beside > Hold ? MiddleSide : ~0u;
		for (u32 i = 0; i < 4; ++i)
		{
			const u32 side = _min(e->real, _min(most, i == 3 || e->whole ? ~0u : 512u << i));
			u32 tiny = e->real;
			while (tiny > SmallSide) tiny /= 2;
			const u64 times = tiny ? u64(side) / tiny : 0;
			bytes[i] += times ? _max(times * times * e->smallBytes, u64(e->smallBytes)) : e->fullBytes;
		}
	}
	for (u32 i = 0; i < 4; ++i) needs[i] = int(bytes[i] >> 20);
}

// Follows the memory of the card: sides go down at once when it is short and come back slowly.
void measure(u32 now)
{
	const u64 limit = u64(allowed) << 20;
	if (fullBytes <= limit) tight = now;
	if (fullBytes * 5 >= limit * 2) loose = now; // the next step takes up to four times more
	if (now - tight > 4000 && cap != 256)
	{
		cap = cap ? cap / 2 : largest ? _max(largest / 2, 256) : 1024;
		tight = now;
	}
	else if (cap && now - loose > 10000)
	{
		cap = cap < 1024 && (!largest || cap * 2 < u32(largest)) ? cap * 2 : 0;
		loose = now;
	}
}

bool suits(LPCSTR name)
{
	for (LPCSTR out : {"$", "ui\\", "ui_", "map\\", "internal\\", "shaders\\", "lut", "intro\\", "fonts\\"})
		if (!strnicmp(name, out, strlen(out))) return false;
	return true;
}

void read(Entry& e)
{
	u32 size = 0;
	wantSide = e.asked;
	wasReduced = wasSkipped = false;
	ID3DBaseTexture* surface = RImplementation.texture_load(e.name.c_str(), size, false);
	e.nextSide = wasReduced ? wantSide : 0;
	wantSide = 0;
	ID3DShaderResourceView* view = nullptr;
	if (surface && FAILED(HW.pDevice->CreateShaderResourceView(surface, NULL, &view))) _RELEASE(surface);
	e.next = surface;
	e.nextView = view;
	e.nextBytes = size;
}

// The computer is short of memory, with all its programs: a texture can wait, the game can not go on without the rest
static int awaited = 0; // somebody stands and waits for a texture: it is read at once
bool crowded()
{
	if (awaited) return false;
	MEMORYSTATUSEX m = {sizeof(m)};
	return GlobalMemoryStatusEx(&m) && m.ullAvailPageFile < (400ull << 20);
}

void work()
{
	std::unique_lock<std::mutex> lock(guard);
	for (;;)
	{
		wake.wait(lock, [] { return stopping || !queue.empty(); });
		if (stopping) return;
		if (crowded())
		{
			wake.wait_for(lock, std::chrono::milliseconds(500), [] { return stopping || awaited; });
			continue;
		}
		Ref e = queue.front();
		queue.pop_front();
		if (e->state != Entry::Queued || !e->owner) continue;
		e->state = Entry::Loading;
		++reading;
		lock.unlock();
		read(*e);
		lock.lock();
		--reading;
		done.push_back(e);
		wake.notify_all();
	}
}

void start()
{
	if (!threads.empty()) return;
	stopping = false;
	for (u32 i = 0; i < Workers; ++i) threads.emplace_back(work);
}

// Everything below runs in the main thread with the guard taken.
void publish(const Ref& e)
{
	if (!e->owner)
	{
		_RELEASE(e->nextView);
		_RELEASE(e->next);
		return;
	}
	if (!e->next)
	{
		e->state = e->full ? Entry::Full : Entry::Failed;
		return;
	}
	ID3DBaseTexture* old = e->full;
	ID3DShaderResourceView* oldView = e->fullView;
	if (old) fullBytes -= e->fullBytes;
	e->full = e->next;
	e->fullView = e->nextView;
	e->fullBytes = e->nextBytes;
	e->side = e->nextSide;
	e->next = nullptr;
	e->nextView = nullptr;
	e->urgent = false;
	e->state = Entry::Full;
	fullBytes += e->fullBytes;
	peakBytes = std::max(peakBytes, fullBytes);
	++reads;
	e->owner->stream_show(e->full, e->fullView, e->fullBytes);
	_RELEASE(oldView);
	_RELEASE(old);
}

void drop(const Ref& e)
{
	e->owner->stream_show(e->tiny, e->smallView, e->smallBytes);
	_RELEASE(e->fullView);
	_RELEASE(e->full);
	fullBytes -= e->fullBytes;
	e->state = Entry::Small;
	++drops;
}

void collect()
{
	for (auto& e : done) publish(e);
	done.clear();
}
}

int first(u32 width, u32 height, u32 mips, bool cube, u32 fileSize)
{
	if (!wantSide) return 0;
	const bool tiny = wantSide == SmallSide;
	if (cube && !tiny) return 0;
	if (cube && mips == 1 && fileSize > 4 * 1024 * 1024)
	{
		wasSkipped = true;
		return 0;
	}
	int level = 0;
	while (level + 1 < int(mips) && std::max(width, height) >> level > wantSide &&
		std::min(width, height) >> (level + 1) >= 4) ++level;
	if (level < (tiny ? 2 : 1)) return 0; // nothing to gain
	wasReduced = true;
	reducedWidth = width;
	reducedHeight = height;
	return level;
}

bool skipped() { return wasSkipped; }

ID3DBaseTexture* ready(LPCSTR file, int lod, u32& size)
{
	if (wantSide != SmallSide) return nullptr;
	const GammaSmall::Found found = GammaSmall::find(file, lod);
	if (!found.surface) return nullptr;
	wasReduced = true;
	reducedWidth = found.width;
	reducedHeight = found.height;
	size = found.bytes;
	return found.surface;
}

void made(LPCSTR file, int lod, IReader& dds, ID3DBaseTexture* surface, u32 size)
{
	static const bool tell = !!getenv("GRE_SAMPLER");
	if (tell && wantSide == SmallSide)
	{
		const u32* head = (const u32*)dds.pointer();
		Msg("GRE missed: %u kb %ux%u levels %u format %c%c%c%c %u reduced %d %s", dds.length() / 1024, head[4], head[3], head[7],
			head[21] ? char(head[21]) : '-', head[21] ? char(head[21] >> 8) : '-', head[21] ? char(head[21] >> 16) : '-', head[21] ? char(head[21] >> 24) : '-',
			head[21] == MAKEFOURCC('D', 'X', '1', '0') ? head[32] : 0, wasReduced, file);
	}
	if (wantSide == SmallSide && wasReduced)
		GammaSmall::keep(file, lod, dds.pointer(), dds.length(), surface, reducedWidth, reducedHeight, size);
}

ID3DBaseTexture* load(CTexture& texture, LPCSTR name, u32& size, bool& taken)
{
	taken = false;
	if (!enabled || !suits(name)) return RImplementation.texture_load(name, size, true);
	wantSide = SmallSide;
	wasReduced = wasSkipped = false;
	ID3DBaseTexture* surface = RImplementation.texture_load(name, size, false);
	wantSide = 0;
	if (!wasReduced && !wasSkipped) return surface;

	auto e = std::make_shared<Entry>();
	e->owner = &texture;
	e->name = name;
	e->smallBytes = size;
	e->whole = strstr(name, "lmap") || strstr(name, "level_lods") || strstr(name, "terrain");
	e->tiny = surface;
	if (surface)
	{
		surface->AddRef(); // one for the texture, one to come back to
		CHK_DX(HW.pDevice->CreateShaderResourceView(surface, NULL, &e->smallView));
	}
	e->real = wasReduced ? std::max(reducedWidth, reducedHeight) : 0;
	texture.stream = e;
	texture.stream_size(wasReduced ? reducedWidth : 0, reducedHeight);
	taken = true;
	std::lock_guard<std::mutex> lock(guard);
	entries.push_back(e);
	start();
	return surface;
}

void forget(CTexture& texture)
{
	Ref e;
	e.swap(texture.stream);
	if (!e) return;
	std::lock_guard<std::mutex> lock(guard);
	if (e->full) fullBytes -= e->fullBytes;
	e->owner = nullptr;
}

void use(CTexture& texture)
{
	Entry& e = *texture.stream;
	seen = true;
	e.used = clock;
	const u32 side = fitting(e, !e.beside || e.used - e.beside > KeepNear);
	const auto enough = [&] { return e.state == Entry::Full && (!e.side || (side && e.side >= side)); };
	if (enough() || e.state == Entry::Loading || e.state == Entry::Failed) return;
	if (e.state == Entry::Queued && e.urgent && (!e.asked || (side && e.asked >= side))) return;
	{
		std::lock_guard<std::mutex> lock(guard);
		if (e.state == Entry::Loading || e.state == Entry::Failed) return;
		e.asked = side;
		// What is on the screen goes before what is only near.
		e.urgent = true;
		e.state = Entry::Queued;
		queue.push_front(texture.stream);
	}
	wake.notify_one();
}

void still(CTexture& texture) { texture.stream->level = true; }

void prepare(CTexture& texture, bool beside)
{
	Entry& e = *texture.stream;
	const u32 now = clock, side = beside || e.whole ? fitting(e, false) : _min(fitting(e, false) - 1, MiddleSide - 1) + 1; // 0 turns into the largest number
	if (beside) e.beside = now;
	if (e.full) e.used = now;
	if (e.full && (!e.side || (side && e.side >= side))) return;
	if (e.state != Entry::Small && e.state != Entry::Full && !(e.state == Entry::Queued && e.asked && (!side || e.asked < side))) return;
	{
		std::lock_guard<std::mutex> lock(guard);
		if (e.state == Entry::Loading || e.state == Entry::Failed) return;
		if (fullBytes > (u64(allowed) << 20) * (side ? 19 : 18) / 20) return;
		e.asked = side;
		if (e.state == Entry::Queued) return;
		e.used = now;
		e.urgent = false;
		e.state = Entry::Queued;
		queue.push_back(texture.stream);
	}
	wake.notify_one();
}

bool need(CTexture& texture, bool wait)
{
	if (!texture.stream) return true;
	use(texture);
	Ref e = texture.stream;
	std::unique_lock<std::mutex> lock(guard);
	if (wait && (e->state == Entry::Queued || e->state == Entry::Loading))
	{
		++awaited;
		wake.notify_all();
		wake.wait(lock, [&] { return std::find(done.begin(), done.end(), e) != done.end(); });
		--awaited;
		collect();
	}
	return e->full || e->tiny;
}

void update()
{
	if (frame == Device.dwFrame) return;
	frame = Device.dwFrame;
	std::lock_guard<std::mutex> lock(guard);
	collect();
	const u32 time = Device.dwTimeContinual, now = seen ? clock += time - last : clock;
	last = time;
	if (frame % 16 == 0 && seen)
	{
		allowed = GammaMemory::textures(budget, fullBytes);
		entries.erase(std::remove_if(entries.begin(), entries.end(), [](auto& e) { return !e->owner; }), entries.end());
		measure(now);
		if (frame % 64 == 0) count();
		const u64 limit = u64(allowed) << 20;
		std::vector<Ref> full;
		u32 lowered = 0;
		for (auto& e : entries)
		{
			if (e->state != Entry::Full) continue;
			if (now - e->used > Hold) drop(e);
			else if (const u32 side = fitting(*e, now - e->beside > Hold);
				side && (!e->side || e->side > side) && e->fullBytes > 512 * 1024 && lowered < (cap || largest ? 16u : 4u))
			{
				// Seen, but only from afar, or the card is short of memory.
				++lowered;
				e->asked = side;
				e->urgent = false;
				e->state = Entry::Queued;
				queue.push_back(e);
			}
			else if (now - e->used > 1000) full.push_back(e);
		}
		if (fullBytes > limit)
		{
			std::sort(full.begin(), full.end(), [](auto& a, auto& b) { return a->used < b->used; });
			for (auto& e : full)
			{
				if (fullBytes <= limit) break;
				drop(e);
			}
		}
		if (lowered) wake.notify_all();
	}
	seen = false;
	if (GammaFrameLog::period > 0 && time - reported >= u32(GammaFrameLog::period) * 1000)
	{
		reported = time;
		u64 tiny = 0;
		for (auto& e : entries) tiny += e->smallBytes;
		Msg("GRE textures: full %u MB, peak %u, tiny %u MB for %u textures, waiting %u, read %u, dropped %u, sides up to %u; needs %d %d %d %d",
			u32(fullBytes >> 20), u32(peakBytes >> 20), u32(tiny >> 20), u32(entries.size()), u32(queue.size()), reads, drops, cap, needs[0], needs[1], needs[2], needs[3]);
		reads = drops = 0;
	}
}

void catchUp(u32 milliseconds)
{
	std::unique_lock<std::mutex> lock(guard);
	wake.wait_for(lock, std::chrono::milliseconds(milliseconds), [] { return queue.empty() && !reading; });
}

void close()
{
	{
		std::lock_guard<std::mutex> lock(guard);
		stopping = true;
		queue.clear();
	}
	wake.notify_all();
	for (auto& t : threads) t.join();
	threads.clear();
	done.clear();
	entries.clear();
	GammaSmall::close();
}
}
