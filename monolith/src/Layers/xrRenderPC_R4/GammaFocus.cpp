#include "stdafx.h"
#include "GammaCompile.h"
#include "GammaFocus.h"
#include "GammaFocusShader.h"
#include "../../xrEngine/igame_persistent.h"
#include <d3dcompiler.h>

extern Fvector4 ps_ssfx_wpn_dof_1;

namespace GammaFocus
{
float amount = 1.f;

namespace
{
constexpr u32 Delay = 4;
constexpr float Far = 2.4f; // of the shader

struct Picture
{
	ID3D11Texture2D* surface = nullptr;
	ID3D11ShaderResourceView* read = nullptr;
	ID3D11UnorderedAccessView* write = nullptr;
	bool create(u32 w, u32 h, DXGI_FORMAT format)
	{
		CD3D11_TEXTURE2D_DESC d(format, w, h, 1, 1, D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS);
		return SUCCEEDED(HW.pDevice->CreateTexture2D(&d, nullptr, &surface)) && SUCCEEDED(HW.pDevice->CreateShaderResourceView(surface, nullptr, &read)) &&
			SUCCEEDED(HW.pDevice->CreateUnorderedAccessView(surface, nullptr, &write));
	}
	void destroy()
	{
		_RELEASE(write);
		_RELEASE(read);
		_RELEASE(surface);
	}
};
Picture focus[2], halves[2], whole;
ID3D11Texture2D* copies[Delay] = {};
ID3D11ComputeShader *look = nullptr, *half_ = nullptr, *blur = nullptr, *join = nullptr;
ID3D11Buffer* params = nullptr;
ID3D11SamplerState* linear = nullptr;
ID3DDeviceContextState* state = nullptr;
bool tried = false, works = false;
u32 width = 0, height = 0, taken = 0, newest = 0;
DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;
float seen = 0, power = 0; // 1 / metres a few frames ago, the blur eases in and out

struct Constants
{
	float size[4], small_[4];
	float speed, power, widest, unused;
};

ID3D11ComputeShader* compile(LPCSTR entry)
{
	ID3DBlob *code = nullptr, *errors = nullptr;
	ID3D11ComputeShader* made = nullptr;
	if (FAILED(GammaCompile(GammaFocusShader, strlen(GammaFocusShader), "GammaFocus", nullptr, nullptr, entry, "cs_5_0", D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code, &errors)))
		Msg("! GRE focus: %s: %s", entry, errors ? (LPCSTR)errors->GetBufferPointer() : "not compiled");
	else
		HW.pDevice->CreateComputeShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, &made);
	_RELEASE(errors);
	_RELEASE(code);
	return made;
}

bool ready()
{
	if (tried) return works;
	tried = true;
	look = compile("look");
	half_ = compile("half_");
	blur = compile("blur");
	join = compile("join");
	CD3D11_BUFFER_DESC b(sizeof(Constants), D3D11_BIND_CONSTANT_BUFFER);
	HW.pDevice->CreateBuffer(&b, nullptr, &params);
	CD3D11_SAMPLER_DESC s(D3D11_DEFAULT);
	HW.pDevice->CreateSamplerState(&s, &linear);
	D3D_FEATURE_LEVEL level = HW.FeatureLevel;
	HW.pDevice->CreateDeviceContextState(0, &level, 1, D3D11_SDK_VERSION, __uuidof(ID3D11Device1), nullptr, &state);
	works = look && half_ && blur && join && params && linear && state;
	const UINT zero[4] = {};
	for (auto& f : focus)
	{
		works = f.create(1, 1, DXGI_FORMAT_R32_FLOAT) && works;
		if (f.write) HW.pContext->ClearUnorderedAccessViewUint(f.write, zero);
	}
	CD3D11_TEXTURE2D_DESC c(DXGI_FORMAT_R32_FLOAT, 1, 1, 1, 1, 0, D3D11_USAGE_STAGING, D3D11_CPU_ACCESS_READ);
	for (auto& p : copies) works = SUCCEEDED(HW.pDevice->CreateTexture2D(&c, nullptr, &p)) && works;
	return works;
}

bool pictures(ID3DTexture2D* like)
{
	D3D11_TEXTURE2D_DESC d;
	like->GetDesc(&d);
	if (whole.write && d.Width == width && d.Height == height && d.Format == format) return true;
	whole.destroy();
	for (auto& h : halves) h.destroy();
	width = d.Width;
	height = d.Height;
	format = d.Format;
	bool good = whole.create(width, height, format);
	for (auto& h : halves) good = h.create((width + 1) / 2, (height + 1) / 2, DXGI_FORMAT_R16G16B16A16_FLOAT) && good;
	return good;
}

void run(ID3D11ComputeShader* cs, ID3D11ShaderResourceView* const (&from)[5], ID3D11UnorderedAccessView* to, u32 w, u32 h)
{
	auto* x = HW.pContext;
	ID3D11ShaderResourceView* noFrom[5] = {};
	ID3D11UnorderedAccessView* noTo = nullptr;
	x->CSSetShader(cs, nullptr, 0);
	x->CSSetConstantBuffers(0, 1, &params);
	x->CSSetSamplers(0, 1, &linear);
	x->CSSetShaderResources(0, 5, from);
	x->CSSetUnorderedAccessViews(0, 1, &to, nullptr);
	x->Dispatch(w, h, 1);
	x->CSSetUnorderedAccessViews(0, 1, &noTo, nullptr);
	x->CSSetShaderResources(0, 5, noFrom);
}
}

void draw()
{
	auto& o = RImplementation.o;
	if (amount <= 0 || o.dx10_msaa || !o.ssfx_motionvectors || Device.m_SecondViewport.IsSVPFrame() || !g_pGamePersistent || !ready()) return;
	auto* x = HW.pContext;
	CRenderTarget& t = *RImplementation.Target;

	// The oldest copy is ready by now, a frame never waits for it
	D3D11_MAPPED_SUBRESOURCE map;
	ID3D11Texture2D* copy = copies[taken % Delay];
	if (taken >= Delay && SUCCEEDED(x->Map(copy, 0, D3D11_MAP_READ, D3D11_MAP_FLAG_DO_NOT_WAIT, &map)))
	{
		const float v = *(const float*)map.pData;
		x->Unmap(copy, 0);
		if (_valid(v)) seen = v;
	}
	// Not while aiming, not over the blur of GAMMA
	const bool wanted = g_pGamePersistent->m_pGShaderConstants->hud_params.x < .05f && ps_ssfx_wpn_dof_1.z <= 0;
	power += clampr((wanted ? 1.f : 0.f) - power, -Device.fTimeDelta * 6, Device.fTimeDelta * 4);

	RCache.ApplyRTandZB();
	ID3DDeviceContextState* engine = nullptr;
	x->SwapDeviceContextState(state, &engine);
	const bool visible = seen > 1 / Far && power > .01f && pictures(t.rt_Generic_0->pSurface);
	const u32 w = Device.dwWidth, h = Device.dwHeight, sw = (w + 1) / 2, sh = (h + 1) / 2;
	Constants c = {{float(w), float(h), 1.f / w, 1.f / h}, {float(sw), float(sh), 1.f / sw, 1.f / sh}, 1 - expf(-Device.fTimeDelta * 7), power * _min(amount, 2.f), h * .0052f, 0};
	x->UpdateSubresource(params, 0, nullptr, &c, 0, 0);
	ID3D11ShaderResourceView *place = t.rt_Position->pTexture->get_SRView(), *moves = t.rt_ssfx_motion_vectors->pTexture->get_SRView(), *seenNow = t.rt_Generic_0->pTexture->get_SRView();
	run(look, {place, moves, nullptr, focus[newest].read, nullptr}, focus[newest ^ 1].write, 1, 1);
	newest ^= 1;
	x->CopyResource(copy, focus[newest].surface);
	++taken;
	if (visible)
	{
		ID3D11ShaderResourceView* at = focus[newest].read;
		run(half_, {place, moves, seenNow, at, nullptr}, halves[0].write, (sw + 7) / 8, (sh + 7) / 8);
		run(blur, {place, moves, nullptr, at, halves[0].read}, halves[1].write, (sw + 7) / 8, (sh + 7) / 8);
		run(join, {place, moves, seenNow, at, halves[1].read}, whole.write, (w + 7) / 8, (h + 7) / 8);
		x->CopyResource(t.rt_Generic_0->pSurface, whole.surface);
	}
	x->SwapDeviceContextState(engine, nullptr);
	_RELEASE(engine);
}

void close()
{
	for (auto& f : focus) f.destroy();
	for (auto& h : halves) h.destroy();
	whole.destroy();
	for (auto& p : copies) _RELEASE(p);
	_RELEASE(look);
	_RELEASE(half_);
	_RELEASE(blur);
	_RELEASE(join);
	_RELEASE(params);
	_RELEASE(linear);
	_RELEASE(state);
	tried = works = false;
	taken = 0;
}
}
