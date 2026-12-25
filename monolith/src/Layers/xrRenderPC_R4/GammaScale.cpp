#include "stdafx.h"
#pragma hdrstop
#include "GammaCompile.h"
#include "GammaScale.h"
#include "GammaScaleShader.h"
#include "GammaFrameLog.h"
#include "../xrRenderDX10/StateManager/dx10SamplerStateCache.h"
#include <d3dcompiler.h>
#if __has_include(<nvsdk_ngx_helpers.h>)
#define GAMMA_DLSS
#include <nvsdk_ngx_helpers.h>
#pragma comment(lib, "nvsdk_ngx_d.lib")
#endif

extern float ps_r__tf_Mipbias;

namespace GammaScale
{
int mode = 0;
int quality = 1;
float sharp = .5f;

namespace
{
struct Made
{
	int mode = 0, quality = 0;
	bool operator!=(const Made& o) const { return mode != o.mode || quality != o.quality; }
};
Made wanted, made; // wanted: what the player had chosen when the targets were made; made: what came of it
bool ready = false, inside = false;
u32 lowW, lowH, highW, highH;
u32 turn = 0, lastFrame = 0;
Fvector2 pixel; // shift of this frame in small pixels
u32 pixelFrame = 0;
Fvector lastPlace;
float lastFov = 0;
ID3DDepthStencilView* fullDepth = nullptr;

struct Picture
{
	ID3D11Texture2D* surface = nullptr;
	ID3D11ShaderResourceView* read = nullptr;
	ID3D11UnorderedAccessView* write = nullptr;
	void create(u32 w, u32 h, DXGI_FORMAT format)
	{
		CD3D11_TEXTURE2D_DESC d(format, w, h, 1, 1, D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS);
		if (FAILED(HW.pDevice->CreateTexture2D(&d, nullptr, &surface))) return;
		HW.pDevice->CreateShaderResourceView(surface, nullptr, &read);
		HW.pDevice->CreateUnorderedAccessView(surface, nullptr, &write);
	}
	void destroy()
	{
		_RELEASE(write);
		_RELEASE(read);
		_RELEASE(surface);
	}
	explicit operator bool() const { return surface && read && write; }
};
Picture depth, mask, up, past[2];
u32 newest = 0;

struct Constants
{
	float lo[4], hi[4];
	Fvector2 jitter;
	float fresh, sharp;
};

struct
{
	bool tried = false;
	ID3D11ComputeShader *prepare = nullptr, *grow = nullptr, *sharpen = nullptr;
	ID3D11Buffer* params = nullptr;
	ID3D11SamplerState* linear = nullptr;
	ID3DDeviceContextState* state = nullptr; // apart from what the renderer has set
} gpu;

ID3D11ComputeShader* compile(LPCSTR entry)
{
	ID3DBlob *code = nullptr, *errors = nullptr;
	ID3D11ComputeShader* made = nullptr;
	if (FAILED(GammaCompile(GammaScaleShader, strlen(GammaScaleShader), "GammaScale", nullptr, nullptr, entry, "cs_5_0", D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code, &errors)))
		Msg("! GRE scale: %s: %s", entry, errors ? (LPCSTR)errors->GetBufferPointer() : "not compiled");
	else
		HW.pDevice->CreateComputeShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, &made);
	_RELEASE(errors);
	_RELEASE(code);
	return made;
}

bool shaders()
{
	if (!gpu.tried)
	{
		gpu.tried = true;
		gpu.prepare = compile("prepare");
		gpu.grow = compile("grow");
		gpu.sharpen = compile("sharpen");
		CD3D11_BUFFER_DESC b(sizeof(Constants), D3D11_BIND_CONSTANT_BUFFER);
		HW.pDevice->CreateBuffer(&b, nullptr, &gpu.params);
		CD3D11_SAMPLER_DESC s(D3D11_DEFAULT);
		HW.pDevice->CreateSamplerState(&s, &gpu.linear);
		D3D_FEATURE_LEVEL level = HW.FeatureLevel;
		HW.pDevice->CreateDeviceContextState(0, &level, 1, D3D11_SDK_VERSION, __uuidof(ID3D11Device1), nullptr, &gpu.state);
	}
	return gpu.prepare && gpu.grow && gpu.sharpen && gpu.params && gpu.linear && gpu.state;
}

#ifdef GAMMA_DLSS
struct
{
	bool tried = false, works = false;
	NVSDK_NGX_Parameter* params = nullptr;
	NVSDK_NGX_Handle* feature = nullptr;
} ngx;

bool dlss()
{
	if (ngx.tried) return ngx.works;
	ngx.tried = true;
	if (HW.Caps.id_vendor != 0x10DE) return false;
	CTimer watch;
	watch.Start();
	string_path logs;
	FS.update_path(logs, "$logs$", "");
	std::wstring at(logs, logs + xr_strlen(logs));
	wchar_t home[MAX_PATH];
	GetModuleFileNameW(nullptr, home, MAX_PATH);
	if (wchar_t* name = wcsrchr(home, L'\\')) *name = 0;
	const wchar_t* places[] = {home};
	NVSDK_NGX_FeatureCommonInfo info = {};
	info.PathListInfo.Path = places;
	info.PathListInfo.Length = 1;
	NVSDK_NGX_Result r = NVSDK_NGX_D3D11_Init_with_ProjectID("5c1f3a52-7d0e-4b8f-9a57-c1a1f0b5c0e4", NVSDK_NGX_ENGINE_TYPE_CUSTOM, "1.0", at.c_str(), HW.pDevice, &info);
	if (NVSDK_NGX_SUCCEED(r)) r = NVSDK_NGX_D3D11_GetCapabilityParameters(&ngx.params);
	int there = 0;
	if (NVSDK_NGX_SUCCEED(r)) ngx.params->Get(NVSDK_NGX_Parameter_SuperSampling_Available, &there);
	ngx.works = there != 0;
	Msg("%s GRE scale: DLSS %s (%08x)", ngx.works ? "*" : "!", ngx.works ? "is here" : "does not work", u32(r));
	Msg("* GRE scale: DLSS was started in %u ms", watch.GetElapsed_ms());
	return ngx.works;
}

void dropFeature()
{
	if (ngx.feature) NVSDK_NGX_D3D11_ReleaseFeature(ngx.feature);
	ngx.feature = nullptr;
}

bool runDlss(bool reset)
{
	auto* x = HW.pContext;
	if (!ngx.feature)
	{
		static const NVSDK_NGX_PerfQuality_Value modes[] = {NVSDK_NGX_PerfQuality_Value_DLAA, NVSDK_NGX_PerfQuality_Value_MaxQuality,
			NVSDK_NGX_PerfQuality_Value_Balanced, NVSDK_NGX_PerfQuality_Value_MaxPerf};
		NVSDK_NGX_DLSS_Create_Params c = {};
		c.Feature.InWidth = lowW;
		c.Feature.InHeight = lowH;
		c.Feature.InTargetWidth = highW;
		c.Feature.InTargetHeight = highH;
		c.Feature.InPerfQualityValue = modes[made.quality];
		c.InFeatureCreateFlags = NVSDK_NGX_DLSS_Feature_Flags_MVLowRes;
		// One model for every mode: the one NVIDIA takes for the fast mode costs a GeForce 30 more than it wins
		for (LPCSTR hint : {NVSDK_NGX_Parameter_DLSS_Hint_Render_Preset_DLAA, NVSDK_NGX_Parameter_DLSS_Hint_Render_Preset_Quality,
			NVSDK_NGX_Parameter_DLSS_Hint_Render_Preset_Balanced, NVSDK_NGX_Parameter_DLSS_Hint_Render_Preset_Performance})
			NVSDK_NGX_Parameter_SetUI(ngx.params, hint, NVSDK_NGX_DLSS_Hint_Render_Preset_K);
		const NVSDK_NGX_Result r = NGX_D3D11_CREATE_DLSS_EXT(x, &ngx.feature, ngx.params, &c);
		if (NVSDK_NGX_FAILED(r))
		{
			Msg("! GRE scale: DLSS refused %ux%u to %ux%u (%08x)", lowW, lowH, highW, highH, u32(r));
			ngx.feature = nullptr;
			ngx.works = false;
			return false;
		}
		reset = true;
	}
	CRenderTarget& t = *RImplementation.Target;
	NVSDK_NGX_D3D11_DLSS_Eval_Params e = {};
	e.Feature.pInColor = t.rt_Generic_0->pSurface;
	e.Feature.pInOutput = up.surface;
	e.pInDepth = depth.surface;
	e.pInMotionVectors = t.rt_ssfx_motion_vectors->pSurface;
	e.pInBiasCurrentColorMask = mask.surface;
	e.InJitterOffsetX = pixel.x;
	e.InJitterOffsetY = pixel.y;
	e.InRenderSubrectDimensions.Width = lowW;
	e.InRenderSubrectDimensions.Height = lowH;
	e.InReset = reset;
	e.InMVScaleX = -float(lowW); // where it was, in pixels
	e.InMVScaleY = -float(lowH);
	e.InFrameTimeDeltaInMsec = Device.fTimeDelta * 1000;
	const NVSDK_NGX_Result r = NGX_D3D11_EVALUATE_DLSS_EXT(x, ngx.feature, ngx.params, &e);
	if (NVSDK_NGX_SUCCEED(r)) return true;
	static bool told = false;
	if (!told) Msg("! GRE scale: DLSS failed (%08x)", u32(r));
	told = true;
	return false;
}
#else
bool dlss() { return false; }
void dropFeature() {}
bool runDlss(bool) { return false; }
#endif

void exchange(ref_rt& a, ref_rt& b)
{
	a->pTexture->surface_swap(*b->pTexture);
	std::swap(a->pSurface, b->pSurface);
	std::swap(a->pRT, b->pRT);
	std::swap(a->pZRT, b->pZRT);
	std::swap(a->pUAView, b->pUAView);
	std::swap(a->dwWidth, b->dwWidth);
	std::swap(a->dwHeight, b->dwHeight);
	RCache.forget_Texture(&*a->pTexture);
	RCache.forget_Texture(&*b->pTexture);
}

// Nobody else sets it again when the size of the targets changes on the way
void viewport(u32 w, u32 h)
{
	const D3D11_VIEWPORT v = {0, 0, float(w), float(h), 0, 1};
	HW.pContext->RSSetViewports(1, &v);
}

float halton(u32 i, u32 base)
{
	float f = 1, r = 0;
	for (; i; i /= base)
	{
		f /= base;
		r += f * (i % base);
	}
	return r;
}

void run(ID3D11ComputeShader* cs, std::initializer_list<ID3D11ShaderResourceView*> from, std::initializer_list<ID3D11UnorderedAccessView*> to, u32 w, u32 h)
{
	auto* x = HW.pContext;
	ID3D11ShaderResourceView* noFrom[4] = {};
	ID3D11UnorderedAccessView* noTo[2] = {};
	x->CSSetShader(cs, nullptr, 0);
	x->CSSetConstantBuffers(0, 1, &gpu.params);
	x->CSSetSamplers(0, 1, &gpu.linear);
	x->CSSetShaderResources(0, UINT(from.size()), from.begin());
	x->CSSetUnorderedAccessViews(0, UINT(to.size()), to.begin(), nullptr);
	x->Dispatch((w + 7) / 8, (h + 7) / 8, 1);
	x->CSSetUnorderedAccessViews(0, 2, noTo, nullptr);
	x->CSSetShaderResources(0, 4, noFrom);
}
}

bool active() { return ready; }
float mips() { return ready || inside ? log2f(float(lowW) / highW) : 0; }

bool changed()
{
	Made now;
	now.mode = mode;
	now.quality = quality;
	return now != wanted;
}

void begin(u32& width, u32& height)
{
	static const float shares[] = {1.f, .667f, .58f, .5f};
	wanted.mode = mode;
	wanted.quality = quality;
	made = wanted;
	highW = lowW = width;
	highH = lowH = height;
	auto& o = RImplementation.o;
	if (made.mode && (o.dx10_msaa || o.dx11_hdr10 || !o.ssfx_motionvectors || !o.ssfx_taa || !shaders()))
	{
		Msg("! GRE scale: not with these settings");
		made.mode = 0;
	}
	if (made.mode == 2 && !dlss()) made.mode = 1;
	if (!made.mode) return;
	clamp(made.quality, 0, 3);
	lowW = (u32(width * shares[made.quality] + .5f) + 1) & ~1u;
	lowH = (u32(height * shares[made.quality] + .5f) + 1) & ~1u;
	lowW = _min(lowW, width);
	lowH = _min(lowH, height);
	width = lowW;
	height = lowH;
}

void create()
{
	if (made.mode)
	{
		CRenderTarget& t = *RImplementation.Target;
		t.rt_scale[0].create("$user$scale_colour", lowW, lowH, t.rt_Color->fmt);
		t.rt_scale[1].create("$user$scale_generic0", lowW, lowH, t.rt_Generic_0->fmt);
		t.rt_scale[2].create("$user$scale_generic1", lowW, lowH, t.rt_Generic_1->fmt);
		t.rt_scale_depth.create("$user$scale_depth", lowW, lowH, D3DFMT_D24S8);
		depth.create(lowW, lowH, DXGI_FORMAT_R32_FLOAT);
		mask.create(lowW, lowH, DXGI_FORMAT_R8_UNORM);
		up.create(highW, highH, DXGI_FORMAT_R16G16B16A16_FLOAT);
		if (made.mode == 1)
			for (auto& p : past) p.create(highW, highH, DXGI_FORMAT_R16G16B16A16_FLOAT);
		ready = depth && mask && up && (made.mode == 2 || (past[0] && past[1])) && t.rt_Generic_0->pUAView && t.rt_scale_depth->pZRT;
		Msg("%s GRE scale: %s, %ux%u to %ux%u", ready ? "*" : "!", made.mode == 2 ? "DLSS" : "own", lowW, lowH, highW, highH);
	}
	lastFrame = 0;
	SSManager.SetMipLODBias(ps_r__tf_Mipbias + mips());
}

void destroy()
{
	ready = inside = false;
	dropFeature();
	depth.destroy();
	mask.destroy();
	up.destroy();
	for (auto& p : past) p.destroy();
}

void close()
{
	destroy();
#ifdef GAMMA_DLSS
	if (ngx.params) NVSDK_NGX_D3D11_DestroyParameters(ngx.params);
	if (ngx.works) NVSDK_NGX_D3D11_Shutdown1(HW.pDevice);
	ngx = {};
#endif
	_RELEASE(gpu.prepare);
	_RELEASE(gpu.grow);
	_RELEASE(gpu.sharpen);
	_RELEASE(gpu.params);
	_RELEASE(gpu.linear);
	_RELEASE(gpu.state);
	gpu.tried = false;
}

void enter()
{
	if (!ready) return;
	CRenderTarget& t = *RImplementation.Target;
	exchange(t.rt_Color, t.rt_scale[0]);
	exchange(t.rt_Generic_0, t.rt_scale[1]);
	exchange(t.rt_Generic_1, t.rt_scale[2]);
	fullDepth = HW.pBaseZB;
	HW.pBaseZB = t.rt_scale_depth->pZRT;
	Device.dwWidth = lowW;
	Device.dwHeight = lowH;
	viewport(lowW, lowH);
	inside = true;
}

bool shift(Fvector2& clip)
{
	if (!inside) return false;
	if (pixelFrame != Device.dwFrame)
	{
		pixelFrame = Device.dwFrame;
		const float r = float(highW) / lowW;
		const u32 count = u32(ceilf(8 * r * r));
		if (!Device.m_SecondViewport.IsSVPFrame()) turn = (turn + 1) % count;
		pixel.set(halton(turn + 1, 2) - .5f, halton(turn + 1, 3) - .5f);
	}
	clip.set(2 * pixel.x / lowW, -2 * pixel.y / lowH);
	return true;
}

void resolve()
{
	if (!inside) return;
	GammaFrameLog::mark("upscale");
	auto* x = HW.pContext;
	CRenderTarget& t = *RImplementation.Target;
	Fvector2 unused;
	shift(unused);
	const bool other = Device.m_SecondViewport.IsSVPFrame(); // the picture inside of a scope
	const u32 gap = Device.dwFrame - lastFrame;
	const bool fresh = other || !lastFrame || gap > 2 || lastPlace.distance_to(Device.vCameraPosition) > 5.f || _abs(lastFov - Device.fFOV) > 15.f;
	if (!other)
	{
		lastFrame = Device.dwFrame;
		lastPlace = Device.vCameraPosition;
		lastFov = Device.fFOV;
	}

	RCache.ApplyRTandZB();
	ID3DDeviceContextState* engine = nullptr;
	x->SwapDeviceContextState(gpu.state, &engine);
	Constants c = {{float(lowW), float(lowH), 1.f / lowW, 1.f / lowH}, {float(highW), float(highH), 1.f / highW, 1.f / highH}, pixel, fresh ? 1.f : 0.f, sharp};
	x->UpdateSubresource(gpu.params, 0, nullptr, &c, 0, 0);
	ID3D11ShaderResourceView* moves = t.rt_ssfx_motion_vectors->pTexture->get_SRView();
	ID3D11ShaderResourceView* seen = t.rt_Generic_0->pTexture->get_SRView();
	run(gpu.prepare, {t.rt_scale_depth->pTexture->get_SRView(), moves}, {depth.write, mask.write}, lowW, lowH);

	ID3D11ShaderResourceView* grown = up.read;
	const bool nvidia = made.mode == 2 && !other && runDlss(fresh);
	if (!nvidia)
	{
		const bool keep = !other && past[0];
		const Picture& old = past[0] ? past[newest] : up;
		Picture& to = keep ? past[newest ^ 1] : up;
		run(gpu.grow, {depth.read, moves, seen, &old == &to ? nullptr : old.read}, {to.write}, highW, highH);
		grown = to.read;
		if (keep) newest ^= 1;
	}

	// from here on everything has the size of the screen, only the mask of distortions is still small
	exchange(t.rt_Color, t.rt_scale[0]);
	exchange(t.rt_Generic_0, t.rt_scale[1]);
	HW.pBaseZB = fullDepth;
	Device.dwWidth = highW;
	Device.dwHeight = highH;
	run(gpu.sharpen, {nullptr, nullptr, grown}, {t.rt_Generic_0->pUAView}, highW, highH);
	x->SwapDeviceContextState(engine, nullptr);
	_RELEASE(engine);
	viewport(highW, highH);
	x->ClearDepthStencilView(HW.pBaseZB, D3D11_CLEAR_DEPTH | D3D11_CLEAR_STENCIL, 1.f, 0);
}

void leave()
{
	if (!inside) return;
	inside = false;
	CRenderTarget& t = *RImplementation.Target;
	exchange(t.rt_Generic_1, t.rt_scale[2]);
}
}
