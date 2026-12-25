#include "stdafx.h"
#pragma hdrstop
#include "GammaCompile.h"
#include "GammaCold.h"
#include "GammaColdShader.h"
#include "GammaAir.h"
#include "GammaAirShader.h"
#include "GammaWater.h"
#include "GammaLuck.h"
#include "GammaFrameLog.h"
#include "GammaKeepState.h"
#include "../../xrCore/GammaCold.h"
#include "../../xrCore/GammaWorld.h"
#include "../../xrEngine/environment.h"
#include "../../xrEngine/igame_level.h"
#include "../../xrEngine/igame_persistent.h"
#include <d3dcompiler.h>
#include <string>
#include <vector>

namespace GammaColdR4
{
float force = -100;

namespace
{
using GammaLuck::chance;
constexpr u32 Flakes = 26000, NearFlakes = 13000, Drops = 24000, Puffs = 256, Side = 32, RaysAFrame = 10;
constexpr float Cell = 2;

struct Table
{
	float coldest = -4, warmest = 15, clear = 5.5f, overcast = 2.5f;
	Fvector2 snow = {2.5f, .3f}, frost = {2.5f, -.5f}, breath = {9, 3};
	float flurries = .35f, flurriesBusy = .4f, drizzleDays = .4f, drizzleBusy = .5f, drizzleFrom = 2;
	Fvector4 hours = {1, 5, 8.5f, 11};
	struct Area { Fvector4 box; float degrees; };
	std::vector<Area> areas;
	bool loaded = false;
} table;

float flakes = 0, drops = 0, white = 0, slush = 0, melting = 0;
bool first = true;
u32 frosted = 0; // the last frame with hoarfrost

struct FallConstants { Fvector4 shift[4], farShift[4], box, farBox, flow, what, front; };
struct FrostConstants { Fvector4 v[6], bodies[32]; };
struct
{
	ID3D11VertexShader *fall = nullptr, *puff = nullptr, *full = nullptr;
	ID3D11PixelShader *fallPS = nullptr, *puffPS = nullptr, *frost = nullptr, *glint = nullptr;
	ID3D11Buffer *constants = nullptr, *frostConstants = nullptr, *puffs = nullptr;
	ID3D11ShaderResourceView *puffsView = nullptr, *sunnyView = nullptr;
	ID3D11Texture2D* sunny = nullptr;
	ID3D11SamplerState *wrap = nullptr, *smooth = nullptr;
	ID3D11BlendState *blend = nullptr, *over = nullptr, *add = nullptr;
	ID3D11DepthStencilState *depth = nullptr, *none = nullptr;
	ID3D11RasterizerState* raster = nullptr;
	bool tried = false, ready = false;
} gpu;

struct Spot { int x = INT_MIN, z = 0; float gone = 0, floor = -1000; };
Spot spots[Side * Side];
u32 cursor = 0;
double fallen[4][3] = {}; // metres

float between(float a, float b, float x)
{
	x = clampr((x - a) / (b - a), 0.f, 1.f);
	return x * x * (3 - 2 * x);
}
float follow(float& v, float to, float seconds)
{
	if (first) return v = to;
	const float s = Device.fTimeDelta / seconds;
	return v += clampr(to - v, -s, s);
}

void load()
{
	table = Table();
	table.loaded = true;
	string_path path, map;
	FS.update_path(path, "$game_config$", "gamma_ray\\cold.ltx");
	FS.update_path(map, "$game_config$", "gamma_ray\\mist.ltx");
	if (!FS.exist(path))
	{
		Msg("! GRE cold: no table %s", path);
		return;
	}
	CInifile ini(path), boxes(map);
	auto number = [&](LPCSTR s, LPCSTR k, float& v) { if (ini.line_exist(s, k)) v = ini.r_float(s, k); };
	auto two = [&](LPCSTR s, LPCSTR k, Fvector2& v) { if (ini.line_exist(s, k)) v = ini.r_fvector2(s, k); };
	number("air", "coldest", table.coldest);
	number("air", "warmest", table.warmest);
	number("air", "swing_clear", table.clear);
	number("air", "swing_overcast", table.overcast);
	two("snow", "degrees", table.snow);
	number("snow", "flurries", table.flurries);
	number("snow", "flurries_busy", table.flurriesBusy);
	number("drizzle", "days", table.drizzleDays);
	number("drizzle", "busy", table.drizzleBusy);
	number("drizzle", "warmer_than", table.drizzleFrom);
	two("frost", "degrees", table.frost);
	if (ini.line_exist("frost", "hours")) table.hours = ini.r_fvector4("frost", "hours");
	two("breath", "degrees", table.breath);
	if (ini.section_exist("areas"))
		for (const auto& line : ini.r_section("areas").Data)
		{
			Table::Area a;
			if (boxes.line_exist("areas", *line.first) && sscanf(boxes.r_string("areas", *line.first), "%f,%f,%f,%f", &a.box.x, &a.box.y, &a.box.z, &a.box.w) == 4)
			{
				a.degrees = ini.r_float("areas", *line.first);
				table.areas.push_back(a);
			}
			else Msg("! GRE cold: unknown place %s", *line.first);
		}
	Msg("* GRE cold: table with %u areas", u32(table.areas.size()));
}

ID3DBlob* compile(const std::string& text, const char* entry, const char* target)
{
	ID3DBlob *code = nullptr, *errors = nullptr;
	if (FAILED(GammaCompile(text.c_str(), text.size(), "GammaCold", nullptr, nullptr, entry, target, D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code, &errors)))
		Msg("! GRE cold: %s: %s", entry, errors ? (LPCSTR)errors->GetBufferPointer() : "not compiled");
	_RELEASE(errors);
	return code;
}

bool create()
{
	if (gpu.tried) return gpu.ready;
	gpu.tried = true;
	auto* d = HW.pDevice;
	const std::string sky = std::string(GammaAirCommon) + GammaColdDraw, land = GammaFrostDraw;
	bool ok = true;
	auto vertex = [&](const std::string& text, const char* entry, ID3D11VertexShader** to)
	{
		ID3DBlob* b = compile(text, entry, "vs_5_0");
		ok = ok && b && SUCCEEDED(d->CreateVertexShader(b->GetBufferPointer(), b->GetBufferSize(), nullptr, to));
		_RELEASE(b);
	};
	auto pixel = [&](const std::string& text, const char* entry, ID3D11PixelShader** to)
	{
		ID3DBlob* b = compile(text, entry, "ps_5_0");
		ok = ok && b && SUCCEEDED(d->CreatePixelShader(b->GetBufferPointer(), b->GetBufferSize(), nullptr, to));
		_RELEASE(b);
	};
	vertex(sky, "fallVS", &gpu.fall);
	vertex(sky, "puffVS", &gpu.puff);
	vertex(land, "fullVS", &gpu.full);
	pixel(sky, "fallPS", &gpu.fallPS);
	pixel(sky, "puffPS", &gpu.puffPS);
	pixel(land, "frostPS", &gpu.frost);
	pixel(land, "glintPS", &gpu.glint);

	D3D11_BUFFER_DESC b = {sizeof(FallConstants), D3D11_USAGE_DYNAMIC, D3D11_BIND_CONSTANT_BUFFER, D3D11_CPU_ACCESS_WRITE, 0, 0};
	ok = ok && SUCCEEDED(d->CreateBuffer(&b, nullptr, &gpu.constants));
	b.ByteWidth = sizeof(FrostConstants);
	ok = ok && SUCCEEDED(d->CreateBuffer(&b, nullptr, &gpu.frostConstants));
	b = {Puffs * sizeof(GammaCold::Puff), D3D11_USAGE_DYNAMIC, D3D11_BIND_SHADER_RESOURCE, D3D11_CPU_ACCESS_WRITE, D3D11_RESOURCE_MISC_BUFFER_STRUCTURED, sizeof(GammaCold::Puff)};
	ok = ok && SUCCEEDED(d->CreateBuffer(&b, nullptr, &gpu.puffs)) && SUCCEEDED(d->CreateShaderResourceView(gpu.puffs, nullptr, &gpu.puffsView));
	D3D11_TEXTURE2D_DESC t = {Side, Side, 1, 1, DXGI_FORMAT_R32G32_FLOAT, {1, 0}, D3D11_USAGE_DEFAULT, D3D11_BIND_SHADER_RESOURCE, 0, 0};
	ok = ok && SUCCEEDED(d->CreateTexture2D(&t, nullptr, &gpu.sunny)) && SUCCEEDED(d->CreateShaderResourceView(gpu.sunny, nullptr, &gpu.sunnyView));

	D3D11_SAMPLER_DESC s = {};
	s.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
	s.AddressU = s.AddressV = s.AddressW = D3D11_TEXTURE_ADDRESS_WRAP;
	s.MaxLOD = D3D11_FLOAT32_MAX;
	ok = ok && SUCCEEDED(d->CreateSamplerState(&s, &gpu.wrap));
	s.AddressU = s.AddressV = s.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
	ok = ok && SUCCEEDED(d->CreateSamplerState(&s, &gpu.smooth));

	D3D11_BLEND_DESC blend = {};
	blend.IndependentBlendEnable = TRUE;
	for (auto& r : blend.RenderTarget)
	{
		r.SrcBlend = r.SrcBlendAlpha = r.DestBlend = r.DestBlendAlpha = D3D11_BLEND_ONE;
		r.BlendOp = r.BlendOpAlpha = D3D11_BLEND_OP_ADD;
	}
	blend.RenderTarget[0].BlendEnable = TRUE;
	blend.RenderTarget[0].DestBlend = D3D11_BLEND_INV_SRC_ALPHA;
	blend.RenderTarget[0].RenderTargetWriteMask = 7;
	blend.RenderTarget[2].BlendEnable = TRUE;
	blend.RenderTarget[2].BlendOp = blend.RenderTarget[2].BlendOpAlpha = D3D11_BLEND_OP_MAX;
	blend.RenderTarget[2].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALPHA;
	ok = ok && SUCCEEDED(d->CreateBlendState(&blend, &gpu.blend));
	blend.RenderTarget[0].SrcBlend = D3D11_BLEND_SRC_ALPHA;
	blend.RenderTarget[2].BlendEnable = FALSE;
	blend.RenderTarget[2].RenderTargetWriteMask = 0;
	ok = ok && SUCCEEDED(d->CreateBlendState(&blend, &gpu.over));
	blend.RenderTarget[0].SrcBlend = blend.RenderTarget[0].DestBlend = D3D11_BLEND_ONE;
	ok = ok && SUCCEEDED(d->CreateBlendState(&blend, &gpu.add));
	D3D11_DEPTH_STENCIL_DESC depth = {};
	ok = ok && SUCCEEDED(d->CreateDepthStencilState(&depth, &gpu.none));
	depth.DepthEnable = TRUE;
	depth.DepthFunc = D3D11_COMPARISON_LESS_EQUAL;
	ok = ok && SUCCEEDED(d->CreateDepthStencilState(&depth, &gpu.depth));
	D3D11_RASTERIZER_DESC raster = {};
	raster.FillMode = D3D11_FILL_SOLID;
	raster.CullMode = D3D11_CULL_NONE;
	raster.DepthClipEnable = TRUE;
	ok = ok && SUCCEEDED(d->CreateRasterizerState(&raster, &gpu.raster));
	Msg("* GRE cold: %s", ok ? "ready" : "refused by the video card");
	return gpu.ready = ok;
}

template <class T> void send(ID3D11Buffer* to, const T* from, u32 bytes)
{
	D3D11_MAPPED_SUBRESOURCE map;
	if (FAILED(HW.pContext->Map(to, 0, D3D11_MAP_WRITE_DISCARD, 0, &map))) return;
	CopyMemory(map.pData, from, bytes);
	HW.pContext->Unmap(to, 0);
}

// Where the sun shines now the hoarfrost is going away.
void sunny(const Fvector& eye, const Fvector& toSun, float& x0, float& z0)
{
	const int cx = iFloor(eye.x / Cell) - int(Side / 2), cz = iFloor(eye.z / Cell) - int(Side / 2);
	x0 = cx * Cell;
	z0 = cz * Cell;
	static Fvector2 map[Side * Side]; // where the sun has been, height of the ground
	auto look = [&](u32 i)
	{
		const int x = cx + int(i % Side), z = cz + int(i / Side);
		Spot& s = spots[u32(z) % Side * Side + u32(x) % Side];
		const bool fresh = s.x != x || s.z != z;
		Fvector at = {(x + .5f) * Cell, eye.y + 12, (z + .5f) * Cell};
		collide::rq_result hit;
		float lit = .3f;
		if (g_pGameLevel->ObjectSpace.RayPick(at, Fvector().set(0, -1, 0), 40, collide::rqtStatic, hit, nullptr))
		{
			at.y -= hit.range - .15f;
			s.floor = at.y;
			if (melting > .01f) lit = toSun.y > .02f && g_pGameLevel->ObjectSpace.RayTest(at, toSun, 120, collide::rqtStatic, nullptr, nullptr) ? 0.f : toSun.y > .02f ? 1.f : 0.f;
		}
		s.x = x;
		s.z = z;
		// neighbours in time, so that the edge of a shadow is soft
		s.gone = fresh ? lit : s.gone + (lit - s.gone) * .35f;
	};
	static Fvector last = {0, 0, 0};
	const bool jumped = first || last.distance_to(eye) > 20;
	last = eye;
	for (u32 n = jumped ? Side * Side : RaysAFrame; n; --n) look(cursor++ % (Side * Side));
	for (u32 i = 0; i < Side * Side; ++i)
	{
		const int x = cx + int(i % Side), z = cz + int(i / Side);
		const Spot& s = spots[u32(z) % Side * Side + u32(x) % Side];
		const bool known = s.x == x && s.z == z;
		map[i].set((known ? s.gone : .3f) * melting, known ? s.floor : -1000);
	}
	HW.pContext->UpdateSubresource(gpu.sunny, 0, nullptr, map, Side * sizeof(Fvector2), 0);
}
}

void adjust(CEnvironment& env)
{
	if (!GammaWorld::active() || !g_pGameLevel)
	{
		GammaCold::snow = GammaCold::drizzle = GammaCold::breath = 0;
		flakes = drops = white = slush = 0;
		first = true;
		return;
	}
	if (!table.loaded) load();
	static u32 frame = 0;
	if (frame == Device.dwFrame) return;
	frame = Device.dwFrame;
	auto& now = *env.CurrentEnv;
	const float hour = env.GetGameTime() / 3600.f;
	static float hourBefore = hour;
	const float gone = _abs(hour - hourBefore);
	if (gone > .4f && gone < 23.6f) first = true; // slept or travelled
	hourBefore = hour;
	const u32 day = GammaLuck::day(hour);
	const shared_str weather = env.GetWeather();
	auto called = [&](std::initializer_list<LPCSTR> words)
	{
		for (LPCSTR w : words) if (weather.size() && strstr(*weather, w)) return true;
		return false;
	};
	const bool overcast = called({"cloud", "rain", "storm", "fog"}), wet = called({"cloud", "fog"});

	float place = 0;
	const Fvector eye = Device.vCameraPosition;
	for (const auto& a : table.areas)
		place += a.degrees * (1 - between(-60, 60, _max(_max(a.box.x - eye.x, eye.x - a.box.z), _max(a.box.y - eye.z, eye.z - a.box.w))));
	static float sky = 0;
	follow(sky, overcast ? 1.f : 0.f, 60);
	const float middle = table.coldest + (table.warmest - table.coldest) * chance(day, 701);
	const float swing = table.clear + (table.overcast - table.clear) * sky;
	// the coldest at five in the morning, the warmest at three in the afternoon
	const float t = hour < 5 ? (hour + 14) / 14 : hour < 15 ? 1 + (hour - 5) / 10 : (hour - 15) / 14;
	const float target = force > -90 ? force : middle + place + swing * _cos(t * PI);
	follow(GammaCold::degrees, target, force > -90 ? .1f : 12);
	const float c = GammaCold::degrees, rain = clampr(now.rain_density, 0.f, 1.f);

	auto wave = [&](u32 kind, float minutes, float busy)
	{
		const u32 n = u32(Device.fTimeGlobal / (minutes * 60));
		return chance(GammaLuck::seed() + n, kind) < busy ? .5f + .5f * chance(GammaLuck::seed() + n, kind + 1) : 0.f;
	};
	const float wantSnow = GammaCold::wish[GammaCold::Snow], wantDrizzle = GammaCold::wish[GammaCold::Drizzle];
	GammaCold::snow = wantSnow > 0 ? 1 - between(table.snow.y, table.snow.x, c) : 0.f;
	static float flurry = 0, damp = 0;
	follow(flurry, overcast && rain < .02f && c < table.snow.y + .5f ? table.flurries * (force > -90 ? 1.f : wave(711, 7, table.flurriesBusy)) : 0.f, 40);
	follow(damp, wet && rain < .02f && c > table.drizzleFrom ? (force > -90 ? 1.f : chance(day, 721) < table.drizzleDays ? wave(731, 6, table.drizzleBusy) : 0.f) : 0.f, 40);
	flakes = _min(1.f, (rain > .01f ? (.35f + .65f * rain) * GammaCold::snow : flurry * between(.0f, .5f, wantSnow)) * wantSnow);
	drops = _min(1.f, _max(damp, rain > .01f ? .35f * (1 - GammaCold::snow) * (1 - rain) : 0.f) * wantDrizzle);
	if (damp > 0) env.wetness_factor = _min(1.f, env.wetness_factor + damp * wantDrizzle * .0035f * Device.fTimeDelta);

	float h = hour;
	if (h < table.hours.x) h += 24;
	const float early = between(table.hours.x, table.hours.y, h) * (1 - between(table.hours.z, table.hours.w, h));
	const float air = (1 - between(table.frost.y, table.frost.x, c)) * (1 - .75f * sky) * (1 - between(.01f, .1f, rain));
	follow(white, early * air, 30);
	melting = between(7, 9.3f, hour) * (1 - between(17, 18, hour));
	follow(slush, _min(flakes, 1.f), 90);
	GammaCold::breath = 1 - between(table.breath.y, table.breath.x, c);
	GammaCold::drizzle = drops;
	if (flakes > 0 || drops > 0)
	{
		now.fog_distance *= 1 - .3f * flakes - .22f * drops;
		now.fog_near = (1.0f - now.fog_density) * 0.85f * now.fog_distance;
		now.fog_far = 0.99f * now.fog_distance;
	}
	static u32 told = 0;
	if (GammaFrameLog::period && Device.dwTimeGlobal - told > u32(GammaFrameLog::period) * 1000)
	{
		told = Device.dwTimeGlobal;
		Msg("GRE cold: %.1f degrees at %.1f, %s, snow %.2f, flakes %.2f, drizzle %.2f, frost %.2f, slush %.2f, breath %.2f, puffs %u", c, hour,
			weather.size() ? *weather : "-", GammaCold::snow, flakes, drops, white, slush, GammaCold::breath, u32(GammaCold::puffs.size()));
	}
	if (first && white <= 0) first = false;
}

bool falling() { return flakes > .003f || drops > .003f || !GammaCold::puffs.empty(); }

void frost()
{
	const float shown = white * _min(GammaCold::wish[GammaCold::Frost], 1.f);
	if ((shown < .01f && slush < .01f) || !g_pGameLevel || Device.m_SecondViewport.IsSVPFrame() || RImplementation.o.dx10_msaa || !create()) return;
	GammaFrameLog::mark("frost");
	auto* x = HW.pContext;
	CRenderTarget& target = *RImplementation.Target;
	FrostConstants k = {};
	const Fvector eye = Device.vCameraPosition;
	float x0, z0;
	sunny(eye, Fvector().invert(g_pGamePersistent->Environment().CurrentEnv->sun_dir).normalize_safe(), x0, z0);
	first = false;
	k.v[0].set(Device.vCameraRight.x, Device.vCameraRight.y, Device.vCameraRight.z, 1 / Device.mProject._11);
	k.v[1].set(Device.vCameraTop.x, Device.vCameraTop.y, Device.vCameraTop.z, 1 / Device.mProject._22);
	k.v[2].set(Device.vCameraDirection.x, Device.vCameraDirection.y, Device.vCameraDirection.z, slush);
	k.v[3].set(eye.x, eye.y, eye.z, shown);
	u32 count = 0;
	for (const GammaCold::Body& b : GammaCold::bodies)
		if (count < 32) k.bodies[count++].set(b.p.x, b.p.y, b.p.z, floorf(b.height * 100) + clampr(b.radius * .1f, .01f, .99f));
	k.v[4].set(x0, z0, 1 / (Side * Cell), float(count));
	k.v[5].set(2 / Device.mProject._22 / Device.dwHeight, 3.f, float(Device.dwWidth), float(Device.dwHeight));
	send(gpu.frostConstants, &k, sizeof(k));
	ID3D11ShaderResourceView* colour = GammaWater::copy();
	if (!colour) return;
	frosted = shown > .01f ? Device.dwFrame : 0;
	target.u_setrt(target.rt_Color, nullptr, nullptr, nullptr);
	GammaKeepState keep;
	ID3D11ShaderResourceView* views[] = {target.rt_Position->pTexture->get_SRView(), gpu.sunnyView, colour};
	x->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
	x->VSSetShader(gpu.full, nullptr, 0);
	x->PSSetShader(gpu.frost, nullptr, 0);
	x->PSSetConstantBuffers(0, 1, &gpu.frostConstants);
	x->PSSetShaderResources(0, 3, views);
	x->PSSetSamplers(0, 1, &gpu.smooth);
	x->OMSetBlendState(gpu.over, nullptr, ~0u);
	x->OMSetDepthStencilState(gpu.none, 0);
	x->RSSetState(gpu.raster);
	x->Draw(3, 0);
}

void glints()
{
	if (frosted != Device.dwFrame) return;
	GammaFrameLog::mark("glints");
	auto* x = HW.pContext;
	CRenderTarget& target = *RImplementation.Target;
	GammaKeepState keep;
	ID3D11ShaderResourceView* views[] = {target.rt_Position->pTexture->get_SRView(), gpu.sunnyView, target.rt_Color->pTexture->get_SRView(), target.rt_Accumulator->pTexture->get_SRView()};
	x->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
	x->VSSetShader(gpu.full, nullptr, 0);
	x->PSSetShader(gpu.glint, nullptr, 0);
	x->PSSetConstantBuffers(0, 1, &gpu.frostConstants);
	x->PSSetShaderResources(0, 4, views);
	x->OMSetBlendState(gpu.add, nullptr, ~0u);
	x->OMSetDepthStencilState(gpu.none, 0);
	x->RSSetState(gpu.raster);
	x->Draw(3, 0);
}

void draw()
{
	if (gre_under > .5f) return;
	glints();
	ID3D11ShaderResourceView *cover[2], *waves;
	Fvector anchor;
	ID3D11Buffer* air = GammaAir::share(cover, waves, anchor);
	if (!air || !falling() || !create()) return;
	GammaFrameLog::mark("cold");
	auto* x = HW.pContext;
	const auto& now = *g_pGamePersistent->Environment().CurrentEnv;
	const float dt = clampr(Device.fTimeDelta, 0.f, .1f), strength = clampr(_max(now.wind_velocity, 60.f) * .001f, 0.f, 1.f);
	const float angle = -now.wind_direction + PI_DIV_2, speed = .35f + 7.5f * strength;
	const Fvector2 wind = {_cos(angle) * speed, _sin(angle) * speed};
	const Fvector eye = Device.vCameraPosition;

	GammaKeepState keep;
	ID3D11Buffer *vb = nullptr, *pb = nullptr;
	x->VSGetConstantBuffers(1, 1, &vb);
	x->PSGetConstantBuffers(1, 1, &pb);
	ID3D11Buffer* buffers[] = {air, gpu.constants};
	ID3D11ShaderResourceView* views[] = {cover[0], cover[1], waves, RImplementation.Target->rt_Position->pTexture->get_SRView(), gpu.puffsView};
	x->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
	x->VSSetConstantBuffers(0, 2, buffers);
	x->PSSetConstantBuffers(0, 2, buffers);
	x->VSSetShaderResources(0, 5, views);
	x->PSSetShaderResources(2, 2, views + 2);
	x->VSSetSamplers(0, 1, &gpu.wrap);
	x->PSSetSamplers(0, 1, &gpu.wrap);
	x->OMSetBlendState(gpu.blend, nullptr, ~0u);
	x->OMSetDepthStencilState(gpu.depth, 0);
	x->RSSetState(gpu.raster);

	FallConstants k = {};
	k.front.set(Device.vCameraDirection.x, Device.vCameraDirection.y, Device.vCameraDirection.z, 0);
	auto fall = [&](float amount, bool fine, double (&way)[4][3], float down, Fvector near_, Fvector far_, u32 total, u32 close, float blur)
	{
		auto share = [](double v) { return float(v - floor(v)); };
		for (int i = 0; i < 4; ++i)
		{
			const float drag = fine ? .85f : .7f;
			way[i][0] += wind.x * drag * dt;
			way[i][1] -= down * (.75f + .17f * i) * dt;
			way[i][2] += wind.y * drag * dt;
			k.shift[i].set(share((way[i][0] - eye.x) / near_.x), share((way[i][1] - eye.y) / near_.y), share((way[i][2] - eye.z) / near_.z), 0);
			k.farShift[i].set(share((way[i][0] - eye.x) / far_.x), share((way[i][1] - eye.y) / far_.y), share((way[i][2] - eye.z) / far_.z), 0);
		}
		k.box.set(near_.x, near_.y, near_.z, 0);
		k.farBox.set(far_.x, far_.y, far_.z, 0);
		k.flow.set(wind.x * .8f, wind.y * .8f, down, blur);
		k.what.set(amount, fine ? 1.f : 0.f, float(close), 0);
		send(gpu.constants, &k, sizeof(k));
		x->VSSetShader(gpu.fall, nullptr, 0);
		x->PSSetShader(gpu.fallPS, nullptr, 0);
		x->Draw(total * 6, 0);
	};
	static double drizzled[4][3] = {};
	if (flakes > .003f) fall(flakes, false, fallen, 1.7f, {16, 9, 16}, {48, 22, 48}, Flakes, NearFlakes, .004f);
	if (drops > .003f) fall(drops, true, drizzled, 2.1f, {8, 5, 8}, {24, 12, 24}, Drops, Drops / 2, .02f);

	const u32 count = _min(u32(GammaCold::puffs.size()), Puffs);
	if (count)
	{
		static GammaCold::Puff list[Puffs];
		for (u32 i = 0; i < count; ++i)
		{
			list[i] = GammaCold::puffs[i];
			list[i].p.sub(anchor);
		}
		// far ones first
		std::sort(list, list + count, [&](const GammaCold::Puff& l, const GammaCold::Puff& r)
		{
			const Fvector e = Fvector().sub(eye, anchor);
			return l.p.distance_to_sqr(e) > r.p.distance_to_sqr(e);
		});
		send(gpu.puffs, list, count * sizeof(GammaCold::Puff));
		send(gpu.constants, &k, sizeof(k));
		x->VSSetShader(gpu.puff, nullptr, 0);
		x->PSSetShader(gpu.puffPS, nullptr, 0);
		x->Draw(count * 6, 0);
	}
	x->VSSetConstantBuffers(1, 1, &vb);
	x->PSSetConstantBuffers(1, 1, &pb);
	_RELEASE(vb);
	_RELEASE(pb);
	GammaFrameLog::mark("postprocess");
}

void close()
{
	_RELEASE(gpu.fall);
	_RELEASE(gpu.puff);
	_RELEASE(gpu.full);
	_RELEASE(gpu.fallPS);
	_RELEASE(gpu.puffPS);
	_RELEASE(gpu.frost);
	_RELEASE(gpu.glint);
	_RELEASE(gpu.constants);
	_RELEASE(gpu.frostConstants);
	_RELEASE(gpu.puffsView);
	_RELEASE(gpu.puffs);
	_RELEASE(gpu.sunnyView);
	_RELEASE(gpu.sunny);
	_RELEASE(gpu.wrap);
	_RELEASE(gpu.smooth);
	_RELEASE(gpu.blend);
	_RELEASE(gpu.over);
	_RELEASE(gpu.add);
	_RELEASE(gpu.depth);
	_RELEASE(gpu.none);
	_RELEASE(gpu.raster);
	gpu.tried = gpu.ready = false;
	table.loaded = false;
	first = true;
}
}
