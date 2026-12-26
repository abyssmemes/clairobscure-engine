#include "stdafx.h"
#pragma hdrstop
#include "GammaCompile.h"
#include "GammaClouds.h"
#include "GammaCloudsShader.h"
#include "GammaHaze.h"
#include "GammaFrameLog.h"
#include "GammaKeepState.h"
#include "../../xrEngine/environment.h"
#include "../../xrEngine/igame_level.h"
#include "../../xrEngine/igame_persistent.h"
#include <d3dcompiler.h>
#include <string>
#include <vector>
#include "../../xrCore/GammaTables.h"

namespace GammaClouds
{
float amount = 1.f;

namespace
{
constexpr float Period = 16384.f;
constexpr u32 Dome = 2048, Side = 512, Turns = 16;

struct Constants { Fvector4 right, up, front, eye, sun, sunColor, skyColor, layer, drift; } c;

struct Map
{
	ID3D11Resource* texture = nullptr;
	ID3D11UnorderedAccessView* write = nullptr;
	ID3D11ShaderResourceView* read = nullptr;
};

struct Gpu
{
	ID3D11ComputeShader *shape = nullptr, *detail = nullptr, *dome = nullptr, *shade = nullptr;
	ID3D11VertexShader* vs = nullptr;
	ID3D11PixelShader *sky = nullptr, *dark = nullptr;
	ID3D11Buffer* constants = nullptr;
	Map shapes, details, domes, shades;
	ID3D11SamplerState *smooth = nullptr, *repeat = nullptr;
	ID3D11BlendState *over = nullptr, *times = nullptr;
	ID3D11DepthStencilState* depth = nullptr;
	ID3D11RasterizerState* raster = nullptr;
	bool tried = false, ready = false;
} gpu;

struct Sort { shared_str word; float v[5]; };
std::vector<Sort> sorts;
float base = 900, speed = 1, sunGain = 1, around = 1, farthest = 14;
float now[5] = {}; // cover, density, top, opacity, shade
Fvector2 drift = {0, 0};
Fvector lastEye = {0, 0, 0};
u32 stepped = 0, turn = 0;
bool fresh = true;
Shade out;

ID3DBlob* compile(const char* body, const char* entry, const char* target)
{
	const std::string text = std::string(GammaCloudsCommon) + body;
	ID3DBlob *code = nullptr, *errors = nullptr;
	if (FAILED(GammaCompile(text.c_str(), text.size(), "GammaClouds", nullptr, nullptr, entry, target, D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code, &errors)))
	{
		Msg("! GRE clouds: %s: %s", entry, errors ? (LPCSTR)errors->GetBufferPointer() : "not compiled");
		_RELEASE(code);
	}
	_RELEASE(errors);
	return code;
}

bool views(Map& m, ID3D11Resource* texture)
{
	m.texture = texture;
	return SUCCEEDED(HW.pDevice->CreateUnorderedAccessView(texture, nullptr, &m.write)) &&
		SUCCEEDED(HW.pDevice->CreateShaderResourceView(texture, nullptr, &m.read));
}
bool flat(Map& m, u32 side, DXGI_FORMAT format)
{
	D3D11_TEXTURE2D_DESC t = {side, side, 1, 1, format, {1, 0}, D3D11_USAGE_DEFAULT, D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS, 0, 0};
	ID3D11Texture2D* texture = nullptr;
	return SUCCEEDED(HW.pDevice->CreateTexture2D(&t, nullptr, &texture)) && views(m, texture);
}
bool cube(Map& m, u32 side)
{
	D3D11_TEXTURE3D_DESC t = {side, side, side, 1, DXGI_FORMAT_R8G8B8A8_UNORM, D3D11_USAGE_DEFAULT, D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS, 0, 0};
	ID3D11Texture3D* texture = nullptr;
	return SUCCEEDED(HW.pDevice->CreateTexture3D(&t, nullptr, &texture)) && views(m, texture);
}

void load()
{
	GammaTables::File file("clouds");
	sorts.clear();
	if (!file)
	{
		Msg("! GRE clouds: no table");
		return;
	}
	CInifile& ini = *file.ini;
	for (const auto& line : ini.r_section("weathers").Data)
	{
		Sort s;
		s.word = line.first;
		if (line.second.size() && sscanf(*line.second, "%f,%f,%f,%f,%f", s.v, s.v + 1, s.v + 2, s.v + 3, s.v + 4) == 5) sorts.push_back(s);
		else Msg("! GRE clouds: cannot read %s", *line.first);
	}
	auto number = [&](LPCSTR k, float& v) { if (ini.line_exist("clouds", k)) v = ini.r_float("clouds", k); };
	number("base", base);
	number("speed", speed);
	number("sun", sunGain);
	number("around", around);
	number("far", farthest);
	Msg("* GRE clouds: table for %u sorts of weather", u32(sorts.size()));
}

void run(ID3D11ComputeShader* shader, u32 slot, Map& to, u32 x, u32 y, u32 z)
{
	auto* k = HW.pContext;
	ID3D11UnorderedAccessView *writes[3] = {}, *none[3] = {};
	writes[slot] = to.write;
	k->CSSetShader(shader, nullptr, 0);
	k->CSSetUnorderedAccessViews(0, 3, writes, nullptr);
	k->Dispatch(x, y, z);
	k->CSSetUnorderedAccessViews(0, 3, none, nullptr);
}

bool send()
{
	D3D11_MAPPED_SUBRESOURCE map;
	if (FAILED(HW.pContext->Map(gpu.constants, 0, D3D11_MAP_WRITE_DISCARD, 0, &map))) return false;
	CopyMemory(map.pData, &c, sizeof(c));
	HW.pContext->Unmap(gpu.constants, 0);
	return true;
}

bool create()
{
	if (gpu.tried) return gpu.ready;
	gpu.tried = true;
	auto* d = HW.pDevice;
	bool ok = true;
	auto cs = [&](const char* entry, ID3D11ComputeShader*& to)
	{
		ID3DBlob* b = compile(GammaCloudsCells, entry, "cs_5_0");
		ok = ok && b && SUCCEEDED(d->CreateComputeShader(b->GetBufferPointer(), b->GetBufferSize(), nullptr, &to));
		_RELEASE(b);
	};
	cs("shapeCS", gpu.shape);
	cs("detailCS", gpu.detail);
	cs("domeCS", gpu.dome);
	cs("shadeCS", gpu.shade);
	ID3DBlob* b = compile(GammaCloudsDraw, "fullVS", "vs_5_0");
	ok = ok && b && SUCCEEDED(d->CreateVertexShader(b->GetBufferPointer(), b->GetBufferSize(), nullptr, &gpu.vs));
	_RELEASE(b);
	for (auto p : {std::make_pair("skyPS", &gpu.sky), std::make_pair("darkPS", &gpu.dark)})
	{
		b = compile(GammaCloudsDraw, p.first, "ps_5_0");
		ok = ok && b && SUCCEEDED(d->CreatePixelShader(b->GetBufferPointer(), b->GetBufferSize(), nullptr, p.second));
		_RELEASE(b);
	}
	D3D11_BUFFER_DESC buffer = {sizeof(Constants), D3D11_USAGE_DYNAMIC, D3D11_BIND_CONSTANT_BUFFER, D3D11_CPU_ACCESS_WRITE, 0, 0};
	ok = ok && SUCCEEDED(d->CreateBuffer(&buffer, nullptr, &gpu.constants));
	ok = ok && cube(gpu.shapes, 128) && cube(gpu.details, 32) && flat(gpu.domes, Dome, DXGI_FORMAT_R16G16B16A16_FLOAT) && flat(gpu.shades, Side, DXGI_FORMAT_R16_FLOAT);

	D3D11_SAMPLER_DESC s = {};
	s.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
	s.MaxLOD = D3D11_FLOAT32_MAX;
	s.AddressU = s.AddressV = s.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
	ok = ok && SUCCEEDED(d->CreateSamplerState(&s, &gpu.smooth));
	s.AddressU = s.AddressV = s.AddressW = D3D11_TEXTURE_ADDRESS_WRAP;
	ok = ok && SUCCEEDED(d->CreateSamplerState(&s, &gpu.repeat));

	for (bool dark : {false, true})
	{
		D3D11_BLEND_DESC blend = {};
		blend.IndependentBlendEnable = TRUE;
		for (u32 i = 0; i < 8; ++i)
		{
			auto& r = blend.RenderTarget[i];
			r.BlendEnable = i < (dark ? 1u : 2u);
			r.SrcBlend = r.SrcBlendAlpha = dark ? D3D11_BLEND_ZERO : D3D11_BLEND_ONE;
			r.DestBlend = dark ? D3D11_BLEND_SRC_COLOR : D3D11_BLEND_INV_SRC_ALPHA;
			r.DestBlendAlpha = dark ? D3D11_BLEND_SRC_ALPHA : D3D11_BLEND_INV_SRC_ALPHA;
			r.BlendOp = r.BlendOpAlpha = D3D11_BLEND_OP_ADD;
			r.RenderTargetWriteMask = !r.BlendEnable ? 0 : dark ? 15 : 7;
		}
		ok = ok && SUCCEEDED(d->CreateBlendState(&blend, dark ? &gpu.times : &gpu.over));
	}
	D3D11_DEPTH_STENCIL_DESC depth = {};
	ok = ok && SUCCEEDED(d->CreateDepthStencilState(&depth, &gpu.depth));
	D3D11_RASTERIZER_DESC raster = {};
	raster.FillMode = D3D11_FILL_SOLID;
	raster.CullMode = D3D11_CULL_NONE;
	raster.DepthClipEnable = TRUE;
	ok = ok && SUCCEEDED(d->CreateRasterizerState(&raster, &gpu.raster));
	if (ok)
	{
		run(gpu.shape, 0, gpu.shapes, 32, 32, 32);
		run(gpu.detail, 0, gpu.details, 8, 8, 8);
		HW.pContext->CSSetShader(nullptr, nullptr, 0);
		load();
	}
	Msg("* GRE clouds: %s", ok ? "ready" : "refused by the video card");
	return gpu.ready = ok;
}

float linear(float v) { return powf(_max(v, 0.f), 2.2f); }

// The hours of one weather share a name, two weathers meet while one turns into the other.
void weather()
{
	auto& env = g_pGamePersistent->Environment();
	auto& e = *env.CurrentEnv;
	float to[5] = {};
	const Sort* found = nullptr;
	for (const Sort& s : sorts)
		if (env.CurrentWeatherName.size() && strstr(*env.CurrentWeatherName, *s.word)) { found = &s; break; }
	if (found) CopyMemory(to, found->v, sizeof(to));
	else CopyMemory(to, now, sizeof(to)), to[0] = to[3] = 0;
	const float step = fresh ? 1.f : clampr(Device.fTimeDelta / 12.f, 0.f, 1.f);
	for (int i = 0; i < 5; ++i) now[i] += (to[i] - now[i]) * step;

	const float wind = clampr(_max(e.wind_velocity, 80.f) * .001f, 0.f, 1.f) * 22 * speed, angle = -e.wind_direction + PI_DIV_2;
	drift.x = fmodf(drift.x + _cos(angle) * wind * Device.fTimeDelta, Period);
	drift.y = fmodf(drift.y + _sin(angle) * wind * Device.fTimeDelta, Period);

	Fvector sun = Fvector().invert(e.sun_dir);
	sun.y = _max(sun.y, .03f);
	sun.normalize_safe();
	c.sun.set(sun.x, sun.y, sun.z, now[0]);
	// At the edge of the sky its light gives way to that of the sky.
	const float up = clampr(sun.y / .12f, .15f, 1.f);
	c.sunColor.set(linear(e.sun_color.x) * sunGain * up, linear(e.sun_color.y) * sunGain * up, linear(e.sun_color.z) * sunGain * up, now[1]);
	c.skyColor.set(linear(e.fog_color.x) * around, linear(e.fog_color.y) * around, linear(e.fog_color.z) * around, now[3] * _min(amount, 1.f));
	out.strength = now[4] * _min(amount, 1.f) * clampr((sun.y - .03f) / .15f, 0.f, 1.f);
	c.layer.set(base, _max(now[2], 200.f), farthest * 1000, out.strength);

	static u32 told = 0;
	if (GammaFrameLog::period && Device.dwTimeGlobal - told > u32(GammaFrameLog::period) * 1000)
	{
		told = Device.dwTimeGlobal;
		Msg("GRE clouds: %s cover %.2f opacity %.2f, sun %.2f %.2f %.2f from %.2f, sky %.2f %.2f %.2f", *env.CurrentWeatherName, now[0], now[3],
			e.sun_color.x, e.sun_color.y, e.sun_color.z, sun.y, e.fog_color.x, e.fog_color.y, e.fog_color.z);
	}
}

void full(ID3D11PixelShader* shader, ID3D11BlendState* blend, ID3D11ShaderResourceView* a, ID3D11ShaderResourceView* b, ID3D11ShaderResourceView* d)
{
	auto* x = HW.pContext;
	GammaKeepState keep;
	ID3D11ShaderResourceView* maps[] = {a, b, d};
	ID3D11SamplerState* samplers[] = {gpu.smooth, gpu.repeat};
	x->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
	x->VSSetShader(gpu.vs, nullptr, 0);
	x->PSSetShader(shader, nullptr, 0);
	x->PSSetConstantBuffers(0, 1, &gpu.constants);
	x->PSSetShaderResources(0, 3, maps);
	x->PSSetSamplers(0, 2, samplers);
	x->OMSetBlendState(blend, nullptr, ~0u);
	x->OMSetDepthStencilState(gpu.depth, 0);
	x->RSSetState(gpu.raster);
	x->Draw(3, 0);
}

bool active() { return stepped == Device.dwFrame; }
}

const Shade& shade()
{
	if (!active()) out.strength = 0;
	return out;
}

ID3D11ShaderResourceView* dome() { return active() ? gpu.domes.read : nullptr; }
const Fvector4* numbers() { return active() ? &c.eye : nullptr; }

void step()
{
	static u32 seen = GammaTables::version;
	if (GammaTables::again(seen)) load();
	if (amount <= 0 || !g_pGameLevel || !g_pGamePersistent || Device.m_SecondViewport.IsSVPFrame() || RImplementation.o.dx10_msaa || !create()) return;
	const Fvector eye = Device.vCameraPosition;
	if (eye.distance_to(lastEye) > 300) fresh = true;
	lastEye = eye;
	weather();
	if (now[3] < .01f || now[0] < .01f)
	{
		fresh = true;
		return;
	}
	GammaFrameLog::mark("clouds");
	stepped = Device.dwFrame;
	c.right.set(Device.vCameraRight.x, Device.vCameraRight.y, Device.vCameraRight.z, 1 / Device.mProject._11);
	c.up.set(Device.vCameraTop.x, Device.vCameraTop.y, Device.vCameraTop.z, 1 / Device.mProject._22);
	c.front.set(Device.vCameraDirection.x, Device.vCameraDirection.y, Device.vCameraDirection.z, 0);
	c.eye.set(eye.x, eye.y, eye.z, linear(GammaHaze::exposure()));

	auto* x = HW.pContext;
	ID3D11ComputeShader* before = nullptr;
	x->CSGetShader(&before, nullptr, nullptr);
	ID3D11ShaderResourceView *reads[] = {gpu.shapes.read, gpu.details.read}, *none[2] = {};
	ID3D11SamplerState* samplers[] = {gpu.smooth, gpu.repeat};
	x->CSSetConstantBuffers(0, 1, &gpu.constants);
	x->CSSetShaderResources(0, 2, reads);
	x->CSSetSamplers(0, 2, samplers);
	static const u8 order[Turns] = {0, 10, 2, 8, 5, 15, 7, 13, 1, 11, 3, 9, 4, 14, 6, 12};
	for (u32 i = 0; i < (fresh ? Turns : 1); ++i)
	{
		c.drift.set(drift.x, drift.y, 1 / Period, order[++turn % Turns]);
		if (!send()) break;
		run(gpu.shade, 2, gpu.shades, Side / 32, Side / 32, 1);
		run(gpu.dome, 1, gpu.domes, Dome / 32, Dome / 32, 1);
	}
	x->CSSetShaderResources(0, 2, none);
	x->CSSetShader(before, nullptr, 0);
	_RELEASE(before);
	fresh = false;
	out.view = gpu.shades.read;
	out.place.set(drift.x, drift.y, 1 / Period, base);
}

void darken()
{
	if (!active() || out.strength < .01f) return;
	GammaFrameLog::mark("clouds");
	RImplementation.Target->phase_accumulator();
	full(gpu.dark, gpu.times, nullptr, gpu.shades.read, RImplementation.Target->rt_Position->pTexture->get_SRView());
}

void draw()
{
	if (!active()) return;
	GammaFrameLog::mark("clouds");
	full(gpu.sky, gpu.over, gpu.domes.read, nullptr, nullptr);
	GammaFrameLog::mark("combine");
}

void close()
{
	for (auto** s : {&gpu.shape, &gpu.detail, &gpu.dome, &gpu.shade}) _RELEASE(*s);
	_RELEASE(gpu.vs);
	_RELEASE(gpu.sky);
	_RELEASE(gpu.dark);
	_RELEASE(gpu.constants);
	for (Map* m : {&gpu.shapes, &gpu.details, &gpu.domes, &gpu.shades})
	{
		_RELEASE(m->write);
		_RELEASE(m->read);
		_RELEASE(m->texture);
	}
	_RELEASE(gpu.smooth);
	_RELEASE(gpu.repeat);
	_RELEASE(gpu.over);
	_RELEASE(gpu.times);
	_RELEASE(gpu.depth);
	_RELEASE(gpu.raster);
	gpu.tried = gpu.ready = false;
	fresh = true;
	stepped = 0;
	out = Shade();
}
}
