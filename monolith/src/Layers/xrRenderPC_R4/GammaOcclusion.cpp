#include "stdafx.h"
#pragma hdrstop
#include "GammaCompile.h"
#include "GammaOcclusion.h"
#include "GammaFrameLog.h"
#include <d3dcompiler.h>
#include <atomic>
#include <vector>
#include <xmmintrin.h>

namespace GammaOcclusion
{
int enabled = 1;
bool looking = false;

namespace
{
constexpr int Cell = 16; // pixels
constexpr int Group = 8; // small cells in a big one
constexpr int Shots = 4;
constexpr u32 Old = 8; // frames after which a picture is not trusted
constexpr int Widest = 6; // cells; what moves more than that against the background hides nothing
constexpr float Hands = .6f; // metres; the weapon is no wall
constexpr float Open = 1e9f;

const char Shader[] = R"(
Texture2D<float> depth : register(t0);
RWTexture2D<float2> cells : register(u0);
[numthreads(8, 8, 1)] void main(uint3 id : SV_DispatchThreadID)
{
	uint w, h;
	depth.GetDimensions(w, h);
	float far = 0, near = 1;
	[loop] for (uint y = 0; y < 16; ++y)
		[unroll] for (uint x = 0; x < 16; ++x)
		{
			const float d = depth.Load(int3(min(id.xy * 16 + uint2(x, y), uint2(w - 1, h - 1)), 0));
			far = max(far, d);
			near = min(near, d);
		}
	cells[id.xy] = float2(far, near);
})";

struct Shot
{
	ID3D11Texture2D* copy = nullptr;
	Fmatrix full;
	Fvector eye;
	float a, b; // depth to metres
	Fvector2 lens;
	u32 frame = 0;
	bool waiting = false;
};

struct
{
	bool tried = false;
	ID3D11ComputeShader* shader = nullptr;
	ID3D11Texture2D* cells = nullptr;
	ID3D11UnorderedAccessView* write = nullptr;
	Shot shots[Shots];
	u32 next = 0;
} gpu;

int width = 0, height = 0, wide = 0, high = 0;
Shot last; // the picture the values below come from
std::vector<Fvector2> known; // farthest and nearest metres of each cell
struct Map
{
	std::vector<float> fine, coarse;
	Fmatrix full;
};
Map maps[2]; // the grass looks at one from its own thread while the other is filled
std::atomic<const Map*> map{nullptr};
u32 captured = 0;
std::atomic<u32> asked{0}, found{0};
u32 told = 0, frames = 0, late = 0;

bool create(u32 w, u32 h)
{
	auto* d = HW.pDevice;
	ID3DBlob *code = nullptr, *errors = nullptr;
	if (FAILED(GammaCompile(Shader, sizeof(Shader) - 1, "GammaOcclusion", nullptr, nullptr, "main", "cs_5_0",
		D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code, &errors)))
	{
		Msg("! GRE occlusion: %s", errors ? (LPCSTR)errors->GetBufferPointer() : "no shader");
		_RELEASE(errors);
		return false;
	}
	_RELEASE(errors);
	bool ok = SUCCEEDED(d->CreateComputeShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, &gpu.shader));
	_RELEASE(code);
	width = (w + Cell - 1) / Cell;
	height = (h + Cell - 1) / Cell;
	wide = (width + Group - 1) / Group;
	high = (height + Group - 1) / Group;
	D3D11_TEXTURE2D_DESC desc = {};
	desc.Width = width;
	desc.Height = height;
	desc.MipLevels = desc.ArraySize = desc.SampleDesc.Count = 1;
	desc.Format = DXGI_FORMAT_R32G32_FLOAT;
	desc.BindFlags = D3D11_BIND_UNORDERED_ACCESS;
	ok = ok && SUCCEEDED(d->CreateTexture2D(&desc, nullptr, &gpu.cells)) &&
		SUCCEEDED(d->CreateUnorderedAccessView(gpu.cells, nullptr, &gpu.write));
	desc.Usage = D3D11_USAGE_STAGING;
	desc.BindFlags = 0;
	desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
	for (Shot& s : gpu.shots) ok = ok && SUCCEEDED(d->CreateTexture2D(&desc, nullptr, &s.copy));
	if (!ok) Msg("! GRE occlusion: not available on this video card");
	return ok;
}

// The newest picture that has arrived.
void receive()
{
	for (int back = 1; back <= Shots; ++back)
	{
		Shot& s = gpu.shots[(gpu.next + Shots - back) % Shots];
		if (!s.waiting) continue;
		D3D11_MAPPED_SUBRESOURCE m;
		if (FAILED(HW.pContext->Map(s.copy, 0, D3D11_MAP_READ, D3D11_MAP_FLAG_DO_NOT_WAIT, &m))) continue;
		known.resize(width * height);
		for (int y = 0; y < height; ++y)
		{
			const Fvector2* from = (const Fvector2*)((const u8*)m.pData + y * m.RowPitch);
			for (int x = 0; x < width; ++x)
			{
				auto metres = [&](float d) { return d >= 1.f ? Open : s.b / (d - s.a); };
				known[y * width + x].set(metres(from[x].x), metres(from[x].y));
			}
		}
		HW.pContext->Unmap(s.copy, 0);
		last = s;
		// Older ones are of no use now.
		for (Shot& o : gpu.shots) if (o.frame <= s.frame) o.waiting = false;
		return;
	}
}

// An edge at the distance z moves by step / z against what is behind it, so cells near an edge hide less.
void fill(Map& to, float step)
{
	to.full = last.full;
	to.fine.resize(width * height);
	to.coarse.assign(wide * high, 0.f);
	for (int y = 0; y < height; ++y)
	{
		const float ty = (2.f * (y + .5f) / height - 1.f) * last.lens.y;
		for (int x = 0; x < width; ++x)
		{
			const Fvector2& c = known[y * width + x];
			float z = c.x;
			if (c.y < Hands) z = Open;
			else if (z < Open && step > 0)
			{
				const float tx = (2.f * (x + .5f) / width - 1.f) * last.lens.x;
				const float shift = step / c.y * (1.f + tx * tx + ty * ty) * width * .5f / last.lens.x;
				const int r = shift < .1f ? 0 : shift > Widest ? Widest + 1 : iCeil(shift);
				if (r > Widest) z = Open;
				else for (int v = _max(0, y - r); v <= _min(height - 1, y + r); ++v)
					for (int u = _max(0, x - r); u <= _min(width - 1, x + r); ++u) z = _max(z, known[v * width + u].x);
			}
			to.fine[y * width + x] = z;
			float& big = to.coarse[y / Group * wide + x / Group];
			big = _max(big, z);
		}
	}
}
}

void update()
{
	map = nullptr;
	if (!enabled || !gpu.shader || !gpu.write) return;
	receive();
	const bool good = last.frame && Device.dwFrame - last.frame <= Old;
	if (good)
	{
		static int turn = 0;
		turn ^= 1;
		const float moved = last.eye.distance_to(Device.vCameraPosition);
		fill(maps[turn], moved < .0005f ? 0.f : moved * 1.25f);
		map = &maps[turn];
	}
	else ++late;
	++frames;
	if (GammaFrameLog::period > 0 && Device.dwTimeGlobal - told >= u32(GammaFrameLog::period) * 1000)
	{
		told = Device.dwTimeGlobal;
		Msg("GRE occlusion: per frame asked %u, hidden %u, picture %u frames old, without it %u of %u frames",
			asked.exchange(0) / frames, found.exchange(0) / frames, Device.dwFrame - last.frame, late, frames);
		frames = late = 0;
	}
}

void capture()
{
	if (!enabled || captured == Device.dwFrame || Device.m_SecondViewport.IsSVPFrame() || RImplementation.o.dx10_msaa) return;
	captured = Device.dwFrame;
	auto* x = HW.pContext;
	auto& copy = RImplementation.Target->rt_tempzb; // free until the scopes take it later in the frame
	ID3D11Resource* depth = nullptr;
	HW.pBaseZB->GetResource(&depth);
	D3D11_TEXTURE2D_DESC a, b;
	((ID3D11Texture2D*)depth)->GetDesc(&a);
	((ID3D11Texture2D*)copy->pSurface)->GetDesc(&b);
	const bool same = a.Width == b.Width && a.Height == b.Height && a.SampleDesc.Count == b.SampleDesc.Count;
	if (same && gpu.tried && (width != int((a.Width + Cell - 1) / Cell) || height != int((a.Height + Cell - 1) / Cell))) close();
	if (same && !gpu.tried)
	{
		gpu.tried = true;
		if (!create(a.Width, a.Height)) _RELEASE(gpu.shader);
	}
	Shot& s = gpu.shots[gpu.next];
	if (same && gpu.shader && !s.waiting)
	{
		x->CopyResource(copy->pSurface, depth);
		ID3D11ComputeShader* before = nullptr;
		ID3D11ShaderResourceView *view = copy->pTexture->get_SRView(), *none = nullptr, *was = nullptr;
		ID3D11UnorderedAccessView* empty = nullptr;
		x->CSGetShader(&before, nullptr, nullptr);
		x->CSGetShaderResources(0, 1, &was);
		x->CSSetShader(gpu.shader, nullptr, 0);
		x->CSSetShaderResources(0, 1, &view);
		x->CSSetUnorderedAccessViews(0, 1, &gpu.write, nullptr);
		x->Dispatch((width + 7) / 8, (height + 7) / 8, 1);
		x->CSSetUnorderedAccessViews(0, 1, &empty, nullptr);
		x->CSSetShaderResources(0, 1, &none);
		x->CSSetShaderResources(0, 1, &was);
		x->CSSetShader(before, nullptr, 0);
		_RELEASE(before);
		_RELEASE(was);
		x->CopyResource(s.copy, gpu.cells);
		s.full = Device.mFullTransform;
		s.eye = Device.vCameraPosition;
		s.a = Device.mProject._33;
		s.b = Device.mProject._43;
		s.lens.set(1.f / Device.mProject._11, 1.f / Device.mProject._22);
		s.frame = Device.dwFrame;
		s.waiting = true;
		gpu.next = (gpu.next + 1) % Shots;
	}
	_RELEASE(depth);
}

bool hidden(const Fbox& box)
{
	const Map* m = map;
	if (!m) return false;
	asked.fetch_add(1, std::memory_order_relaxed);
	const Fmatrix& f = m->full;
	const __m128 rx = _mm_loadu_ps(&f._11), ry = _mm_loadu_ps(&f._21), rz = _mm_loadu_ps(&f._31), rw = _mm_loadu_ps(&f._41);
	const __m128 xs[2] = {_mm_mul_ps(rx, _mm_set1_ps(box.min.x)), _mm_mul_ps(rx, _mm_set1_ps(box.max.x))};
	const __m128 ys[2] = {_mm_mul_ps(ry, _mm_set1_ps(box.min.y)), _mm_mul_ps(ry, _mm_set1_ps(box.max.y))};
	const __m128 zs[2] = {_mm_add_ps(rw, _mm_mul_ps(rz, _mm_set1_ps(box.min.z))), _mm_add_ps(rw, _mm_mul_ps(rz, _mm_set1_ps(box.max.z)))};
	__m128 low = _mm_set1_ps(1e9f), high_ = _mm_set1_ps(-1e9f);
	float near_ = 1e9f;
	for (int i = 0; i < 8; ++i)
	{
		const __m128 p = _mm_add_ps(_mm_add_ps(xs[i & 1], ys[i >> 1 & 1]), zs[i >> 2]);
		const __m128 w = _mm_shuffle_ps(p, p, _MM_SHUFFLE(3, 3, 3, 3));
		const float away = _mm_cvtss_f32(w);
		if (away < .3f) return false;
		near_ = _min(near_, away);
		const __m128 s = _mm_div_ps(p, w);
		low = _mm_min_ps(low, s);
		high_ = _mm_max_ps(high_, s);
	}
	float a[4], b[4];
	_mm_storeu_ps(a, low);
	_mm_storeu_ps(b, high_);
	// Nothing is known outside the picture.
	if (a[0] < -1.f || a[1] < -1.f || b[0] > 1.f || b[1] > 1.f) return false;
	const int x0 = _min(int((a[0] * .5f + .5f) * width), width - 1), x1 = _min(int((b[0] * .5f + .5f) * width), width - 1);
	const int y0 = _min(int((.5f - b[1] * .5f) * height), height - 1), y1 = _min(int((.5f - a[1] * .5f) * height), height - 1);
	const float limit = near_ * .998f - .05f;
	for (int v = y0 / Group; v <= y1 / Group; ++v)
		for (int u = x0 / Group; u <= x1 / Group; ++u)
		{
			if (m->coarse[v * wide + u] < limit) continue;
			for (int y = _max(y0, v * Group); y <= _min(y1, v * Group + Group - 1); ++y)
				for (int x = _max(x0, u * Group); x <= _min(x1, u * Group + Group - 1); ++x)
					if (m->fine[y * width + x] >= limit) return false;
		}
	found.fetch_add(1, std::memory_order_relaxed);
	return true;
}

void close()
{
	map = nullptr;
	last.frame = 0;
	_RELEASE(gpu.shader);
	_RELEASE(gpu.write);
	_RELEASE(gpu.cells);
	for (Shot& s : gpu.shots)
	{
		_RELEASE(s.copy);
		s.waiting = false;
		s.frame = 0;
	}
	gpu.next = 0;
	gpu.tried = false;
}
}
