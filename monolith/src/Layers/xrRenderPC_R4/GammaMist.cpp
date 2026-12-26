#include "stdafx.h"
#pragma hdrstop
#include "GammaCompile.h"
#include "GammaMist.h"
#include "GammaMistShader.h"
#include "GammaClouds.h"
#include "GammaAir.h"
#include "GammaHaze.h"
#include "GammaGlow.h"
#include "GammaSmoke.h"
#include "GammaFrameLog.h"
#include "GammaKeepState.h"
#include "../../xrEngine/environment.h"
#include "../../xrEngine/GameMtlLib.h"
#include "../../xrEngine/igame_level.h"
#include "../../xrEngine/igame_persistent.h"
#include "../../xrCDB/xr_area.h"
#include <d3dcompiler.h>
#include <string>
#include <vector>
#include "../../xrCore/GammaTables.h"

namespace GammaMist
{
float amount = 1.f;

namespace
{
constexpr u32 X = 160, Y = 90, Z = 64, Lamps = 16;
constexpr int Side = 64, Rays = 48;
constexpr float Cell = 8.f, Unknown = -9000.f;

struct Constants
{
	Fmatrix shadow;
	Fvector4 right, up, front, right0, up0, front0, eye, moved, low, haze, sunDir, sunColor, skyColor, wind, landGrid, coverGrid, jitter, glow, smoke, clouds;
	int cascade[4];
	Fvector4 lampPos[Lamps], lampDir[Lamps], lampColor[Lamps];
};
static_assert(sizeof(Constants) == 64 + 20 * 16 + 16 + Lamps * 48, "constants of the mist");

struct Volume
{
	ID3D11Texture3D* texture = nullptr;
	ID3D11UnorderedAccessView* write = nullptr;
	ID3D11ShaderResourceView* read = nullptr;
};

struct Gpu
{
	ID3D11ComputeShader *sun = nullptr, *light = nullptr, *sum = nullptr;
	ID3D11VertexShader* vs = nullptr;
	ID3D11PixelShader* ps = nullptr;
	ID3D11Buffer* constants = nullptr;
	Volume seen, lit[2], air, noise;
	ID3D11Texture2D* land = nullptr;
	ID3D11ShaderResourceView* landView = nullptr;
	ID3D11SamplerState *smooth = nullptr, *repeat = nullptr, *compare = nullptr;
	ID3D11BlendState* blend = nullptr;
	ID3D11DepthStencilState* depth = nullptr;
	ID3D11RasterizerState* raster = nullptr;
	bool tried = false, ready = false;
} gpu;

Constants c;
Fvector lastEye = {0, 0, 0};
u32 stepped = 0, turn = 0;
bool fresh = true;
float wet = 0; // the ground remembers the rain
u32 lastFrame = 0;

struct Table
{
	float low = 0, height = 4, haze = 0, hazeHeight = 60, indoors = 0, noise = 0, water = 0, sun = 1, around = 1, lamps = 1;
	Fvector4 morning, evening;
	float day = 1, night = 1, rain = 1, after = 0, foggy = 1, windy = 1;
} table;
struct Area
{
	Fvector4 box;
	float share;
	Fvector tint;
};
std::vector<Area> areas;

struct Ground
{
	int x = INT_MIN, z = 0;
	float height = Unknown, water = 0;
	u32 again = 0;
} grounds[Side * Side];
u32 order[Side * Side];

ID3DBlob* compile(const char* body, const char* entry, const char* target)
{
	const std::string text = std::string(GammaMistCommon) + body;
	ID3DBlob *code = nullptr, *errors = nullptr;
	if (FAILED(GammaCompile(text.c_str(), text.size(), "GammaMist", nullptr, nullptr, entry, target, D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code, &errors)))
	{
		Msg("! GRE mist: %s: %s", entry, errors ? (LPCSTR)errors->GetBufferPointer() : "not compiled");
		_RELEASE(code);
	}
	_RELEASE(errors);
	return code;
}

bool volume(Volume& v, u32 x, u32 y, u32 z, DXGI_FORMAT format, const D3D11_SUBRESOURCE_DATA* data = nullptr)
{
	D3D11_TEXTURE3D_DESC t = {x, y, z, 1, format, D3D11_USAGE_DEFAULT, u32(D3D11_BIND_SHADER_RESOURCE | (data ? 0 : D3D11_BIND_UNORDERED_ACCESS)), 0, 0};
	return SUCCEEDED(HW.pDevice->CreateTexture3D(&t, data, &v.texture)) &&
		(data || SUCCEEDED(HW.pDevice->CreateUnorderedAccessView(v.texture, nullptr, &v.write))) &&
		SUCCEEDED(HW.pDevice->CreateShaderResourceView(v.texture, nullptr, &v.read));
}

float between(float a, float b, float x)
{
	x = clampr((x - a) / (b - a), 0.f, 1.f);
	return x * x * (3 - 2 * x);
}

void load()
{
	GammaTables::File file("mist");
	table = Table();
	areas.clear();
	if (!file)
	{
		Msg("! GRE mist: no table");
		return;
	}
	CInifile& ini = *file.ini;
	auto number = [&](LPCSTR k, float& v) { if (ini.line_exist("mist", k)) v = ini.r_float("mist", k); };
	number("low", table.low);
	number("height", table.height);
	number("haze", table.haze);
	number("haze_height", table.hazeHeight);
	number("indoors", table.indoors);
	number("clumps", table.noise);
	number("water", table.water);
	number("sun", table.sun);
	number("around", table.around);
	number("lamps", table.lamps);
	number("day", table.day);
	number("night", table.night);
	number("rain", table.rain);
	number("after_rain", table.after);
	number("foggy", table.foggy);
	number("windy", table.windy);
	table.morning = ini.line_exist("mist", "morning") ? ini.r_fvector4("mist", "morning") : Fvector4().set(4, 6, 8, 10);
	table.evening = ini.line_exist("mist", "evening") ? ini.r_fvector4("mist", "evening") : Fvector4().set(18, 20, 22, 24);
	if (ini.section_exist("areas"))
		for (const auto& line : ini.r_section("areas").Data)
		{
			Area a;
			if (line.second.size() && sscanf(*line.second, "%f,%f,%f,%f,%f,%f,%f,%f", &a.box.x, &a.box.y, &a.box.z, &a.box.w,
				&a.share, &a.tint.x, &a.tint.y, &a.tint.z) == 8) areas.push_back(a);
			else Msg("! GRE mist: cannot read the area %s", *line.first);
		}
	Msg("* GRE mist: table with %u areas", u32(areas.size()));
}

bool create()
{
	if (gpu.tried) return gpu.ready;
	gpu.tried = true;
	auto* d = HW.pDevice;
	ID3DBlob* code[] = {compile(GammaMistCells, "sunCS", "cs_5_0"), compile(GammaMistCells, "lightCS", "cs_5_0"),
		compile(GammaMistCells, "sumCS", "cs_5_0"), compile(GammaMistDraw, "mistVS", "vs_5_0"), compile(GammaMistDraw, "mistPS", "ps_5_0")};
	bool ok = code[0] && code[1] && code[2] && code[3] && code[4];
	if (ok)
		ok = SUCCEEDED(d->CreateComputeShader(code[0]->GetBufferPointer(), code[0]->GetBufferSize(), nullptr, &gpu.sun)) &&
			SUCCEEDED(d->CreateComputeShader(code[1]->GetBufferPointer(), code[1]->GetBufferSize(), nullptr, &gpu.light)) &&
			SUCCEEDED(d->CreateComputeShader(code[2]->GetBufferPointer(), code[2]->GetBufferSize(), nullptr, &gpu.sum)) &&
			SUCCEEDED(d->CreateVertexShader(code[3]->GetBufferPointer(), code[3]->GetBufferSize(), nullptr, &gpu.vs)) &&
			SUCCEEDED(d->CreatePixelShader(code[4]->GetBufferPointer(), code[4]->GetBufferSize(), nullptr, &gpu.ps));
	for (auto& b : code) _RELEASE(b);

	D3D11_BUFFER_DESC b = {sizeof(Constants), D3D11_USAGE_DYNAMIC, D3D11_BIND_CONSTANT_BUFFER, D3D11_CPU_ACCESS_WRITE, 0, 0};
	ok = ok && SUCCEEDED(d->CreateBuffer(&b, nullptr, &gpu.constants));
	ok = ok && volume(gpu.seen, X, Y, Z, DXGI_FORMAT_R32_FLOAT) && volume(gpu.lit[0], X, Y, Z, DXGI_FORMAT_R16G16B16A16_FLOAT) &&
		volume(gpu.lit[1], X, Y, Z, DXGI_FORMAT_R16G16B16A16_FLOAT) && volume(gpu.air, X, Y, Z, DXGI_FORMAT_R16G16B16A16_FLOAT);

	// Smooth clumps that repeat without a seam: a 32 cube blown up from cubes of 4, 8 and 16 random values.
	std::vector<u8> cloud(32 * 32 * 32);
	{
		CRandom random(4711);
		std::vector<float> sum(cloud.size(), 0.f);
		float weight = .55f;
		for (int n : {4, 8, 16})
		{
			std::vector<float> dots(n * n * n);
			for (float& v : dots) v = random.randF();
			const int step = 32 / n;
			auto dot = [&](int x, int y, int z) { return dots[((z % n) * n + y % n) * n + x % n]; };
			auto ease = [&](int v) { const float f = float(v % step) / step; return f * f * (3 - 2 * f); };
			auto mix = [](float a, float b, float t) { return a + (b - a) * t; };
			for (int z = 0, i = 0; z < 32; ++z)
				for (int y = 0; y < 32; ++y)
					for (int x = 0; x < 32; ++x, ++i)
					{
						const int a = x / step, e = y / step, f = z / step;
						const float u = ease(x), v = ease(y);
						const float l = mix(mix(dot(a, e, f), dot(a + 1, e, f), u), mix(dot(a, e + 1, f), dot(a + 1, e + 1, f), u), v);
						const float h = mix(mix(dot(a, e, f + 1), dot(a + 1, e, f + 1), u), mix(dot(a, e + 1, f + 1), dot(a + 1, e + 1, f + 1), u), v);
						sum[i] += weight * mix(l, h, ease(z));
					}
			weight *= .5f;
		}
		for (u32 i = 0; i < cloud.size(); ++i) cloud[i] = u8(clampr(sum[i] / .9625f, 0.f, 1.f) * 255);
	}
	const D3D11_SUBRESOURCE_DATA data = {cloud.data(), 32, 32 * 32};
	ok = ok && volume(gpu.noise, 32, 32, 32, DXGI_FORMAT_R8_UNORM, &data);

	D3D11_TEXTURE2D_DESC t = {u32(Side), u32(Side), 1, 1, DXGI_FORMAT_R32G32B32A32_FLOAT, {1, 0}, D3D11_USAGE_DEFAULT, D3D11_BIND_SHADER_RESOURCE, 0, 0};
	ok = ok && SUCCEEDED(d->CreateTexture2D(&t, nullptr, &gpu.land)) && SUCCEEDED(d->CreateShaderResourceView(gpu.land, nullptr, &gpu.landView));

	D3D11_SAMPLER_DESC s = {};
	s.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
	s.AddressU = s.AddressV = s.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
	s.MaxLOD = D3D11_FLOAT32_MAX;
	ok = ok && SUCCEEDED(d->CreateSamplerState(&s, &gpu.smooth));
	s.AddressU = s.AddressV = s.AddressW = D3D11_TEXTURE_ADDRESS_WRAP;
	ok = ok && SUCCEEDED(d->CreateSamplerState(&s, &gpu.repeat));
	s.AddressU = s.AddressV = s.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
	s.Filter = D3D11_FILTER_COMPARISON_MIN_MAG_LINEAR_MIP_POINT;
	s.ComparisonFunc = D3D11_COMPARISON_LESS_EQUAL;
	ok = ok && SUCCEEDED(d->CreateSamplerState(&s, &gpu.compare));

	D3D11_BLEND_DESC blend = {};
	blend.IndependentBlendEnable = TRUE;
	auto& r = blend.RenderTarget[0];
	r.BlendEnable = TRUE;
	r.SrcBlend = r.SrcBlendAlpha = D3D11_BLEND_ONE;
	r.DestBlend = r.DestBlendAlpha = D3D11_BLEND_SRC_ALPHA;
	r.BlendOp = r.BlendOpAlpha = D3D11_BLEND_OP_ADD;
	r.RenderTargetWriteMask = 7;
	for (u32 i = 1; i < 8; ++i)
	{
		blend.RenderTarget[i] = r;
		blend.RenderTarget[i].BlendEnable = FALSE;
		blend.RenderTarget[i].RenderTargetWriteMask = 0;
	}
	ok = ok && SUCCEEDED(d->CreateBlendState(&blend, &gpu.blend));
	D3D11_DEPTH_STENCIL_DESC depth = {};
	ok = ok && SUCCEEDED(d->CreateDepthStencilState(&depth, &gpu.depth));
	D3D11_RASTERIZER_DESC raster = {};
	raster.FillMode = D3D11_FILL_SOLID;
	raster.CullMode = D3D11_CULL_NONE;
	raster.DepthClipEnable = TRUE;
	ok = ok && SUCCEEDED(d->CreateRasterizerState(&raster, &gpu.raster));

	for (u32 i = 0; i < Side * Side; ++i) order[i] = i;
	std::sort(order, order + Side * Side, [](u32 l, u32 r)
	{
		auto far2 = [](u32 i) { const float x = i % Side - 31.5f, z = i / Side - 31.5f; return x * x + z * z; };
		return far2(l) < far2(r);
	});
	load();
	Msg("* GRE mist: %s", ok ? "ready" : "refused by the video card");
	return gpu.ready = ok;
}

// The height of the ground around, 512 m wide. Mist fills what is lower than its surroundings.
void ground(const Fvector& eye)
{
	const int x0 = iFloor(eye.x / Cell) - Side / 2, z0 = iFloor(eye.z / Cell) - Side / 2;
	int left = fresh ? 400 : Rays;
	bool changed = false;
	for (u32 i : order)
	{
		const int x = x0 + int(i % Side), z = z0 + int(i / Side);
		Ground& g = grounds[u32(z) % Side * Side + u32(x) % Side];
		if (g.x == x && g.z == z && (g.height > Unknown || Device.dwTimeGlobal < g.again)) continue;
		g = Ground();
		g.x = x;
		g.z = z;
		g.again = Device.dwTimeGlobal + 3000;
		changed = true;
		collide::rq_result hit;
		const Fvector from = {(x + .5f) * Cell, eye.y + 90, (z + .5f) * Cell};
		if (g_pGameLevel->ObjectSpace.RayPick(from, Fvector().set(0, -1, 0), 900, collide::rqtStatic, hit, nullptr))
		{
			g.height = from.y - hit.range;
			const SGameMtl* m = hit.element >= 0 ? GMLib.GetMaterialByIdx(g_pGameLevel->ObjectSpace.GetStaticTris()[hit.element].material) : nullptr;
			g.water = m && (m->Flags.test(SGameMtl::flLiquid) || strstr(*m->m_Name, "water")) ? 1.f : 0.f;
		}
		if (!--left) break;
	}
	c.landGrid.set(x0 * Cell, z0 * Cell, Cell, 0);
	static int lastX = INT_MIN, lastZ = 0;
	if (!changed && lastX == x0 && lastZ == z0) return;
	lastX = x0;
	lastZ = z0;
	static float height[Side * Side], water[Side * Side], next[Side * Side];
	// Where nothing is known yet the land is as low as it gets around, otherwise a flying camera would take the mist along.
	float lowest = 1e6f;
	for (const Ground& g : grounds)
		if (g.height > Unknown && _abs(g.x * Cell - eye.x) < Side * Cell && _abs(g.z * Cell - eye.z) < Side * Cell) lowest = _min(lowest, g.height);
	if (lowest > 1e5f) lowest = eye.y - 1.7f;
	for (int i = 0; i < Side * Side; ++i)
	{
		const Ground& g = grounds[u32(z0 + i / Side) % Side * Side + u32(x0 + i % Side) % Side];
		height[i] = g.height > Unknown ? g.height : lowest;
		water[i] = g.water;
	}
	// The lowest of the neighbours takes away trees and roofs, then it is smoothed.
	for (int pass = 0; pass < 4; ++pass)
	{
		for (int z = 0; z < Side; ++z)
			for (int x = 0; x < Side; ++x)
			{
				float least = 1e6f, sum = 0, count = 0, wide = 0;
				for (int k = _max(z - 1, 0); k <= _min(z + 1, Side - 1); ++k)
					for (int n = _max(x - 1, 0); n <= _min(x + 1, Side - 1); ++n)
					{
						least = _min(least, height[k * Side + n]);
						sum += height[k * Side + n];
						count += 1;
					}
				next[z * Side + x] = pass == 0 ? least : sum / count;
			}
		CopyMemory(height, next, sizeof(height));
	}
	for (int pass = 0; pass < 2; ++pass)
	{
		for (int z = 0; z < Side; ++z)
			for (int x = 0; x < Side; ++x)
			{
				float sum = 0, count = 0;
				for (int k = _max(z - 1, 0); k <= _min(z + 1, Side - 1); ++k)
					for (int n = _max(x - 1, 0); n <= _min(x + 1, Side - 1); ++n) { sum += water[k * Side + n]; count += 1; }
				next[z * Side + x] = sum / count;
			}
		CopyMemory(water, next, sizeof(water));
	}
	static Fvector4 pixels[Side * Side];
	for (int i = 0; i < Side * Side; ++i) pixels[i].set(height[i], _min(water[i] * 1.6f, 1.f), 0, 0);
	HW.pContext->UpdateSubresource(gpu.land, 0, nullptr, pixels, Side * sizeof(Fvector4), 0);
}

float linear(float v) { return powf(_max(v, 0.f), 2.2f); }

void weather(const Fvector& eye)
{
	auto& env = g_pGamePersistent->Environment();
	auto& now = *env.CurrentEnv;
	const float hour = env.GetGameTime() / 3600.f;
	auto span = [&](const Fvector4& s) { return between(s.x, s.y, hour) * (1 - between(s.z, s.w, hour)); };
	const float day = between(5, 7, hour) * (1 - between(20, 22, hour));
	const float rain = clampr(now.rain_density, 0.f, 1.f), thick = 1 - between(150, 350, now.fog_distance / gre_far_now);
	wet = clampr(wet + Device.fTimeDelta * (rain > .1f ? rain / 60.f : -1 / 400.f), 0.f, 1.f);
	const float wind = clampr(_max(now.wind_velocity, 60.f) * .001f, 0.f, 1.f);

	float share = 1, sum = 1;
	Fvector tint = {1, 1, 1};
	for (const Area& a : areas)
	{
		const float dx = _max(a.box.x - eye.x, eye.x - a.box.z), dz = _max(a.box.y - eye.z, eye.z - a.box.w);
		const float in = 1 - between(-50, 50, _max(dx, dz));
		if (in <= 0) continue;
		const float w = in / (1.001f - in);
		sum += w;
		share += w * a.share;
		tint.mad(a.tint, w);
	}
	share /= sum;
	tint.div(sum);

	float when = table.night + (table.day - table.night) * day;
	when = _max(when, _max(span(table.morning), span(table.evening)));
	const float low = amount * share * table.low * (when + table.after * wet * (1 - rain)) * (1 + (table.rain - 1) * rain) *
		(1 + (table.foggy - 1) * thick) * (1 + (table.windy - 1) * between(.3f, .8f, wind));
	c.low.set(low, table.height * (1 + thick), table.noise, table.water);
	c.haze.set(amount * table.haze * (1 + (table.foggy - 1) * thick * .5f), table.hazeHeight, amount * table.indoors, linear(GammaHaze::exposure()));
	c.sunDir.set(now.sun_dir.x, now.sun_dir.y, now.sun_dir.z, table.sun);
	c.sunColor.set(linear(now.sun_color.x), linear(now.sun_color.y), linear(now.sun_color.z), table.around);
	c.skyColor.x = linear(now.fog_color.x * tint.x);
	c.skyColor.y = linear(now.fog_color.y * tint.y);
	c.skyColor.z = linear(now.fog_color.z * tint.z);
	if (const GammaGlow::Air& g = GammaGlow::air(); g.share > 0)
	{
		auto to = [&](float& v, float t) { v += (t - v) * g.share; };
		to(c.low.x, c.low.x * g.low);
		to(c.haze.x, amount * g.density);
		to(c.haze.y, g.height);
		to(c.sunDir.w, g.sun);
		to(c.sunColor.w, g.around);
		to(c.skyColor.x, c.skyColor.x * linear(g.shade.x));
		to(c.skyColor.y, c.skyColor.y * linear(g.shade.y));
		to(c.skyColor.z, c.skyColor.z * linear(g.shade.z));
		c.glow.set(g.ground.x * g.share, g.ground.y * g.share, g.ground.z * g.share, 0);
	}
	else c.glow.set(0, 0, 0, 0);
	if (gre_under > 0)
	{
		// Muddy water around the camera hides the sky too. Its colour is already in the haze of the weather.
		auto to = [&](float& v, float t) { v += (t - v) * gre_under; };
		to(c.low.x, 0);
		to(c.haze.x, .32f);
		to(c.haze.y, 1e5f);
		to(c.haze.z, .32f);
		to(c.sunDir.w, table.sun * .12f);
		to(c.sunColor.w, 1.f);
	}
	const float angle = -now.wind_direction + PI_DIV_2, speed = .25f + 3 * wind;
	c.wind.set(_cos(angle) * speed, _sin(angle) * speed, 0, 0);

	static u32 told = 0;
	if (GammaFrameLog::period && Device.dwTimeGlobal - told > u32(GammaFrameLog::period) * 1000)
	{
		told = Device.dwTimeGlobal;
		Msg("GRE mist: hour %.1f wind %.2f rain %.2f wet %.2f fog %.0f share %.2f: low %.4f haze %.4f, sun %.2f %.2f %.2f, sky %.2f %.2f %.2f, lamps %.0f",
			hour, wind, rain, wet, now.fog_distance, share, c.low.x, c.haze.x, now.sun_color.x, now.sun_color.y, now.sun_color.z,
			now.fog_color.x, now.fog_color.y, now.fog_color.z, c.skyColor.w);
	}
}

void lamps(const Fvector& eye)
{
	std::vector<light*> close;
	CFrustum view;
	view.CreateFromMatrix(Device.mFullTransform, FRUSTUM_P_LRTB | FRUSTUM_P_FAR);
	auto take = [&](const xr_vector<light*>& list)
	{
		// Those that GAMMA draws with their own cone of light are left to it.
		for (light* l : list)
			if (!l->flags.bVolumetric && l->position.distance_to(eye) < 90 && view.testSphere_dirty(l->position, l->range)) close.push_back(l);
	};
	for (light_Package* p : {&RImplementation.LP_normal, &RImplementation.LP_pending})
	{
		take(p->v_point);
		take(p->v_spot);
		take(p->v_shadowed);
	}
	const u32 count = _min(u32(close.size()), Lamps);
	std::partial_sort(close.begin(), close.begin() + count, close.end(), [&](light* l, light* r)
	{
		return l->position.distance_to_sqr(eye) < r->position.distance_to_sqr(eye);
	});
	for (u32 i = 0; i < count; ++i)
	{
		const light& l = *close[i];
		const float fade = table.lamps * (1 - between(60, 90, l.position.distance_to(eye)));
		c.lampPos[i].set(l.position.x - eye.x, l.position.y - eye.y, l.position.z - eye.z, l.range);
		c.lampDir[i].set(l.direction.x, l.direction.y, l.direction.z, l.flags.type == IRender_Light::SPOT ? _cos(l.cone * .5f) : -2.f);
		c.lampColor[i].set(linear(l.color.r) * fade, linear(l.color.g) * fade, linear(l.color.b) * fade, 0);
	}
	c.skyColor.w = float(count);
}

void compute(ID3D11ComputeShader* shader, ID3D11ShaderResourceView* const (&views)[10], ID3D11UnorderedAccessView* first,
	ID3D11UnorderedAccessView* second, u32 depth)
{
	auto* x = HW.pContext;
	D3D11_MAPPED_SUBRESOURCE map;
	if (FAILED(x->Map(gpu.constants, 0, D3D11_MAP_WRITE_DISCARD, 0, &map))) return;
	CopyMemory(map.pData, &c, sizeof(c));
	x->Unmap(gpu.constants, 0);
	ID3D11ComputeShader* before = nullptr;
	x->CSGetShader(&before, nullptr, nullptr);
	ID3D11SamplerState* samplers[] = {gpu.smooth, gpu.repeat, gpu.compare};
	ID3D11UnorderedAccessView *writes[] = {first, second}, *none[2] = {};
	ID3D11ShaderResourceView* empty[10] = {};
	x->CSSetShader(shader, nullptr, 0);
	x->CSSetConstantBuffers(0, 1, &gpu.constants);
	x->CSSetShaderResources(0, 10, views);
	x->CSSetSamplers(0, 3, samplers);
	x->CSSetUnorderedAccessViews(0, 2, writes, nullptr);
	x->Dispatch(X / 8, (Y + 7) / 8, depth);
	x->CSSetUnorderedAccessViews(0, 2, none, nullptr);
	x->CSSetShaderResources(0, 10, empty);
	x->CSSetShader(before, nullptr, 0);
	_RELEASE(before);
}

float halton(u32 i, u32 base)
{
	float f = 1, r = 0;
	for (; i; i /= base) r += (f /= base) * (i % base);
	return r;
}
}

bool active() { return stepped == Device.dwFrame; }

void step()
{
	static u32 seen = GammaTables::version;
	if (GammaTables::again(seen)) load();
	if (amount <= 0 || !g_pGameLevel || !g_pGamePersistent || Device.m_SecondViewport.IsSVPFrame() || RImplementation.o.dx10_msaa || !create())
	{
		if (!Device.m_SecondViewport.IsSVPFrame()) fresh = true;
		return;
	}
	GammaFrameLog::mark("mist");
	const Fvector eye = Device.vCameraPosition;
	if (eye.distance_to(lastEye) > 20 || Device.dwFrame > lastFrame + 4) fresh = true;
	stepped = lastFrame = Device.dwFrame;
	c.right0 = c.right;
	c.up0 = c.up;
	c.front0 = c.front;
	c.right.set(Device.vCameraRight.x, Device.vCameraRight.y, Device.vCameraRight.z, 1 / Device.mProject._11);
	c.up.set(Device.vCameraTop.x, Device.vCameraTop.y, Device.vCameraTop.z, 1 / Device.mProject._22);
	c.front.set(Device.vCameraDirection.x, Device.vCameraDirection.y, Device.vCameraDirection.z, 0);
	c.moved.set(eye.x - lastEye.x, eye.y - lastEye.y, eye.z - lastEye.z, fresh ? 0.f : .93f);
	lastEye = eye;
	c.eye.set(eye.x, eye.y, eye.z, fmodf(Device.fTimeGlobal, 3600.f));
	++turn;
	const u32 k = turn % 16 + 1;
	c.jitter.set(halton(k, 2), halton(k, 3), halton(k, 5), float(turn % 16));
	lamps(eye); // the lists are empty again by the time of draw
	ground(eye);
	weather(eye);
	const float none[4] = {-1, -1, -1, -1};
	HW.pContext->ClearUnorderedAccessViewFloat(gpu.seen.write, none);
}

void shade(const Fmatrix& sun, u32 cascade)
{
	if (!active()) return;
	Fmatrix place;
	place.translate(Device.vCameraPosition);
	c.shadow.mul(sun, place);
	c.cascade[0] = cascade;
	compute(gpu.sun, {RImplementation.Target->rt_smap_depth->pTexture->get_SRView()}, gpu.seen.write, nullptr, Z / 8);
}

void draw()
{
	if (!active()) return;
	GammaFrameLog::mark("mist");
	ID3D11ShaderResourceView* cover[2] = {};
	Fvector corner;
	const bool known = GammaAir::cover(cover, corner);
	c.coverGrid.set(corner.x, corner.z, corner.y, known);
	const GammaClouds::Shade& cloud = GammaClouds::shade();
	c.clouds.set(cloud.place.x, cloud.place.y, cloud.place.w, cloud.view ? cloud.strength : 0.f);
	GammaSmoke::step(c.wind.x, c.wind.y);
	Fvector from;
	ID3D11ShaderResourceView* smoke = GammaSmoke::view(from);
	c.smoke.set(from.x, from.y, from.z, smoke != nullptr);
	GammaFrameLog::mark("mist");
	Volume &now = gpu.lit[turn & 1], &old = gpu.lit[~turn & 1];
	compute(gpu.light, {nullptr, cover[0], cover[1], gpu.landView, gpu.noise.read, old.read, gpu.seen.read, nullptr, smoke, cloud.view}, nullptr, now.write, Z / 8);
	compute(gpu.sum, {nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, now.read}, nullptr, gpu.air.write, 1);
	fresh = false;

	auto* x = HW.pContext;
	GammaKeepState keep;
	ID3D11ShaderResourceView* views[] = {gpu.air.read, RImplementation.Target->rt_Position->pTexture->get_SRView()};
	x->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
	x->VSSetShader(gpu.vs, nullptr, 0);
	x->PSSetShader(gpu.ps, nullptr, 0);
	x->PSSetConstantBuffers(0, 1, &gpu.constants);
	x->PSSetShaderResources(0, 2, views);
	x->PSSetSamplers(0, 1, &gpu.smooth);
	x->OMSetBlendState(gpu.blend, nullptr, ~0u);
	x->OMSetDepthStencilState(gpu.depth, 0);
	x->RSSetState(gpu.raster);
	x->Draw(3, 0);
	GammaFrameLog::mark("postprocess");
}

void close()
{
	_RELEASE(gpu.sun);
	_RELEASE(gpu.light);
	_RELEASE(gpu.sum);
	_RELEASE(gpu.vs);
	_RELEASE(gpu.ps);
	_RELEASE(gpu.constants);
	for (Volume* v : {&gpu.seen, &gpu.lit[0], &gpu.lit[1], &gpu.air, &gpu.noise})
	{
		_RELEASE(v->write);
		_RELEASE(v->read);
		_RELEASE(v->texture);
	}
	_RELEASE(gpu.landView);
	_RELEASE(gpu.land);
	_RELEASE(gpu.smooth);
	_RELEASE(gpu.repeat);
	_RELEASE(gpu.compare);
	_RELEASE(gpu.blend);
	_RELEASE(gpu.depth);
	_RELEASE(gpu.raster);
	gpu.tried = gpu.ready = false;
	fresh = true;
	for (Ground& g : grounds) g = Ground();
}
}
