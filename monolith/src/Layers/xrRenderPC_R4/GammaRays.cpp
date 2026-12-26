#include "stdafx.h"
#pragma hdrstop
#include "GammaRays.h"
#include "GammaRays.bytecode.h"
#include "GammaRaysShader.h"
#include "GammaCompile.h"
#include "GammaFrameLog.h"
#include "GammaGeometry.h"
#include "GammaKeepState.h"
#include "../xrRender/FSkinned.h"
#include "../../xrCDB/ISpatial.h"
#include "../../xrEngine/irenderable.h"
#include "../../xrCore/GammaTables.h"
#include "../../xrEngine/igame_level.h"
#include "../../xrEngine/igame_persistent.h"
#include "../../xrEngine/environment.h"
#include <d3d11_4.h>
#include <d3d12.h>
#include <dxgi1_4.h>
#include <d3dcompiler.h>
#include <atomic>
#include <condition_variable>
#include <map>
#include <memory>
#include <mutex>
#include <thread>
#include <unordered_map>
#include <vector>

template <class T> class ComPtr // wrl does not go with the Windows version the engine is built for
{
	T* p = nullptr;
public:
	ComPtr() = default;
	ComPtr(std::nullptr_t) {}
	ComPtr(const ComPtr& o) : p(o.p) { if (p) p->AddRef(); }
	ComPtr(ComPtr&& o) noexcept : p(o.p) { o.p = nullptr; }
	~ComPtr() { Reset(); }
	ComPtr& operator=(ComPtr o) { std::swap(p, o.p); return *this; }
	void Reset() { if (T* old = p) { p = nullptr; old->Release(); } }
	void Attach(T* o) { Reset(); p = o; }
	T* Get() const { return p; }
	T* operator->() const { return p; }
	explicit operator bool() const { return p != nullptr; }
	T* const* GetAddressOf() const { return &p; }
	T** operator&() { Reset(); return &p; }
};
extern Fvector4 ps_ssfx_sss_quality;

void PoseForRays(CKinematics& body, const Fmatrix& place, float away);

namespace GammaRays
{
bool recording = false;
int mode = 0;
int bounces = 2;
float sun = 1.f, light = 1.f, mirrors = 1.f;
float reach = 150.f;
int able = 0;

namespace
{
constexpr u32 Slots = 3, Images = 32, ChunkSlots = 4096, MostInstances = 16384, MostLamps = 48;
constexpr u32 TilesX = 64, TilesY = 32, Tile = 64, SkySide = 64;
enum Pass { RunSun, RunLight, RunMirror, Keep, Smooth, Soft, Remember, RunWater, Bend };
constexpr u32 KeepFor = 15000; // ms without need before a chunk goes

enum Image { Depth, Surface, Motion, Sun, Light, Mirror, Water, SunRaw = 10, SunKept, SunCount = 13, LightRaw = 15, LightKept, LightCount = 18, Spare = 20,
	MirrorRaw, MirrorKept, OldSmall = 24, NowSmall, OldWhole, MirrorCount };

// What the project says, gamma_ray\rays.ltx
float TreeReach, SunSize, Strength, BodyReach;
int forced = -1, paths = 0, MostBodies;
void rules()
{
	static u32 seen = u32(-1);
	if (seen == GammaTables::version) return;
	seen = GammaTables::version;
	GammaTables::File file("rays");
	auto number = [&](LPCSTR key, float usual) { return file && file.ini->line_exist("rays", key) ? file.ini->r_float("rays", key) : usual; };
	forced = int(number("mode", -1));
	paths = int(number("bounces", 0));
	TreeReach = _max(number("tree_reach", 120.f), 0.f);
	MostBodies = int(number("bodies", 48));
	BodyReach = number("body_reach", 60.f);
	SunSize = clampr(number("sun_size", .007f), 0.f, .2f);
	Strength = _max(number("strength", 1.3f), 0.f); // the same as in GammaBounce: how bright the pack lights by the sun
}
int chosen() { return forced < 0 ? mode : forced; }

struct Shared // one picture for both devices
{
	ComPtr<ID3D12Resource> there;
	ComPtr<ID3D11Texture2D> here;
	ComPtr<ID3D11ShaderResourceView> view;
	ComPtr<ID3D11RenderTargetView> target;
};
struct Buffer
{
	ComPtr<ID3D12Resource> gpu;
	u64 size = 0;
	u64 at() const { return gpu->GetGPUVirtualAddress(); }
};
struct Frame
{
	Fvector right; float tanX;
	Fvector up; float tanY;
	Fvector front; u32 frame;
	Fvector eye; u32 bounces;
	Fvector sunDir; float sunSize;
	Fvector sunColour; float reach;
	u32 size[2], small1[2];
	Fvector moved; u32 lamps;
	float pixel[2]; float fresh; u32 whole;
	Fvector frontWas; float pad;
};
struct Lamp
{
	Fvector at; float range;
	Fvector colour; float cone;
	Fvector dir; float pad;
};
struct Slot
{
	ComPtr<ID3D12CommandAllocator> memory;
	Buffer frame, instances;
	u8* mapped = nullptr;
	D3D12_RAYTRACING_INSTANCE_DESC* list = nullptr;
	u64 until = 0;
};

struct
{
	bool tried = false, ready = false;
	ComPtr<ID3D12Device5> device;
	ComPtr<ID3D12CommandQueue> queue;
	ComPtr<ID3D12GraphicsCommandList4> list;
	ComPtr<ID3D12Fence> fence;
	ComPtr<ID3D11Fence> fence11;
	ComPtr<ID3D11Device5> device11;
	ComPtr<ID3D11DeviceContext4> context11;
	ComPtr<ID3D12RootSignature> root;
	ComPtr<ID3D12PipelineState> pass[9];
	ComPtr<ID3D12DescriptorHeap> heap;
	ComPtr<ID3D12QueryHeap> times;
	Buffer timesRead;
	u64 frequency = 1, value = 0;
	u32 step = 0;
	Slot slots[Slots];
	u32 slot = 0;
	Shared shared[7], atlas, sky;
	ComPtr<ID3D12Resource> images[Images];
	u32 width = 0, height = 0;
	Buffer top, scratch;
	// DX11 side
	ComPtr<ID3D11VertexShader> vs;
	ComPtr<ID3D11PixelShader> pack, sunMask, lightOver, corner, skyOver, skinOver;
	ComPtr<ID3D11Buffer> constants;
	ComPtr<ID3D11SamplerState> smooth;
	ComPtr<ID3D11BlendState> plain, add, times11, least;
	ComPtr<ID3D11DepthStencilState> depth;
	ComPtr<ID3D11RasterizerState> raster;
	bool drawn = false, masked = false, wet = false;
	u64 held = 0; // bytes of the world
	float ms = 0;
} gpu;

struct Constants
{
	Fvector4 right, up, front, kind, colour, ambient, size;
} c;

// --- small things of DX12
bool good(HRESULT r, LPCSTR what)
{
	if (SUCCEEDED(r)) return true;
	Msg("! GRE rays: %s (%08x)", what, u32(r));
	return false;
}
Buffer buffer(u64 size, D3D12_HEAP_TYPE type, D3D12_RESOURCE_STATES state, bool writes = false)
{
	Buffer b;
	D3D12_HEAP_PROPERTIES heap = {type};
	D3D12_RESOURCE_DESC d = {};
	d.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
	d.Width = std::max<u64>(size, 256);
	d.Height = d.DepthOrArraySize = d.MipLevels = 1;
	d.SampleDesc.Count = 1;
	d.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
	if (writes) d.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
	if (good(gpu.device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &d, state, nullptr, IID_PPV_ARGS(&b.gpu)), "no memory")) b.size = d.Width;
	return b;
}
D3D12_CPU_DESCRIPTOR_HANDLE descriptor(u32 i)
{
	auto h = gpu.heap->GetCPUDescriptorHandleForHeapStart();
	h.ptr += size_t(i) * gpu.step;
	return h;
}
struct Gone { u64 until; ComPtr<ID3D12Resource> what; int slot; };
std::vector<Gone> gone;
std::vector<u32> freeSlots;
void later(Buffer& b)
{
	if (b.gpu) gone.push_back({gpu.value + 2, b.gpu, -1});
	b = {};
}
void barrier()
{
	D3D12_RESOURCE_BARRIER b = {};
	b.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;
	gpu.list->ResourceBarrier(1, &b);
}

bool share(Shared& s, u32 w, u32 h, DXGI_FORMAT format, int image)
{
	s = {};
	D3D12_HEAP_PROPERTIES heap = {D3D12_HEAP_TYPE_DEFAULT};
	D3D12_RESOURCE_DESC d = {};
	d.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
	d.Width = w;
	d.Height = h;
	d.DepthOrArraySize = d.MipLevels = 1;
	d.Format = format;
	d.SampleDesc.Count = 1;
	d.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET | D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS | D3D12_RESOURCE_FLAG_ALLOW_SIMULTANEOUS_ACCESS;
	if (!good(gpu.device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_SHARED, &d, D3D12_RESOURCE_STATE_COMMON, nullptr, IID_PPV_ARGS(&s.there)), "no shared picture")) return false;
	HANDLE h12 = nullptr;
	if (!good(gpu.device->CreateSharedHandle(s.there.Get(), nullptr, GENERIC_ALL, nullptr, &h12), "no handle")) return false;
	const HRESULT r = gpu.device11->OpenSharedResource1(h12, IID_PPV_ARGS(&s.here));
	CloseHandle(h12);
	if (!good(r, "DX11 does not open the picture")) return false;
	if (!good(HW.pDevice->CreateShaderResourceView(s.here.Get(), nullptr, &s.view), "no view") ||
		!good(HW.pDevice->CreateRenderTargetView(s.here.Get(), nullptr, &s.target), "no target")) return false;
	if (image >= 0) gpu.device->CreateUnorderedAccessView(s.there.Get(), nullptr, nullptr, descriptor(2 + image));
	return true;
}

bool device()
{
	static HMODULE library = LoadLibraryExW(L"d3d12.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
	if (!library) return false;
	auto make = (PFN_D3D12_CREATE_DEVICE)GetProcAddress(library, "D3D12CreateDevice");
	auto pack = (PFN_D3D12_SERIALIZE_ROOT_SIGNATURE)GetProcAddress(library, "D3D12SerializeRootSignature");
	ComPtr<IDXGIDevice> dxgi;
	ComPtr<IDXGIAdapter> adapter;
	if (!make || !pack || FAILED(HW.pDevice->QueryInterface(IID_PPV_ARGS(&dxgi))) || FAILED(dxgi->GetAdapter(&adapter))) return false;
	if (FAILED(HW.pDevice->QueryInterface(IID_PPV_ARGS(&gpu.device11))) || FAILED(HW.pContext->QueryInterface(IID_PPV_ARGS(&gpu.context11)))) return false;
	if (FAILED(make(adapter.Get(), D3D_FEATURE_LEVEL_12_0, IID_PPV_ARGS(&gpu.device)))) return false;
	auto& d = gpu.device;
	D3D12_FEATURE_DATA_D3D12_OPTIONS o = {};
	D3D12_FEATURE_DATA_D3D12_OPTIONS5 o5 = {};
	d->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS, &o, sizeof(o));
	d->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS5, &o5, sizeof(o5));
	if (o5.RaytracingTier < D3D12_RAYTRACING_TIER_1_1 || !o.TypedUAVLoadAdditionalFormats || o.ResourceBindingTier < D3D12_RESOURCE_BINDING_TIER_3) return false;

	D3D12_COMMAND_QUEUE_DESC q = {D3D12_COMMAND_LIST_TYPE_COMPUTE, D3D12_COMMAND_QUEUE_PRIORITY_HIGH};
	if (!good(d->CreateCommandQueue(&q, IID_PPV_ARGS(&gpu.queue)), "no queue")) return false;
	gpu.queue->GetTimestampFrequency(&gpu.frequency);
	for (auto& s : gpu.slots)
	{
		if (!good(d->CreateCommandAllocator(q.Type, IID_PPV_ARGS(&s.memory)), "no list")) return false;
		s.frame = buffer(sizeof(Frame) + 256 + sizeof(Lamp) * MostLamps, D3D12_HEAP_TYPE_UPLOAD, D3D12_RESOURCE_STATE_GENERIC_READ);
		s.instances = buffer(sizeof(D3D12_RAYTRACING_INSTANCE_DESC) * MostInstances, D3D12_HEAP_TYPE_UPLOAD, D3D12_RESOURCE_STATE_GENERIC_READ);
		if (!s.frame.gpu || !s.instances.gpu) return false;
		s.frame.gpu->Map(0, nullptr, (void**)&s.mapped);
		s.instances.gpu->Map(0, nullptr, (void**)&s.list);
	}
	if (!good(d->CreateCommandList(0, q.Type, gpu.slots[0].memory.Get(), nullptr, IID_PPV_ARGS(&gpu.list)), "no list")) return false;
	gpu.list->Close();
	HANDLE h = nullptr;
	if (!good(d->CreateFence(0, D3D12_FENCE_FLAG_SHARED, IID_PPV_ARGS(&gpu.fence)), "no fence") || !good(d->CreateSharedHandle(gpu.fence.Get(), nullptr, GENERIC_ALL, nullptr, &h), "no handle of the fence")) return false;
	const HRESULT opened = gpu.device11->OpenSharedFence(h, IID_PPV_ARGS(&gpu.fence11));
	CloseHandle(h);
	if (!good(opened, "DX11 does not open the fence")) return false;
	D3D12_QUERY_HEAP_DESC t = {D3D12_QUERY_HEAP_TYPE_TIMESTAMP, Slots * 2};
	d->CreateQueryHeap(&t, IID_PPV_ARGS(&gpu.times));
	gpu.timesRead = buffer(Slots * 16, D3D12_HEAP_TYPE_READBACK, D3D12_RESOURCE_STATE_COPY_DEST);

	D3D12_DESCRIPTOR_HEAP_DESC hd = {D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, 2 + Images + ChunkSlots, D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE};
	if (!good(d->CreateDescriptorHeap(&hd, IID_PPV_ARGS(&gpu.heap)), "no descriptors")) return false;
	gpu.step = d->GetDescriptorHandleIncrementSize(hd.Type);
	D3D12_DESCRIPTOR_RANGE own[] = {{D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 2, 2, 0, 0}, {D3D12_DESCRIPTOR_RANGE_TYPE_UAV, Images, 0, 0, 2}};
	D3D12_DESCRIPTOR_RANGE all = {D3D12_DESCRIPTOR_RANGE_TYPE_SRV, ChunkSlots, 0, 1, 0};
	D3D12_ROOT_PARAMETER p[7] = {};
	p[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
	p[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
	p[1].Constants = {1, 0, 6};
	p[2].ParameterType = p[3].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV;
	p[3].Descriptor.ShaderRegister = 1;
	p[4].ParameterType = p[5].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
	p[4].DescriptorTable = {2, own};
	p[5].DescriptorTable = {1, &all};
	p[6].ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV;
	p[6].Descriptor.RegisterSpace = 1;
	D3D12_STATIC_SAMPLER_DESC sampler = {};
	sampler.Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
	sampler.AddressU = sampler.AddressV = sampler.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
	sampler.MaxLOD = 16;
	D3D12_ROOT_SIGNATURE_DESC rd = {7, p, 1, &sampler};
	ComPtr<ID3DBlob> blob, error;
	if (!good(pack(&rd, D3D_ROOT_SIGNATURE_VERSION_1, &blob, &error), error.Get() ? (LPCSTR)error->GetBufferPointer() : "signature")) return false;
	if (!good(d->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(), IID_PPV_ARGS(&gpu.root)), "no signature")) return false;
	const D3D12_SHADER_BYTECODE code[] = {{ray_sunCS, sizeof(ray_sunCS)}, {ray_lightCS, sizeof(ray_lightCS)}, {ray_mirrorCS, sizeof(ray_mirrorCS)}, {ray_keepCS, sizeof(ray_keepCS)},
		{ray_smoothCS, sizeof(ray_smoothCS)}, {ray_softCS, sizeof(ray_softCS)}, {ray_rememberCS, sizeof(ray_rememberCS)}, {ray_waterCS, sizeof(ray_waterCS)}, {ray_bendCS, sizeof(ray_bendCS)}};
	for (int i = 0; i < 9; ++i)
	{
		D3D12_COMPUTE_PIPELINE_STATE_DESC cs = {gpu.root.Get(), code[i]};
		if (!good(d->CreateComputePipelineState(&cs, IID_PPV_ARGS(&gpu.pass[i])), "the shader is refused")) return false;
	}
	if (!share(gpu.atlas, TilesX * Tile, TilesY * Tile, DXGI_FORMAT_R8G8B8A8_UNORM, -1) || !share(gpu.sky, SkySide, SkySide, DXGI_FORMAT_R16G16B16A16_FLOAT, -1)) return false;
	d->CreateShaderResourceView(gpu.atlas.there.Get(), nullptr, descriptor(0));
	d->CreateShaderResourceView(gpu.sky.there.Get(), nullptr, descriptor(1));
	for (u32 i = ChunkSlots; i; --i) freeSlots.push_back(i - 1);
	return true;
}

bool shaders11()
{
	auto* d = HW.pDevice;
	auto build = [](const char* entry, const char* target)
	{
		ID3DBlob *code = nullptr, *errors = nullptr;
		if (FAILED(GammaCompile(GammaRaysDraw, sizeof(GammaRaysDraw) - 1, "GammaRays", nullptr, nullptr, entry, target, D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code, &errors)))
			Msg("! GRE rays: %s", errors ? (LPCSTR)errors->GetBufferPointer() : "not compiled");
		_RELEASE(errors);
		ComPtr<ID3DBlob> b;
		b.Attach(code);
		return b;
	};
	auto v = build("fullVS", "vs_5_0");
	if (!v || FAILED(d->CreateVertexShader(v->GetBufferPointer(), v->GetBufferSize(), nullptr, &gpu.vs))) return false;
	const std::pair<LPCSTR, ComPtr<ID3D11PixelShader>*> all[] = {{"packPS", std::addressof(gpu.pack)}, {"sunPS", std::addressof(gpu.sunMask)}, {"lightPS", std::addressof(gpu.lightOver)}, {"cornerPS", std::addressof(gpu.corner)}, {"skyPS", std::addressof(gpu.skyOver)}, {"skinPS", std::addressof(gpu.skinOver)}};
	for (auto& a : all)
	{
		auto b = build(a.first, "ps_5_0");
		if (!b || FAILED(d->CreatePixelShader(b->GetBufferPointer(), b->GetBufferSize(), nullptr, &*a.second))) return false;
	}
	CD3D11_BUFFER_DESC b(sizeof(Constants), D3D11_BIND_CONSTANT_BUFFER);
	CD3D11_SAMPLER_DESC s(D3D11_DEFAULT);
	bool ok = SUCCEEDED(d->CreateBuffer(&b, nullptr, &gpu.constants)) && SUCCEEDED(d->CreateSamplerState(&s, &gpu.smooth));
	D3D11_BLEND_DESC blend = {};
	auto& r = blend.RenderTarget[0];
	r.RenderTargetWriteMask = 15;
	ok = ok && SUCCEEDED(d->CreateBlendState(&blend, &gpu.plain));
	r.BlendEnable = TRUE;
	r.SrcBlend = r.DestBlend = r.SrcBlendAlpha = r.DestBlendAlpha = D3D11_BLEND_ONE;
	r.BlendOp = r.BlendOpAlpha = D3D11_BLEND_OP_ADD;
	r.RenderTargetWriteMask = 7;
	ok = ok && SUCCEEDED(d->CreateBlendState(&blend, &gpu.add));
	r.SrcBlend = D3D11_BLEND_ZERO;
	r.DestBlend = D3D11_BLEND_SRC_COLOR;
	ok = ok && SUCCEEDED(d->CreateBlendState(&blend, &gpu.times11));
	r.SrcBlend = r.DestBlend = D3D11_BLEND_ONE;
	r.BlendOp = r.BlendOpAlpha = D3D11_BLEND_OP_MIN;
	r.RenderTargetWriteMask = 8;
	ok = ok && SUCCEEDED(d->CreateBlendState(&blend, &gpu.least));
	D3D11_DEPTH_STENCIL_DESC depth = {};
	ok = ok && SUCCEEDED(d->CreateDepthStencilState(&depth, &gpu.depth));
	CD3D11_RASTERIZER_DESC raster(D3D11_DEFAULT);
	raster.CullMode = D3D11_CULL_NONE;
	return ok && SUCCEEDED(d->CreateRasterizerState(&raster, &gpu.raster));
}

bool create()
{
	if (gpu.tried) return gpu.ready;
	gpu.tried = true;
	CTimer watch;
	watch.Start();
	gpu.ready = device() && shaders11();
	able = gpu.ready ? 1 : -1;
	Msg("%s GRE rays: %s, %u ms", gpu.ready ? "*" : "!", gpu.ready ? "ready" : "the card or the system cannot cast rays", watch.GetElapsed_ms());
	return gpu.ready;
}

bool pictures(u32 w, u32 h)
{
	if (gpu.width == w && gpu.height == h) return true;
	if (gpu.fence->GetCompletedValue() < gpu.value) gpu.fence->SetEventOnCompletion(gpu.value, nullptr);
	const u32 a = (w + 1) / 2, b = (h + 1) / 2;
	struct Need { int i; bool half; DXGI_FORMAT f; };
	const Need both[] = {{Depth, false, DXGI_FORMAT_R32_FLOAT}, {Surface, false, DXGI_FORMAT_R16G16B16A16_FLOAT}, {Motion, false, DXGI_FORMAT_R16G16_FLOAT},
		{Sun, false, DXGI_FORMAT_R8_UNORM}, {Light, true, DXGI_FORMAT_R16G16B16A16_FLOAT}, {Mirror, true, DXGI_FORMAT_R16G16B16A16_FLOAT},
		{Water, true, DXGI_FORMAT_R16G16B16A16_FLOAT}};
	for (auto& n : both) if (!share(gpu.shared[n.i], n.half ? a : w, n.half ? b : h, n.f, n.i)) return false;
	constexpr auto F4 = DXGI_FORMAT_R16G16B16A16_FLOAT;
	const Need own[] = {{SunRaw, false, DXGI_FORMAT_R16G16_FLOAT}, {SunKept, false, DXGI_FORMAT_R16G16_FLOAT}, {SunKept + 1, false, DXGI_FORMAT_R16G16_FLOAT},
		{SunCount, false, DXGI_FORMAT_R8_UNORM}, {SunCount + 1, false, DXGI_FORMAT_R8_UNORM}, {LightRaw, true, F4}, {LightKept, true, F4}, {LightKept + 1, true, F4},
		{LightCount, true, DXGI_FORMAT_R8_UNORM}, {LightCount + 1, true, DXGI_FORMAT_R8_UNORM}, {Spare, true, F4}, {MirrorRaw, true, F4}, {MirrorKept, true, F4},
		{MirrorKept + 1, true, F4}, {OldSmall, true, F4}, {NowSmall, true, F4}, {OldWhole, false, F4}, {MirrorCount, true, DXGI_FORMAT_R8_UNORM}, {MirrorCount + 1, true, DXGI_FORMAT_R8_UNORM}};
	for (auto& n : own)
	{
		D3D12_HEAP_PROPERTIES heap = {D3D12_HEAP_TYPE_DEFAULT};
		D3D12_RESOURCE_DESC d = {};
		d.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
		d.Width = n.half ? a : w;
		d.Height = n.half ? b : h;
		d.DepthOrArraySize = d.MipLevels = 1;
		d.Format = n.f;
		d.SampleDesc.Count = 1;
		d.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
		gpu.images[n.i].Reset();
		if (!good(gpu.device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &d, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, nullptr, IID_PPV_ARGS(&gpu.images[n.i])), "no picture")) return false;
		gpu.device->CreateUnorderedAccessView(gpu.images[n.i].Get(), nullptr, nullptr, descriptor(2 + n.i));
	}
	gpu.width = w;
	gpu.height = h;
	return true;
}

// --- what surfaces look like: a small square of each texture lies in one picture
struct Skin { u32 tile = 0; bool leafy = false, glow = false, skip = false, water = false; };
std::unordered_map<Shader*, Skin> skins;
std::unordered_map<CTexture*, u32> tiles;
std::vector<std::pair<ref_texture, u32>> toDraw;
Skin skinOf(Shader* shader)
{
	auto found = skins.find(shader);
	if (found != skins.end()) return found->second;
	Skin s;
	ShaderElement* e = shader ? &*shader->E[SE_R2_NORMAL_HQ] : nullptr;
	s.water = e && !e->passes.empty() && e->flags.isWater;
	if (!e || e->passes.empty() || e->flags.bStrictB2F || e->flags.iPriority > 1 || e->flags.isWater) s.skip = true;
	else
	{
		SPass& pass = *e->passes[0];
		LPCSTR name = pass.ps ? *pass.ps->cName : "";
		s.leafy = strstr(name, "aref") != nullptr;
		s.glow = e->flags.bEmissive || strstr(name, "selflight");
		ref_constant base = pass.constants ? pass.constants->get("s_base") : nullptr;
		CTexture* texture = nullptr;
		if (base && pass.T) for (auto& t : *pass.T) if (t.first == base->samp.index) texture = &*t.second;
		// covers that authors of levels hang over them for baked light, nobody is meant to see them
		if (texture && strstr(*texture->cName, "prop\\prop_fake")) s.skip = true;
		if (texture)
		{
			auto& tile = tiles[texture];
			if (!tile)
			{
				tile = std::min(u32(tiles.size()), TilesX * TilesY - 1); // the first one is for what has no texture
				toDraw.push_back({texture, tile});
			}
			s.tile = tile;
		}
		else s.leafy = false;
	}
	return skins[shader] = s;
}

// --- the world: chunks are read by a thread of their own and given to the card a few in a frame
struct Read
{
	u32 id;
	std::vector<u8> data; // room for the lines of parts, indices, normals and places on textures
	std::vector<Fvector> points;
	u32 indices, normals; // where they begin
};
struct Chunk
{
	enum { Asked, Ready, Built } state = Asked;
	int slot = -1;
	std::unique_ptr<Read> read;
	Buffer data, source; // source is needed only until the shapes are built
	Buffer whole, water; // shapes of a still chunk
	std::vector<Buffer> parts; // shapes of trees
	u32 used = 0, left = 0;
};
std::unordered_map<u32, Chunk> chunks;
std::thread reader;
std::mutex guard;
std::condition_variable wake;
std::vector<u32> asked;
std::vector<std::unique_ptr<Read>> made;
bool leaving = false;
std::vector<std::pair<u32, Fbox>> still; // chunks of the ground and houses
std::unordered_map<u64, std::vector<u32>> woods; // trees by squares
bool known = false, changed = true;
std::vector<GammaGeometry::RayTree> near1; // trees around

void work()
{
	_initialize_cpu_thread();
	SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
	std::vector<u8> vertices, indices;
	std::unique_lock<std::mutex> lock(guard);
	for (;;)
	{
		wake.wait(lock, [] { return leaving || !asked.empty(); });
		if (leaving) return;
		const u32 id = asked.back();
		asked.pop_back();
		lock.unlock();
		GammaGeometry::RayChunk k;
		auto r = std::make_unique<Read>();
		r->id = id;
		if (GammaGeometry::rayChunk(id, k) && GammaGeometry::rayRead(id, vertices, indices))
		{
			u32 normal = 12, place = 24;
			for (auto* e = k.format; e->Stream != 0xff; ++e)
			{
				if (e->Usage == D3DDECLUSAGE_NORMAL) normal = e->Offset;
				if (e->Usage == D3DDECLUSAGE_TEXCOORD && !e->UsageIndex) place = e->Offset;
			}
			const u32 n = k.vertices / k.stride;
			r->indices = u32(k.parts->size()) * 16;
			r->normals = (r->indices + k.indices + 7) & ~7u;
			r->data.resize(r->normals + n * 8);
			CopyMemory(r->data.data() + r->indices, indices.data(), k.indices);
			r->points.resize(n);
			for (u32 i = 0; i < n; ++i)
			{
				const u8* v = vertices.data() + i * k.stride;
				CopyMemory(&r->points[i], v, 12);
				CopyMemory(r->data.data() + r->normals + i * 8, v + normal, 4);
				CopyMemory(r->data.data() + r->normals + i * 8 + 4, v + place, 4);
			}
		}
		lock.lock();
		made.push_back(std::move(r));
	}
}

u64 square(int x, int z) { return u64(u32(x)) << 32 | u32(z); }
constexpr float Square = 32.f;

void learn()
{
	known = true;
	still.clear();
	woods.clear();
	for (u32 i = 0; i < GammaGeometry::rayChunks(); ++i)
	{
		GammaGeometry::RayChunk k;
		if (GammaGeometry::rayChunk(i, k) && !k.trees) still.push_back({i, k.box});
	}
	const auto& trees = GammaGeometry::rayTrees();
	for (u32 i = 0; i < trees.size(); ++i) woods[square(iFloor(trees[i].middle.x / Square), iFloor(trees[i].middle.z / Square))].push_back(i);
	leaving = false;
	reader = std::thread(work);
	Msg("* GRE rays: %u chunks, %u trees", u32(still.size()), u32(trees.size()));
}

float distance(const Fbox& box, const Fvector& eye)
{
	Fvector d;
	d.x = std::max({box.min.x - eye.x, 0.f, eye.x - box.max.x});
	d.y = std::max({box.min.y - eye.y, 0.f, eye.y - box.max.y});
	d.z = std::max({box.min.z - eye.z, 0.f, eye.z - box.max.z});
	return d.magnitude();
}

void drop(Chunk& k)
{
	for (Buffer* b : {&k.data, &k.source, &k.whole, &k.water}) gpu.held -= b->size, later(*b);
	for (auto& p : k.parts) gpu.held -= p.size, later(p);
	if (k.slot >= 0) gone.push_back({gpu.value + 2, nullptr, k.slot});
	changed = true;
}

void around(const Fvector& eye)
{
	static u32 last = 0;
	static Fvector stood = {1e9f, 0, 0};
	const u32 now = Device.dwTimeContinual;
	if (now - last < 200 && stood.distance_to_sqr(eye) < 9.f) return;
	last = now;
	stood = eye;
	std::vector<std::pair<float, u32>> want;
	auto need = [&](u32 id, float away)
	{
		auto it = chunks.find(id);
		if (it != chunks.end()) { it->second.used = now; return; }
		want.push_back({away, id});
	};
	for (auto& s : still)
	{
		const float away = distance(s.second, eye);
		if (away < reach) need(s.first, away);
	}
	const auto& trees = GammaGeometry::rayTrees();
	static std::vector<GammaGeometry::RayTree> seen;
	seen.clear();
	const float far1 = std::min(reach, TreeReach);
	std::unordered_map<u32, float> woodsAway;
	for (int x = iFloor((eye.x - far1) / Square); x <= iFloor((eye.x + far1) / Square); ++x)
		for (int z = iFloor((eye.z - far1) / Square); z <= iFloor((eye.z + far1) / Square); ++z)
		{
			auto it = woods.find(square(x, z));
			if (it == woods.end()) continue;
			for (u32 i : it->second)
			{
				const auto& t = trees[i];
				const float away = std::max(0.f, t.middle.distance_to(eye) - t.size);
				if (away > far1 || t.size < away * .012f) continue;
				seen.push_back(t);
				auto& a = woodsAway.emplace(t.chunk, away).first->second;
				a = std::min(a, away);
			}
		}
	for (auto& w : woodsAway) need(w.first, w.second);
	if (seen.size() != near1.size() || memcmp(seen.data(), near1.data(), seen.size() * sizeof(seen[0])))
	{
		near1 = seen;
		changed = true;
	}
	for (auto it = chunks.begin(); it != chunks.end();)
		if (it->second.state != Chunk::Asked && now - it->second.used > KeepFor) drop(it->second), it = chunks.erase(it);
		else ++it;
	if (want.empty()) return;
	std::sort(want.begin(), want.end(), [](auto& a, auto& b) { return a.first > b.first; });
	std::lock_guard<std::mutex> lock(guard);
	for (u32 id : asked) chunks.erase(id); // the order may be another now
	asked.clear();
	for (auto& w : want)
	{
		chunks[w.second].used = now;
		asked.push_back(w.second);
	}
	// what was put off is asked for again the next time
	wake.notify_one();
}

Buffer shape(const D3D12_RAYTRACING_GEOMETRY_DESC* list, u32 count)
{
	D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_DESC b = {};
	b.Inputs.Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL;
	b.Inputs.Flags = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_PREFER_FAST_TRACE;
	b.Inputs.NumDescs = count;
	b.Inputs.DescsLayout = D3D12_ELEMENTS_LAYOUT_ARRAY;
	b.Inputs.pGeometryDescs = list;
	D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO info = {};
	gpu.device->GetRaytracingAccelerationStructurePrebuildInfo(&b.Inputs, &info);
	Buffer to = buffer(info.ResultDataMaxSizeInBytes, D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_STATE_RAYTRACING_ACCELERATION_STRUCTURE, true);
	Buffer work1 = buffer(info.ScratchDataSizeInBytes, D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_STATE_COMMON, true);
	if (!to.gpu || !work1.gpu) return {};
	b.DestAccelerationStructureData = to.at();
	b.ScratchAccelerationStructureData = work1.at();
	gpu.list->BuildRaytracingAccelerationStructure(&b, 0, nullptr);
	later(work1);
	gpu.held += to.size;
	return to;
}

void setPlace(D3D12_RAYTRACING_INSTANCE_DESC& i, const Fmatrix& m)
{
	const float all[3][4] = {{m._11, m._21, m._31, m._41}, {m._12, m._22, m._32, m._42}, {m._13, m._23, m._33, m._43}};
	CopyMemory(i.Transform, all, sizeof(all));
}

D3D12_RAYTRACING_GEOMETRY_DESC geometry(const Chunk& k, const GammaGeometry::RayPart& p, const Skin& s)
{
	D3D12_RAYTRACING_GEOMETRY_DESC g = {};
	g.Type = D3D12_RAYTRACING_GEOMETRY_TYPE_TRIANGLES;
	g.Flags = s.leafy ? D3D12_RAYTRACING_GEOMETRY_FLAG_NONE : D3D12_RAYTRACING_GEOMETRY_FLAG_OPAQUE;
	auto& t = g.Triangles;
	const u32 points = u32(k.read->points.size()), data = u32(k.read->data.size());
	t.IndexFormat = DXGI_FORMAT_R16_UINT;
	t.VertexFormat = DXGI_FORMAT_R32G32B32_FLOAT;
	t.IndexCount = s.skip ? 0 : p.count;
	t.VertexCount = std::min(points - p.base, 65536u);
	t.IndexBuffer = k.source.at() + k.read->indices + p.first * 2;
	t.VertexBuffer = {k.source.at() + ((data + 255) & ~255u) + p.base * 12, 12};
	return g;
}

void give() // to the card
{
	{
		std::lock_guard<std::mutex> lock(guard);
		for (auto& r : made)
		{
			auto it = chunks.find(r->id);
			if (it == chunks.end() || it->second.state != Chunk::Asked) continue;
			if (r->points.empty()) { it->second.state = Chunk::Built; continue; }
			it->second.read = std::move(r);
			it->second.state = Chunk::Ready;
		}
		made.clear();
	}
	int room = 3 * 1024 * 1024; // bytes in a frame
	for (auto& [id, k] : chunks)
	{
		if (k.state != Chunk::Ready || k.slot >= 0 || room <= 0 || freeSlots.empty()) continue;
		GammaGeometry::RayChunk about;
		if (!GammaGeometry::rayChunk(id, about)) continue;
		Read& r = *k.read;
		for (u32 i = 0; i < about.parts->size(); ++i)
		{
			const auto& p = (*about.parts)[i];
			const Skin s = skinOf(p.shader);
			const float scale = about.trees ? 1.f / 2048 : 1.f / 1024;
			u32 line[4] = {r.indices + p.first * 2, r.normals + p.base * 8, s.tile | (s.glow ? 0x10000u : 0) | (s.water ? 0x20000u : 0), *(const u32*)&scale};
			CopyMemory(r.data.data() + i * 16, line, 16);
		}
		const u32 data = u32(r.data.size()), from = (data + 255) & ~255u, all = from + u32(r.points.size()) * 12;
		k.source = buffer(all, D3D12_HEAP_TYPE_UPLOAD, D3D12_RESOURCE_STATE_GENERIC_READ);
		k.data = buffer(data, D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_STATE_COMMON);
		if (!k.source.gpu || !k.data.gpu) return;
		gpu.held += k.source.size + k.data.size;
		u8* to = nullptr;
		k.source.gpu->Map(0, nullptr, (void**)&to);
		CopyMemory(to, r.data.data(), data);
		CopyMemory(to + from, r.points.data(), r.points.size() * 12);
		k.source.gpu->Unmap(0, nullptr);
		gpu.list->CopyBufferRegion(k.data.gpu.Get(), 0, k.source.gpu.Get(), 0, data);
		k.slot = int(freeSlots.back());
		freeSlots.pop_back();
		D3D12_SHADER_RESOURCE_VIEW_DESC v = {};
		v.ViewDimension = D3D12_SRV_DIMENSION_BUFFER;
		v.Format = DXGI_FORMAT_R32_TYPELESS;
		v.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
		v.Buffer.NumElements = data / 4;
		v.Buffer.Flags = D3D12_BUFFER_SRV_FLAG_RAW;
		gpu.device->CreateShaderResourceView(k.data.gpu.Get(), &v, descriptor(2 + Images + k.slot));
		room -= int(all);
		if (!about.trees)
		{
			std::vector<D3D12_RAYTRACING_GEOMETRY_DESC> g;
			for (const auto& p : *about.parts) g.push_back(geometry(k, p, skinOf(p.shader)));
			k.whole = shape(g.data(), u32(g.size()));
			g.clear();
			bool wet = false;
			for (const auto& p : *about.parts)
			{
				Skin s = skinOf(p.shader);
				s.skip = !s.water, s.leafy = false;
				wet = wet || s.water;
				g.push_back(geometry(k, p, s));
			}
			if (wet) k.water = shape(g.data(), u32(g.size())), Msg("* GRE rays: water near %.0f %.0f %.0f", (about.box.min.x + about.box.max.x) / 2, about.box.min.y, (about.box.min.z + about.box.max.z) / 2);
			gpu.held -= k.source.size;
			later(k.source);
			k.read.reset();
			k.state = Chunk::Built;
			changed = true;
		}
		else k.parts.resize(about.parts->size()), k.left = u32(about.parts->size());
		r.data.shrink_to_fit();
	}
	// Shapes of trees, only of those that stand around
	static std::vector<u8> tried;
	int triangles = 300000;
	for (const auto& t : near1)
	{
		if (triangles <= 0) break;
		auto it = chunks.find(t.chunk);
		if (it == chunks.end() || it->second.slot < 0 || !it->second.source.gpu) continue;
		Chunk& k = it->second;
		if (k.parts[t.part].gpu) continue;
		GammaGeometry::RayChunk about;
		GammaGeometry::rayChunk(t.chunk, about);
		const auto& p = (*about.parts)[t.part];
		const Skin s = skinOf(p.shader);
		if (s.skip) continue;
		const auto g = geometry(k, p, s);
		k.parts[t.part] = shape(&g, 1);
		triangles -= int(p.count / 3) + 2000;
		changed = true;
	}
}

#include "GammaRaysBodies.inl"

std::vector<D3D12_RAYTRACING_INSTANCE_DESC> stands; // what does not move
u32 instances()
{
	u32 n = 0;
	stands.clear();
	gpu.wet = false;
	auto put = [&](const Buffer& shape1, int slot, u32 part, bool tree) -> D3D12_RAYTRACING_INSTANCE_DESC*
	{
		if (!shape1.gpu || n >= MostInstances - 256) return nullptr;
		D3D12_RAYTRACING_INSTANCE_DESC i = {};
		i.InstanceID = u32(slot) | part << 12;
		i.InstanceMask = 1; // 1 the world, 2 what moves, 4 water
		i.Flags = tree ? D3D12_RAYTRACING_INSTANCE_FLAG_TRIANGLE_CULL_DISABLE : D3D12_RAYTRACING_INSTANCE_FLAG_NONE;
		i.AccelerationStructure = shape1.at();
		stands.push_back(i);
		return &stands[n++];
	};
	for (auto& [id, k] : chunks)
	{
		if (k.whole.gpu) if (auto* i = put(k.whole, k.slot, 0, false)) i->Transform[0][0] = i->Transform[1][1] = i->Transform[2][2] = 1;
		if (k.water.gpu) if (auto* i = put(k.water, k.slot, 0, true)) i->Transform[0][0] = i->Transform[1][1] = i->Transform[2][2] = 1, i->InstanceMask = 4, gpu.wet = true;
	}
	for (const auto& t : near1)
	{
		auto it = chunks.find(t.chunk);
		if (it == chunks.end() || it->second.slot < 0 || it->second.parts.empty()) continue;
		if (auto* i = put(it->second.parts[t.part], it->second.slot, t.part, true))
		{
			setPlace(*i, *t.place);
		}
	}
	return n;
}

bool raise(Slot& s) // the whole world out of its shapes
{
	static u32 count = 0;
	const bool had = living;
	living = !met.empty() && !bodies.empty();
	if (!changed && !living && !had) return count > 0;
	if (changed) instances();
	changed = false;
	count = u32(stands.size());
	CopyMemory(s.list, stands.data(), stands.size() * sizeof(stands[0]));
	for (const Met& m : met)
	{
		auto it = bodies.find(m.who);
		if (it == bodies.end() || !it->second.shape.gpu || count >= MostInstances) continue;
		D3D12_RAYTRACING_INSTANCE_DESC i = {};
		i.InstanceID = u32(it->second.slot);
		i.InstanceMask = 2;
		i.AccelerationStructure = it->second.shape.at();
		setPlace(i, m.place);
		s.list[count++] = i;
	}
	if (!count) return false;
	D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_DESC b = {};
	b.Inputs.Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL;
	b.Inputs.Flags = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_PREFER_FAST_TRACE;
	b.Inputs.NumDescs = MostInstances;
	b.Inputs.DescsLayout = D3D12_ELEMENTS_LAYOUT_ARRAY;
	b.Inputs.InstanceDescs = s.instances.at();
	if (!gpu.top.gpu)
	{
		D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO info = {};
		gpu.device->GetRaytracingAccelerationStructurePrebuildInfo(&b.Inputs, &info);
		gpu.top = buffer(info.ResultDataMaxSizeInBytes, D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_STATE_RAYTRACING_ACCELERATION_STRUCTURE, true);
		gpu.scratch = buffer(info.ScratchDataSizeInBytes, D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_STATE_COMMON, true);
		if (!gpu.top.gpu || !gpu.scratch.gpu) return false;
	}
	b.Inputs.NumDescs = count;
	b.DestAccelerationStructureData = gpu.top.at();
	b.ScratchAccelerationStructureData = gpu.scratch.at();
	barrier();
	gpu.list->BuildRaytracingAccelerationStructure(&b, 0, nullptr);
	barrier();
	return true;
}

// --- the DX11 side
struct Targets // what the engine draws into stays as it was
{
	ID3D11RenderTargetView* rt[4] = {};
	ID3D11DepthStencilView* zb = nullptr;
	D3D11_VIEWPORT view[1];
	u32 views = 1;
	Targets()
	{
		HW.pContext->OMGetRenderTargets(4, rt, &zb);
		HW.pContext->RSGetViewports(&views, view);
	}
	~Targets()
	{
		HW.pContext->OMSetRenderTargets(4, rt, zb);
		if (views) HW.pContext->RSSetViewports(1, view);
		for (auto& r : rt) _RELEASE(r);
		_RELEASE(zb);
	}
};
void quad(ID3D11PixelShader* shader, std::initializer_list<ID3D11ShaderResourceView*> views, std::initializer_list<ID3D11RenderTargetView*> to, D3D11_VIEWPORT view, ID3D11BlendState* blend)
{
	auto* x = HW.pContext;
	ID3D11ShaderResourceView* none[6] = {};
	x->PSSetShaderResources(0, 6, none);
	x->UpdateSubresource(gpu.constants.Get(), 0, nullptr, &c, 0, 0);
	x->OMSetRenderTargets(u32(to.size()), to.begin(), nullptr);
	x->RSSetViewports(1, &view);
	x->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
	x->VSSetShader(gpu.vs.Get(), nullptr, 0);
	x->PSSetShader(shader, nullptr, 0);
	x->PSSetConstantBuffers(0, 1, gpu.constants.GetAddressOf());
	x->PSSetShaderResources(0, u32(views.size()), views.begin());
	x->PSSetSamplers(0, 1, gpu.smooth.GetAddressOf());
	x->OMSetBlendState(blend, nullptr, ~0u);
	x->OMSetDepthStencilState(gpu.depth.Get(), 0);
	x->RSSetState(gpu.raster.Get());
	x->Draw(3, 0);
	x->PSSetShaderResources(0, 6, none);
	ID3D11RenderTargetView* empty[4] = {};
	x->OMSetRenderTargets(4, empty, nullptr);
}

Fvector linear(const Fvector& v) { return {powf(_max(v.x, 0.f), 2.2f), powf(_max(v.y, 0.f), 2.2f), powf(_max(v.z, 0.f), 2.2f)}; }

u32 gatherLamps(Lamp* out, const Fvector& eye)
{
	struct Near { float away; ::light* l; };
	static std::vector<Near> all;
	all.clear();
	auto& p = RImplementation.Lights.package;
	for (auto* list : {&p.v_point, &p.v_spot, &p.v_shadowed})
		for (::light* l : *list) if (l && l->range > .3f) all.push_back({_max(0.f, l->position.distance_to(eye) - l->range), l});
	std::sort(all.begin(), all.end(), [](const Near& a, const Near& b) { return a.away < b.away; });
	const u32 n = std::min(u32(all.size()), MostLamps);
	for (u32 i = 0; i < n; ++i)
	{
		const ::light& l = *all[i].l;
		const bool spot = l.flags.type == IRender_Light::SPOT;
		out[i] = {l.position, l.range, linear({l.color.r, l.color.g, l.color.b}).mul(Strength), spot ? cosf(l.cone * .5f) : -2.f, l.direction, 0};
	}
	return n;
}

bool usable()
{
	return chosen() > 0 && !Device.m_SecondViewport.IsSVPFrame() && !RImplementation.o.dx10_msaa && g_pGameLevel && GammaGeometry::active() && create();
}

void clearMask() // the pack clears its picture of shadows only when it is about to draw it itself
{
	const FLOAT ones[4] = {1, 1, 1, 1};
	if (RImplementation.o.ssfx_sss && ps_ssfx_sss_quality.z <= 0) HW.pContext->ClearRenderTargetView(RImplementation.Target->rt_ssfx_sss->pRT, ones);
}
}

void record(dxRender_Visual* v, const Fmatrix& place)
{
	if (v->Type != MT_SKELETON_ANIM && v->Type != MT_SKELETON_RIGID) return;
	auto* body = (CKinematics*)v;
	for (const Met& m : met) if (m.who == body) return;
	if (met.size() >= 200) return;
	PoseForRays(*body, place, awayNow);
	met.push_back({body, place, awayNow});
}

ID3D11ShaderResourceView* water() { return chosen() > 0 && gpu.drawn && gpu.wet && mirrors > 0 ? gpu.shared[Water].view.Get() : nullptr; }

bool active() { return chosen() > 0 && gpu.drawn; }

void trace()
{
	if (Device.m_SecondViewport.IsSVPFrame()) return;
	rules();
	gpu.drawn = false;
	if (!usable())
	{
		if (gpu.masked) clearMask();
		gpu.masked = false;
		if (chosen() <= 0 && gpu.ready) close(); // turned off: nothing of it stays in the memory
		return;
	}
	CRenderTarget& target = *RImplementation.Target;
	const u32 w = target.rt_Position->dwWidth, h = target.rt_Position->dwHeight;
	const bool resized = gpu.width != w || gpu.height != h;
	if (!pictures(w, h))
	{
		gpu.ready = false;
		able = -1;
		return;
	}
	if (!known) learn();
	GammaFrameLog::mark("rays");
	const Fvector eye = Device.vCameraPosition;
	around(eye);

	const u64 finished = gpu.fence->GetCompletedValue();
	if (finished == u64(-1)) // the card has gone away
	{
		Msg("! GRE rays: the card stopped (%08x)", u32(gpu.device->GetDeviceRemovedReason()));
		gpu.ready = false;
		able = -1;
		return;
	}
	for (auto i = gone.begin(); i != gone.end();)
		if (i->until <= finished)
		{
			if (i->slot >= 0) freeSlots.push_back(u32(i->slot));
			i = gone.erase(i);
		}
		else ++i;

	gpu.slot = (gpu.slot + 1) % Slots;
	Slot& s = gpu.slots[gpu.slot];
	if (finished < s.until) gpu.fence->SetEventOnCompletion(s.until, nullptr);
	if (GammaFrameLog::period && s.until)
	{
		u64* t = nullptr;
		D3D12_RANGE range = {gpu.slot * 16, gpu.slot * 16 + 16}, none = {};
		if (SUCCEEDED(gpu.timesRead.gpu->Map(0, &range, (void**)&t)))
		{
			gpu.ms += (float(double(t[gpu.slot * 2 + 1] - t[gpu.slot * 2]) * 1000 / gpu.frequency) - gpu.ms) * .05f;
			gpu.timesRead.gpu->Unmap(0, &none);
		}
	}
	s.memory->Reset();
	gpu.list->Reset(s.memory.Get(), nullptr);
	give();

	// what the frame has given
	auto& env = *g_pGamePersistent->Environment().CurrentEnv;
	{
		GammaKeepState keep;
		Targets targets;
		c.right.set(Device.vCameraRight.x, Device.vCameraRight.y, Device.vCameraRight.z, 1 / Device.mProject._11);
		c.up.set(Device.vCameraTop.x, Device.vCameraTop.y, Device.vCameraTop.z, 1 / Device.mProject._22);
		c.front.set(Device.vCameraDirection.x, Device.vCameraDirection.y, Device.vCameraDirection.z, 0);
		c.size.set(float(w), float(h), float((w + 1) / 2), float((h + 1) / 2));
		c.kind.set(0, 0, 0, env.weight);
		const float hemi = 4 * ps_r2_sun_lumscale_hemi, amb = 2 * (ps_r2_sun_lumscale_amb + g_pGamePersistent->nv_shader_data.lum_factor); // as the pack lights by the sky
		c.colour.set(env.hemi_color.x * hemi, env.hemi_color.y * hemi, env.hemi_color.z * hemi, 0);
		c.ambient.set(env.ambient.x * amb, env.ambient.y * amb, env.ambient.z * amb, 0);
		D3D11_VIEWPORT all = {0, 0, float(w), float(h), 0, 1};
		quad(gpu.pack.Get(), {target.rt_Position->pTexture->get_SRView(), target.rt_Color->pTexture->get_SRView(), target.rt_ssfx_motion_vectors->pTexture->get_SRView()},
			{gpu.shared[Depth].target.Get(), gpu.shared[Surface].target.Get(), gpu.shared[Motion].target.Get()}, all, gpu.plain.Get());
		quad(gpu.skyOver.Get(), {target.t_envmap_0->get_SRView(), target.t_envmap_1->get_SRView()}, {gpu.sky.target.Get()}, {0, 0, SkySide, SkySide, 0, 1}, gpu.plain.Get());
		for (int i = 0; i < 16 && !toDraw.empty(); ++i)
		{
			auto [texture, tile] = toDraw.back();
			toDraw.pop_back();
			if (!texture->get_SRView()) texture->Load();
			if (auto* view = texture->get_SRView())
				quad(gpu.skinOver.Get(), {view}, {gpu.atlas.target.Get()}, {float(tile % TilesX * Tile), float(tile / TilesX * Tile), Tile, Tile, 0, 1}, gpu.plain.Get());
		}
	}

	flesh = {MostBodies, BodyReach};
	bend(s);
	const bool there = raise(s);
	auto* sunLight = (::light*)RImplementation.Lights.sun_adapted._get();
	static Fvector eyeWas = eye, frontWas = Device.vCameraDirection;
	static u32 frameWas = 0;
	Frame f = {};
	f.right = Device.vCameraRight, f.tanX = c.right.w;
	f.up = Device.vCameraTop, f.tanY = c.up.w;
	f.front = Device.vCameraDirection, f.frame = Device.dwFrame;
	f.eye = eye, f.bounces = chosen() > 1 ? u32(paths > 0 ? paths : bounces) : 1;
	if (sunLight)
	{
		f.sunDir.invert(sunLight->direction).normalize_safe();
		f.sunColour = linear({sunLight->color.r, sunLight->color.g, sunLight->color.b}).mul(Strength);
	}
	f.sunSize = SunSize, f.reach = reach;
	f.size[0] = w, f.size[1] = h, f.small1[0] = (w + 1) / 2, f.small1[1] = (h + 1) / 2;
	f.moved.sub(eye, eyeWas);
	f.frontWas = frontWas;
	f.fresh = resized || Device.dwFrame > frameWas + 3 || f.moved.magnitude() > 10.f;
	f.whole = chosen() > 1;
	f.lamps = gatherLamps((Lamp*)(s.mapped + 256), eye);
	CopyMemory(s.mapped, &f, sizeof(f));
	eyeWas = eye, frontWas = f.front, frameWas = Device.dwFrame;

	gpu.list->EndQuery(gpu.times.Get(), D3D12_QUERY_TYPE_TIMESTAMP, gpu.slot * 2);
	if (there)
	{
		auto* l = gpu.list.Get();
		l->SetDescriptorHeaps(1, gpu.heap.GetAddressOf());
		l->SetComputeRootSignature(gpu.root.Get());
		l->SetComputeRootConstantBufferView(0, s.frame.at());
		l->SetComputeRootShaderResourceView(2, gpu.top.at());
		l->SetComputeRootShaderResourceView(3, s.frame.at() + 256);
		auto table = gpu.heap->GetGPUDescriptorHandleForHeapStart();
		l->SetComputeRootDescriptorTable(4, table);
		table.ptr += u64(2 + Images) * gpu.step;
		l->SetComputeRootDescriptorTable(5, table);
		auto run = [&](int pass, bool half, std::initializer_list<u32> numbers, float step)
		{
			struct { u32 n[5]; float step; } k = {};
			std::copy(numbers.begin(), numbers.end(), k.n);
			k.step = step;
			l->SetPipelineState(gpu.pass[pass].Get());
			l->SetComputeRoot32BitConstants(1, 6, &k, 0);
			l->Dispatch(((half ? f.small1[0] : w) + 7) / 8, ((half ? f.small1[1] : h) + 7) / 8, 1);
		};
		const u32 now = Device.dwFrame & 1, was = 1 - now;
		const bool bySun = sun > 0 && f.sunColour.magnitude() > .0001f, byLight = light > 0 || chosen() > 1, byMirror = mirrors > 0;
		if (bySun) run(RunSun, false, {SunRaw}, 0);
		run(RunLight, true, {LightRaw, 0, NowSmall}, 0);
		if (byMirror) run(RunMirror, true, {MirrorRaw}, 0);
		if (byMirror && gpu.wet) run(RunWater, true, {Water}, 0);
		barrier();
		if (bySun) run(Keep, false, {SunRaw, SunKept + was, SunCount + was, SunKept + now, SunCount + now}, 0);
		if (byLight) run(Keep, true, {LightRaw, LightKept + was, LightCount + was, LightKept + now, LightCount + now}, 1);
		if (byMirror) run(Keep, true, {MirrorRaw, MirrorKept + was, MirrorCount + was, MirrorKept + now, MirrorCount + now}, 1);
		barrier();
		if (bySun) run(Soft, false, {SunKept + now, 0, 0, Sun}, 0);
		if (byMirror) run(Smooth, true, {MirrorKept + now, 0, NowSmall, Mirror}, 1);
		if (byLight)
		{
			run(Smooth, true, {LightKept + now, 0, NowSmall, Spare}, 1);
			barrier();
			run(Smooth, true, {Spare, 0, NowSmall, LightRaw}, 2);
			barrier();
			run(Smooth, true, {LightRaw, 0, NowSmall, Light}, 4);
		}
		barrier();
		run(Remember, false, {OldWhole, OldSmall, NowSmall}, 0);
		barrier();
		gpu.drawn = true;
		gpu.masked = bySun;
	}
	gpu.list->EndQuery(gpu.times.Get(), D3D12_QUERY_TYPE_TIMESTAMP, gpu.slot * 2 + 1);
	gpu.list->ResolveQueryData(gpu.times.Get(), D3D12_QUERY_TYPE_TIMESTAMP, gpu.slot * 2, 2, gpu.timesRead.gpu.Get(), gpu.slot * 16);
	if (!good(gpu.list->Close(), "the list is wrong"))
	{
		gpu.ready = gpu.drawn = false;
		able = -1;
		return;
	}
	// DX11 has drawn - DX12 casts - DX11 goes on
	gpu.context11->Signal(gpu.fence11.Get(), ++gpu.value);
	gpu.context11->Flush();
	gpu.queue->Wait(gpu.fence.Get(), gpu.value);
	ID3D12CommandList* lists[] = {gpu.list.Get()};
	gpu.queue->ExecuteCommandLists(1, lists);
	gpu.queue->Signal(gpu.fence.Get(), ++gpu.value);
	s.until = gpu.value;
	gpu.context11->Wait(gpu.fence11.Get(), gpu.value);

	if (gpu.drawn && RImplementation.o.ssfx_sss)
	{
		clearMask();
		if (gpu.masked)
		{
			GammaKeepState keep;
			Targets targets;
			c.kind.set(0, sun, 0, 0);
			quad(gpu.sunMask.Get(), {nullptr, nullptr, nullptr, gpu.shared[Sun].view.Get()}, {target.rt_ssfx_sss->pRT}, {0, 0, float(w), float(h), 0, 1}, gpu.times11.Get());
		}
	}
	static u32 told = 0;
	if (GammaFrameLog::period && Device.dwTimeGlobal - told > u32(GammaFrameLog::period) * 1000)
	{
		told = Device.dwTimeGlobal;
		u32 built = 0, shapes = 0;
		for (auto& k : chunks)
		{
			built += k.second.slot >= 0;
			for (auto& p : k.second.parts) shapes += bool(p.gpu);
		}
		Msg("GRE rays: %.2f ms on the card, %u of %u chunks, %u trees of %u shapes, %u skins, %u lamps, %u bodies of %u meshes, world %u MB", gpu.ms, built, u32(chunks.size()), u32(near1.size()), shapes,
			u32(tiles.size()), f.lamps, u32(bodies.size()), u32(meshes.size()), u32(gpu.held >> 20));
	}
}

void draw()
{
	if (Device.m_SecondViewport.IsSVPFrame() || !gpu.drawn) return;
	CRenderTarget& target = *RImplementation.Target;
	GammaFrameLog::mark("rays over");
	GammaKeepState keep;
	Targets targets;
	auto* place = target.rt_Position->pTexture->get_SRView();
	auto* paint = target.rt_Color->pTexture->get_SRView();
	const D3D11_VIEWPORT all = {0, 0, float(gpu.width), float(gpu.height), 0, 1};
	c.kind.set(float(chosen()), chosen() > 1 ? _max(light, .01f) : light, mirrors, 0);
	quad(gpu.lightOver.Get(), {place, paint, nullptr, gpu.shared[Light].view.Get(), gpu.shared[Mirror].view.Get()}, {target.rt_Accumulator->pRT}, all, gpu.add.Get());
	const D3D11_VIEWPORT part = {0, 0, float(target.rt_ssfx_temp->dwWidth), float(target.rt_ssfx_temp->dwHeight), 0, 1};
	quad(gpu.corner.Get(), {place, paint, nullptr, gpu.shared[Light].view.Get(), gpu.shared[Mirror].view.Get()}, {target.rt_ssfx_temp->pRT}, part, gpu.least.Get());
}

void forget()
{
	if (reader.joinable())
	{
		{
			std::lock_guard<std::mutex> lock(guard);
			leaving = true;
		}
		wake.notify_all();
		reader.join();
	}
	if (gpu.fence && gpu.fence->GetCompletedValue() < gpu.value) gpu.fence->SetEventOnCompletion(gpu.value, nullptr);
	for (auto& k : chunks) if (k.second.slot >= 0) freeSlots.push_back(u32(k.second.slot));
	forgetBodies();
	stands.clear();
	for (auto& g : gone) if (g.slot >= 0) freeSlots.push_back(u32(g.slot));
	chunks.clear();
	gone.clear();
	asked.clear();
	made.clear();
	near1.clear();
	still.clear();
	woods.clear();
	skins.clear();
	tiles.clear();
	toDraw.clear();
	gpu.held = 0;
	gpu.drawn = known = false;
	changed = true;
}

void close()
{
	forget();
	freeSlots.clear();
	for (u32 i = 0; i < Slots; ++i) bonesOf[i] = {}, bonesMapped[i] = nullptr;
	gpu = {};
}
}
