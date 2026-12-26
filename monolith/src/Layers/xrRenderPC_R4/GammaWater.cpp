#include "stdafx.h"
#pragma hdrstop
#include "GammaCompile.h"
#include "GammaWater.h"
#include "GammaWaterShader.h"
#include "GammaClouds.h"
#include "GammaRays.h"
#include "GammaFrameLog.h"
#include "GammaKeepState.h"
#include "../../xrEngine/environment.h"
#include "../../xrEngine/igame_level.h"
#include "../../xrEngine/igame_persistent.h"
#include "../../xrEngine/GameMtlLib.h"
#include "../../xrEngine/xr_object.h"
#include <d3dcompiler.h>
#include <mutex>
#include <vector>

namespace GammaWater
{
float amount = 1.f, wetness = 1.f;

namespace
{
constexpr int Side = 512;
constexpr float Cell = .05f;
constexpr u32 Slot = 40, Lines = 11;

struct Push { float x, z, radius, power; };
struct Constants { int now[4], then[4]; Push sources[32]; } c;
struct Walker { u16 id; Fvector last; float depth; u32 seen; };

ID3D11ComputeShader* shader = nullptr;
ID3D11Buffer *constants = nullptr, *data = nullptr;
ID3D11Texture2D* maps[2] = {};
ID3D11UnorderedAccessView* writes[2] = {};
ID3D11ShaderResourceView *reads[2] = {}, *dataView = nullptr;
bool tried = false, ready = false;
u32 front = 0, awake = 0;
float left = 0;
std::vector<Walker> walkers;
std::vector<Push> pushes;
std::mutex lock;
std::vector<Fvector> splashes;

struct Edit { const char *shader, *line, *put; };
const Edit edits[] = {
	{"ssfx_water_ssr", "float4 main( vf I ) : SV_Target\n", "%s"},
	{"ssfx_water_ssr", "refl_skybox = SSFX_calc_sky(vreflect) * G_SSR_WATER_SKY_REFLECTION;", "refl_skybox = gammaReal(gammaSky(SSFX_calc_sky(vreflect) * G_SSR_WATER_SKY_REFLECTION, vreflect), PosTc);"},
	{"ssfx_water", "float4 main( vf I ) : SV_Target\n", "%s"},
	{"ssfx_water", "\tWaves_Normal += float3(Ripples, 0) * is_raining;\n",
		"\tWaves_Normal += float3(Ripples, 0) * is_raining;\n\tfloat3 gammaAt = I.v2point_w + eye_position;\n\tfloat2 gammaRing = gammaRings(gammaAt);\n\tWaves_Normal.xy += gammaRing * .12;\n"},
	{"ssfx_water", "\t\t\tNw\t= normalize (Nw);\n", "\t\t\tNw\t= normalize (Nw);\n\tNw = normalize(Nw - float3(gammaRing.x, 0, gammaRing.y));\n"},
	{"ssfx_water", "\tacc += spec * water_shadows;\n",
		"\tacc += spec * water_shadows * gammaWater[1].y;\n\tacc += gammaGlint(gammaAt, v2point, Nw, length(I.v2point_w)) * water_shadows;\n"},
	// The pack makes water transparent in the haze: far away the bottom of a wide river is seen instead of the water.
	{"ssfx_water", "waterDepth + fresnel_amount) * fogging * fogging));", "waterDepth + fresnel_amount) * (1 - pow(1 - fogging, 6))));"},
};

struct
{
	ID3D11VertexShader* vs = nullptr;
	ID3D11PixelShader* ps = nullptr;
	ID3D11Buffer* constants = nullptr;
	ID3D11BlendState* blend = nullptr;
	ID3D11DepthStencilState* depth = nullptr;
	ID3D11RasterizerState* raster = nullptr;
	ID3D11Texture2D* copy = nullptr;
	ID3D11ShaderResourceView* copied = nullptr;
	bool tried = false, ready = false;
} wetting;

bool createWet()
{
	if (wetting.tried) return wetting.ready;
	wetting.tried = true;
	auto* d = HW.pDevice;
	auto build = [](const char* entry, const char* target)
	{
		ID3DBlob *code = nullptr, *errors = nullptr;
		if (FAILED(GammaCompile(GammaWetDraw, sizeof(GammaWetDraw) - 1, "GammaWet", nullptr, nullptr, entry, target, D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code, &errors)))
			Msg("! GRE wet: %s", errors ? (LPCSTR)errors->GetBufferPointer() : "not compiled");
		_RELEASE(errors);
		return code;
	};
	ID3DBlob *v = build("fullVS", "vs_5_0"), *p = build("wetPS", "ps_5_0");
	bool ok = v && p && SUCCEEDED(d->CreateVertexShader(v->GetBufferPointer(), v->GetBufferSize(), nullptr, &wetting.vs)) &&
		SUCCEEDED(d->CreatePixelShader(p->GetBufferPointer(), p->GetBufferSize(), nullptr, &wetting.ps));
	_RELEASE(v);
	_RELEASE(p);
	D3D11_BUFFER_DESC b = {4 * sizeof(Fvector4), D3D11_USAGE_DYNAMIC, D3D11_BIND_CONSTANT_BUFFER, D3D11_CPU_ACCESS_WRITE, 0, 0};
	ok = ok && SUCCEEDED(d->CreateBuffer(&b, nullptr, &wetting.constants));
	D3D11_BLEND_DESC blend = {};
	auto& r = blend.RenderTarget[0]; // colour becomes darker, shine only grows
	r.BlendEnable = TRUE;
	r.SrcBlend = D3D11_BLEND_ZERO;
	r.DestBlend = D3D11_BLEND_SRC_COLOR;
	r.BlendOp = D3D11_BLEND_OP_ADD;
	r.SrcBlendAlpha = r.DestBlendAlpha = D3D11_BLEND_ONE;
	r.BlendOpAlpha = D3D11_BLEND_OP_MAX;
	r.RenderTargetWriteMask = 15;
	ok = ok && SUCCEEDED(d->CreateBlendState(&blend, &wetting.blend));
	D3D11_DEPTH_STENCIL_DESC depth = {};
	ok = ok && SUCCEEDED(d->CreateDepthStencilState(&depth, &wetting.depth));
	D3D11_RASTERIZER_DESC raster = {};
	raster.FillMode = D3D11_FILL_SOLID;
	raster.CullMode = D3D11_CULL_NONE;
	raster.DepthClipEnable = TRUE;
	ok = ok && SUCCEEDED(d->CreateRasterizerState(&raster, &wetting.raster));
	D3D11_TEXTURE2D_DESC t;
	ID3DBaseTexture* colour = RImplementation.Target->rt_Color->pTexture->surface_get();
	static_cast<ID3D11Texture2D*>(colour)->GetDesc(&t);
	_RELEASE(colour);
	t.BindFlags = D3D11_BIND_SHADER_RESOURCE;
	t.MiscFlags = 0;
	ok = ok && SUCCEEDED(d->CreateTexture2D(&t, nullptr, &wetting.copy)) && SUCCEEDED(d->CreateShaderResourceView(wetting.copy, nullptr, &wetting.copied));
	return wetting.ready = ok;
}

bool create()
{
	if (tried) return ready;
	tried = true;
	auto* d = HW.pDevice;
	ID3DBlob *code = nullptr, *errors = nullptr;
	if (FAILED(GammaCompile(GammaWaterRings, sizeof(GammaWaterRings) - 1, "GammaWater", nullptr, nullptr, "ringCS", "cs_5_0", D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code, &errors)))
		Msg("! GRE water: %s", errors ? (LPCSTR)errors->GetBufferPointer() : "not compiled");
	bool ok = code && SUCCEEDED(d->CreateComputeShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, &shader));
	_RELEASE(code);
	_RELEASE(errors);
	D3D11_BUFFER_DESC b = {sizeof(Constants), D3D11_USAGE_DYNAMIC, D3D11_BIND_CONSTANT_BUFFER, D3D11_CPU_ACCESS_WRITE, 0, 0};
	ok = ok && SUCCEEDED(d->CreateBuffer(&b, nullptr, &constants));
	b.ByteWidth = Lines * sizeof(Fvector4);
	b.BindFlags = D3D11_BIND_SHADER_RESOURCE;
	ok = ok && SUCCEEDED(d->CreateBuffer(&b, nullptr, &data));
	D3D11_SHADER_RESOURCE_VIEW_DESC v = {};
	v.Format = DXGI_FORMAT_R32G32B32A32_FLOAT;
	v.ViewDimension = D3D11_SRV_DIMENSION_BUFFER;
	v.Buffer.NumElements = Lines;
	ok = ok && SUCCEEDED(d->CreateShaderResourceView(data, &v, &dataView));
	D3D11_TEXTURE2D_DESC t = {Side, Side, 1, 1, DXGI_FORMAT_R16G16_FLOAT, {1, 0}, D3D11_USAGE_DEFAULT, D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS, 0, 0};
	for (int i = 0; i < 2; ++i)
		ok = ok && SUCCEEDED(d->CreateTexture2D(&t, nullptr, &maps[i])) && SUCCEEDED(d->CreateUnorderedAccessView(maps[i], nullptr, &writes[i])) &&
			SUCCEEDED(d->CreateShaderResourceView(maps[i], nullptr, &reads[i]));
	Msg("* GRE water: %s", ok ? "ready" : "refused by the video card");
	return ready = ok;
}

// How deep the feet are in water, below zero = no water here.
float depth(const Fvector& feet)
{
	Fvector from = feet;
	from.y += 1.8f;
	float range = 2.2f;
	for (int i = 0; i < 4; ++i)
	{
		collide::rq_result hit;
		if (!g_pGameLevel->ObjectSpace.RayPick(from, Fvector().set(0, -1, 0), range, collide::rqtStatic, hit, nullptr)) return -1;
		const SGameMtl* m = hit.element >= 0 ? GMLib.GetMaterialByIdx(g_pGameLevel->ObjectSpace.GetStaticTris()[hit.element].material) : nullptr;
		if (m && (m->Flags.test(SGameMtl::flLiquid) || strstr(*m->m_Name, "water"))) return from.y - hit.range - feet.y;
		from.y -= hit.range + .01f;
		range -= hit.range + .01f;
		if (range <= 0) break;
	}
	return -1;
}

void walk(u16 id, const Fvector& place, float width)
{
	Walker* w = nullptr;
	for (Walker& i : walkers) if (i.id == id) w = &i;
	if (!w)
	{
		walkers.push_back({id, place, depth(place), Device.dwTimeGlobal});
		return;
	}
	w->seen = Device.dwTimeGlobal;
	const float moved = w->last.distance_to(place);
	if (moved < .12f) return;
	if (moved < 2)
	{
		const float before = w->depth;
		w->depth = depth(place);
		if (w->depth > .02f)
		{
			// Two feet, one after another, a little to the sides of the way.
			static bool foot = false;
			foot = !foot;
			Fvector side = Fvector().sub(place, w->last);
			side.set(side.z, 0, -side.x);
			side.normalize_safe();
			const float power = clampr(moved / .16f, .7f, 1.6f) * (before > .02f ? .022f : .05f);
			pushes.push_back({place.x + side.x * (foot ? .11f : -.11f), place.z + side.z * (foot ? .11f : -.11f), width, power});
		}
	}
	else w->depth = -1;
	w->last = place;
}
}

bool ours(LPCSTR shader) { return !xr_strcmp(shader, "ssfx_water") || !xr_strcmp(shader, "ssfx_water_ssr"); }

u32 version()
{
	static u32 crc = 0;
	if (!crc)
	{
		std::string all = std::string(GammaWaterLines) + GammaWaterGlint;
		for (const Edit& e : edits) all += e.put;
		crc = crc32(all.c_str(), u32(all.size()));
	}
	return crc;
}

void extend(LPCSTR shader, std::string& text)
{
	std::string made;
	for (char i : text) if (i != '\r') made += i;
	for (const Edit& e : edits)
	{
		if (xr_strcmp(e.shader, shader)) continue;
		const size_t at = made.find(e.line);
		if (at == std::string::npos)
		{
			Msg("! GRE water: the pack has another %s, no line %s", shader, e.line);
			return;
		}
		if (e.put[0] == '%') made.insert(at, std::string(GammaWaterLines) + (xr_strcmp(shader, "ssfx_water") ? "" : GammaWaterGlint));
		else made.replace(at, strlen(e.line), e.put);
	}
	text = made;
	Msg("* GRE water: %s of the pack is extended", shader);
}

void splash(LPCSTR effect, const Fvector& place)
{
	if (amount <= 0 || !strstr(effect, "water") || place.distance_to_sqr(Device.vCameraPosition) > 12 * 12) return;
	std::lock_guard<std::mutex> hold(lock);
	if (splashes.size() < 16) splashes.push_back(place);
}

void step()
{
	if (Device.m_SecondViewport.IsSVPFrame() || !g_pGameLevel || !g_pGamePersistent || !create()) return;
	const Fvector eye = Device.vCameraPosition;
	const int x = iFloor(eye.x / Cell) - Side / 2, z = iFloor(eye.z / Cell) - Side / 2;
	pushes.clear();
	if (amount > 0)
	{
		if (CObject* me = g_pGameLevel->CurrentViewEntity()) walk(me->ID(), me->Position(), .13f);
		const auto& others = g_pGamePersistent->grass_shader_data; // the pack keeps those who walk nearby for the grass
		for (int i = 1; i < 16; ++i)
			if (others.id[i] && others.anim[i] == 0 && _abs(others.pos[i].x - eye.x) < 11 && _abs(others.pos[i].z - eye.z) < 11) walk(others.id[i], others.pos[i], .13f);
		walkers.erase(std::remove_if(walkers.begin(), walkers.end(), [](const Walker& w) { return Device.dwTimeGlobal - w.seen > 3000; }), walkers.end());
		std::lock_guard<std::mutex> hold(lock);
		for (const Fvector& p : splashes) pushes.push_back({p.x, p.z, .1f, .09f});
	}
	{
		std::lock_guard<std::mutex> hold(lock);
		splashes.clear();
	}
	if (pushes.size() > 32) pushes.resize(32);
	if (pushes.size()) awake = Device.dwTimeGlobal + 9000;
	c.now[2] = 0;
	for (const Push& p : pushes) c.sources[c.now[2]++] = {p.x / Cell, p.z / Cell, p.radius / Cell, -p.power};

	if (awake <= Device.dwTimeGlobal)
	{
		left = 0;
		return;
	}
	GammaFrameLog::mark("water rings");
	left = _min(left + Device.fTimeDelta * 60, 4.f);
	auto* d = HW.pContext;
	ID3D11ComputeShader* before = nullptr;
	d->CSGetShader(&before, nullptr, nullptr);
	d->CSSetShader(shader, nullptr, 0);
	d->CSSetConstantBuffers(0, 1, &constants);
	// New pushes wait for no step: at a high frame rate a frame may have none.
	for (; left >= 1 || c.now[2]; left = _max(left - 1, 0.f))
	{
		c.now[0] = x;
		c.now[1] = z;
		D3D11_MAPPED_SUBRESOURCE map;
		if (FAILED(d->Map(constants, 0, D3D11_MAP_WRITE_DISCARD, 0, &map))) break;
		CopyMemory(map.pData, &c, sizeof(c));
		d->Unmap(constants, 0);
		ID3D11UnorderedAccessView* none = nullptr;
		ID3D11ShaderResourceView* nothing = nullptr;
		d->CSSetShaderResources(0, 1, &nothing);
		d->CSSetUnorderedAccessViews(0, 1, &writes[1 - front], nullptr);
		d->CSSetShaderResources(0, 1, &reads[front]);
		d->Dispatch(Side / 8, Side / 8, 1);
		d->CSSetUnorderedAccessViews(0, 1, &none, nullptr);
		d->CSSetShaderResources(0, 1, &nothing);
		front = 1 - front;
		c.then[0] = x;
		c.then[1] = z;
		c.now[2] = 0;
	}
	d->CSSetShader(before, nullptr, 0);
	_RELEASE(before);
}

ID3D11ShaderResourceView* copy()
{
	if (!createWet()) return nullptr;
	ID3DBaseTexture* colour = RImplementation.Target->rt_Color->pTexture->surface_get();
	HW.pContext->CopyResource(wetting.copy, colour);
	_RELEASE(colour);
	return wetting.copied;
}

void wet()
{
	if (wetness <= 0 || !g_pGamePersistent || !g_pGameLevel || RImplementation.o.dx10_msaa) return;
	const float now = g_pGamePersistent->Environment().wetness_factor * wetness;
	if (now < .01f || !createWet()) return;
	GammaFrameLog::mark("wet");
	static u32 told = 0;
	if (GammaFrameLog::period && Device.dwTimeGlobal - told > u32(GammaFrameLog::period) * 1000)
	{
		told = Device.dwTimeGlobal;
		Msg("GRE wet: %.2f", now);
	}
	auto* x = HW.pContext;
	CRenderTarget& target = *RImplementation.Target;
	// The shine is read from a copy, since the same picture is drawn into.
	copy();
	Fvector4 v[4];
	v[0].set(Device.vCameraRight.x, Device.vCameraRight.y, Device.vCameraRight.z, 1 / Device.mProject._11);
	v[1].set(Device.vCameraTop.x, Device.vCameraTop.y, Device.vCameraTop.z, 1 / Device.mProject._22);
	v[2].set(Device.vCameraDirection.x, Device.vCameraDirection.y, Device.vCameraDirection.z, 0);
	v[3].set(Device.vCameraPosition.x, Device.vCameraPosition.y, Device.vCameraPosition.z, _min(now * 2, 1.f));
	D3D11_MAPPED_SUBRESOURCE map;
	if (FAILED(x->Map(wetting.constants, 0, D3D11_MAP_WRITE_DISCARD, 0, &map))) return;
	CopyMemory(map.pData, v, sizeof(v));
	x->Unmap(wetting.constants, 0);
	target.u_setrt(target.rt_Color, nullptr, nullptr, nullptr);
	GammaKeepState keep;
	ID3D11ShaderResourceView* views[] = {target.rt_Position->pTexture->get_SRView(), wetting.copied};
	x->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
	x->VSSetShader(wetting.vs, nullptr, 0);
	x->PSSetShader(wetting.ps, nullptr, 0);
	x->PSSetConstantBuffers(0, 1, &wetting.constants);
	x->PSSetShaderResources(0, 2, views);
	x->OMSetBlendState(wetting.blend, nullptr, ~0u);
	x->OMSetDepthStencilState(wetting.depth, 0);
	x->RSSetState(wetting.raster);
	x->Draw(3, 0);
}

void bind()
{
	if (!ready) return;
	Fvector4 v[Lines] = {};
	auto& e = *g_pGamePersistent->Environment().CurrentEnv;
	const Fvector eye = Device.vCameraPosition;
	const float on = _min(amount, 1.f);
	v[0].set((c.then[0] + Side / 2) * Cell, (c.then[1] + Side / 2) * Cell, 1 / (Side * Cell), awake > Device.dwTimeGlobal ? on * 9.f : 0.f);
	ID3D11ShaderResourceView* mirror = GammaRays::water();
	v[1].set(clampr(e.wind_velocity / 900.f, 0.f, 1.f), 1 - on, mirror ? 1.f : 0.f, 0);
	Fvector sun = Fvector().invert(e.sun_dir);
	sun.normalize_safe();
	const float strongest = _max(e.sun_color.x, _max(e.sun_color.y, e.sun_color.z));
	const float hour = g_pGamePersistent->Environment().GetGameTime() / 3600.f;
	// The moon is far weaker than the sun, but its path is what makes night water visible.
	const float gain = (hour < 5 || hour > 21) && strongest > .01f ? _max(1.f, _min(.4f / strongest, 8.f)) : 1.25f;
	v[2].set(sun.x, sun.y, sun.z, sun.y > 0 ? amount * clampr(strongest * 12, 0.f, 1.f) : 0.f);
	v[3].set(e.sun_color.x * gain, e.sun_color.y * gain, e.sun_color.z * gain, 0);
	const GammaClouds::Shade& cloud = GammaClouds::shade();
	if (const Fvector4* k = GammaClouds::numbers()) for (int i = 0; i < 6; ++i) v[5 + i] = k[i];
	v[8].w *= on;
	D3D11_MAPPED_SUBRESOURCE map;
	if (FAILED(HW.pContext->Map(data, 0, D3D11_MAP_WRITE_DISCARD, 0, &map))) return;
	CopyMemory(map.pData, v, sizeof(v));
	HW.pContext->Unmap(data, 0);
	ID3D11ShaderResourceView* views[] = {reads[front], dataView, GammaClouds::dome(), cloud.view, mirror};
	HW.pContext->PSSetShaderResources(Slot, 5, views);
}

void close()
{
	_RELEASE(wetting.vs);
	_RELEASE(wetting.ps);
	_RELEASE(wetting.constants);
	_RELEASE(wetting.blend);
	_RELEASE(wetting.depth);
	_RELEASE(wetting.raster);
	_RELEASE(wetting.copied);
	_RELEASE(wetting.copy);
	wetting.tried = wetting.ready = false;
	_RELEASE(shader);
	_RELEASE(constants);
	_RELEASE(dataView);
	_RELEASE(data);
	for (int i = 0; i < 2; ++i)
	{
		_RELEASE(writes[i]);
		_RELEASE(reads[i]);
		_RELEASE(maps[i]);
	}
	tried = ready = false;
	awake = 0;
	walkers.clear();
}
}
