#include "stdafx.h"
#include "GammaFrameLog.h"

int GammaFrameLog::period = 0;

namespace
{
const u32 kRing = 6, kMarks = 512;

struct Part
{
	const char* name;
	double cpu, gpu;
	u64 calls, polys;
};

struct Frame
{
	ID3D11Query* disjoint = nullptr;
	ID3D11Query* stamps[kMarks + 1] = {};
	u32 parts[kMarks] = {};
	u32 count = 0;
	bool sent = false;
};

Frame ring[kRing];
xr_vector<Part> parts;
u32 head = 0, frames = 0, gpuFrames = 0;
bool active = false;
s64 lastTick = 0, windowTick = 0, renderStart = 0, frequency = 0;
double renderTotal = 0;
u32 lastCalls = 0, lastPolys = 0;

s64 tick()
{
	LARGE_INTEGER t;
	QueryPerformanceCounter(&t);
	return t.QuadPart;
}

double ms(s64 t) { return double(t) * 1000. / double(frequency); }

u32 find(const char* name)
{
	for (u32 i = 0; i < parts.size(); i++) if (parts[i].name == name || !xr_strcmp(parts[i].name, name)) return i;
	Part p = {name, 0, 0, 0, 0};
	parts.push_back(p);
	return parts.size() - 1;
}

bool create(Frame& f)
{
	if (f.disjoint) return true;
	D3D11_QUERY_DESC d = {D3D11_QUERY_TIMESTAMP, 0};
	for (ID3D11Query*& q : f.stamps) if (!q && FAILED(HW.pDevice->CreateQuery(&d, &q))) return false;
	d.Query = D3D11_QUERY_TIMESTAMP_DISJOINT;
	return SUCCEEDED(HW.pDevice->CreateQuery(&d, &f.disjoint));
}

// Results of an older frame. Never waits for the video card.
void collect(Frame& f)
{
	if (!f.sent) return;
	f.sent = false;
	D3D11_QUERY_DATA_TIMESTAMP_DISJOINT rate;
	if (HW.pContext->GetData(f.disjoint, &rate, sizeof(rate), D3D11_ASYNC_GETDATA_DONOTFLUSH) != S_OK || rate.Disjoint) return;
	u64 t[kMarks + 1];
	for (u32 i = 0; i <= f.count; i++)
		if (HW.pContext->GetData(f.stamps[i], &t[i], sizeof(u64), D3D11_ASYNC_GETDATA_DONOTFLUSH) != S_OK) return;
	for (u32 i = 0; i < f.count; i++) parts[f.parts[i]].gpu += double(t[i + 1] - t[i]) * 1000. / double(rate.Frequency);
	gpuFrames++;
}

void close(s64 now)
{
	Frame& f = ring[head];
	if (!f.count) return;
	Part& p = parts[f.parts[f.count - 1]];
	p.cpu += ms(now - lastTick);
	p.calls += RCache.stat.calls - lastCalls;
	p.polys += RCache.stat.polys - lastPolys;
}

void report(s64 now)
{
	const double seconds = ms(now - windowTick) / 1000., n = double(_max(frames, 1u)), g = double(_max(gpuFrames, 1u));
	const Fvector& c = Device.vCameraPosition;
	double gpu = 0;
	u64 calls = 0;
	for (const Part& p : parts)
	{
		gpu += p.gpu / g;
		calls += p.calls;
	}
	Msg("GRE frame: at %.0f %.0f %.0f fps %.1f frame %.2f ms render cpu %.2f gpu %.2f draws %u", c.x, c.y, c.z,
	    n / seconds, seconds * 1000. / n, renderTotal / n, gpu, u32(calls / _max(frames, 1u)));
	for (const Part& p : parts)
		Msg("GRE frame:   %-14s cpu %6.2f gpu %6.2f draws %5u tris %7u", p.name, p.cpu / n, p.gpu / g,
		    u32(p.calls / _max(frames, 1u)), u32(p.polys / _max(frames, 1u)));
	for (Part& p : parts)
	{
		p.cpu = p.gpu = 0;
		p.calls = p.polys = 0;
	}
	frames = gpuFrames = 0;
	renderTotal = 0;
	windowTick = now;
}
}

void GammaFrameLog::begin()
{
	active = false;
	if (period <= 0) return;
	if (!frequency)
	{
		LARGE_INTEGER f;
		QueryPerformanceFrequency(&f);
		frequency = f.QuadPart;
	}
	const s64 now = tick();
	// Loading or a menu lay between the frames.
	if (!renderStart || ms(now - renderStart) > 1000.)
	{
		windowTick = now;
		frames = gpuFrames = 0;
		renderTotal = 0;
		for (Part& p : parts)
		{
			p.cpu = p.gpu = 0;
			p.calls = p.polys = 0;
		}
	}
	renderStart = now;
	head = (head + 1) % kRing;
	Frame& f = ring[head];
	if (!create(f)) return;
	collect(f);
	f.count = 0;
	HW.pContext->Begin(f.disjoint);
	active = true;
}

void GammaFrameLog::mark(const char* part)
{
	if (!active) return;
	Frame& f = ring[head];
	if (f.count >= kMarks) return;
	const s64 now = tick();
	close(now);
	HW.pContext->End(f.stamps[f.count]);
	f.parts[f.count++] = find(part);
	lastTick = now;
	lastCalls = RCache.stat.calls;
	lastPolys = RCache.stat.polys;
}

void GammaFrameLog::end()
{
	if (!active) return;
	active = false;
	const s64 now = tick();
	close(now);
	Frame& f = ring[head];
	HW.pContext->End(f.stamps[f.count]);
	HW.pContext->End(f.disjoint);
	f.sent = f.count > 0;
	renderTotal += ms(now - renderStart);
	frames++;
	if (ms(now - windowTick) >= period * 1000.) report(now);
}

void GammaFrameLog::release()
{
	active = false;
	for (Frame& f : ring)
	{
		_RELEASE(f.disjoint);
		for (ID3D11Query*& q : f.stamps) _RELEASE(q);
		f.sent = false;
	}
}
