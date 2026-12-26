#include "stdafx.h"
#include "../../xrCore/GammaCold.h"
#pragma hdrstop
#include "GammaCompile.h"
#include "GammaAir.h"
#include "GammaAirShader.h"
#include "GammaCold.h"
#include "GammaHaze.h"
#include "GammaFrameLog.h"
#include "GammaKeepState.h"
#include "GammaLuck.h"
#include "../xrRender/FTreeVisual.h"
#include "../xrRender/ResourceManager.h"
#include "../xrRender/dxRenderDeviceRender.h"
#include "../../xrEngine/environment.h"
#include "../../xrEngine/GameMtlLib.h"
#include "../../xrEngine/igame_level.h"
#include "../../xrEngine/igame_persistent.h"
#include "../../xrCDB/xr_area.h"
#include "../../xrCore/GammaWorld.h"
#include <d3dcompiler.h>
#include <string>
#include <unordered_map>
#include <vector>
#include "../../xrCore/GammaTables.h"

extern Fvector4 ps_ssfx_wind_grass;
extern float ps_r2_sun_lumscale, ps_r2_sun_lumscale_hemi;

namespace GammaAir
{
float amount = 1.f;
float halo = 1.f;
float wish[6] = {1.f, 1.f, 1.f, 1.f, 1.f, 1.f};

namespace
{
constexpr u32 Total = 6048, Side = 32, Lamps = 8, Rays = 24;
constexpr float Cell = 2.f, Anchor = 56.f; // the anchor is a multiple of every lattice of the shaders: 8 and 3.5 m

struct Crown
{
	float x, z, radius, from, to;
};
std::unordered_map<u64, std::vector<Crown>> crowns; // by squares of 32 m
u32 crownCount = 0;

struct Place
{
	int x = INT_MIN, z = 0;
	u32 again = 0; // when to look once more: right after a jump the ground may still be loading
	float eye = 0, floor = -1000, ceiling = 1000, from = 0, to = 0, water = 0, grass = 0, dry = 0;
};
Place places[Side * Side];
u32 order[Side * Side]; // near ones first

struct Constants
{
	Fmatrix view, shadow;
	Fvector4 right, up, eye, move, wind, anim, grid, rates, rates2, sunDir, sunColor, skyColor, body;
	int world[4], options[4];
	Fvector4 lampPos[Lamps], lampDir[Lamps], lampColor[Lamps];
	Fvector4 where[5], where2[5];
	Fvector4 moths;
};
static_assert(sizeof(Constants) == 128 + 13 * 16 + 32 + Lamps * 48 + 176, "constants of the air");

struct Gpu
{
	ID3D11ComputeShader *move = nullptr, *shade = nullptr;
	ID3D11VertexShader* vs = nullptr;
	ID3D11PixelShader* ps = nullptr;
	ID3D11Buffer *constants = nullptr, *specks = nullptr;
	ID3D11UnorderedAccessView* write = nullptr;
	ID3D11ShaderResourceView *read = nullptr, *cover[2] = {};
	ID3D11Texture2D* coverMap[2] = {};
	ID3D11SamplerState *wrap = nullptr, *compare = nullptr, *smooth = nullptr;
	ID3D11BlendState* blend = nullptr;
	ID3D11DepthStencilState* depth = nullptr;
	ID3D11RasterizerState* raster = nullptr;
	ref_texture waves, leaves;
	bool tried = false, ready = false;
} gpu;

Constants c;
Fvector anchor, lastEye;
bool fresh = true;
u32 stepped = 0, shaded = 0;

void load();

ID3DBlob* compile(const char* body, const char* entry, const char* target)
{
	const std::string text = std::string(GammaAirCommon) + body;
	ID3DBlob *code = nullptr, *errors = nullptr;
	if (FAILED(GammaCompile(text.c_str(), text.size(), "GammaAir", nullptr, nullptr, entry, target,
		D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code, &errors)))
	{
		Msg("! GRE air: %s: %s", entry, errors ? (LPCSTR)errors->GetBufferPointer() : "not compiled");
		_RELEASE(code);
	}
	_RELEASE(errors);
	return code;
}

bool create()
{
	if (gpu.tried) return gpu.ready;
	gpu.tried = true;
	ID3DBlob* move = compile(GammaAirMove, "moveCS", "cs_5_0");
	ID3DBlob* shade = compile(GammaAirMove, "shadeCS", "cs_5_0");
	ID3DBlob* vs = compile(GammaAirDraw, "airVS", "vs_5_0");
	ID3DBlob* ps = compile(GammaAirDraw, "airPS", "ps_5_0");
	bool ok = move && shade && vs && ps;
	auto* d = HW.pDevice;
	if (ok)
	{
		ok = SUCCEEDED(d->CreateComputeShader(move->GetBufferPointer(), move->GetBufferSize(), nullptr, &gpu.move)) &&
			SUCCEEDED(d->CreateComputeShader(shade->GetBufferPointer(), shade->GetBufferSize(), nullptr, &gpu.shade)) &&
			SUCCEEDED(d->CreateVertexShader(vs->GetBufferPointer(), vs->GetBufferSize(), nullptr, &gpu.vs)) &&
			SUCCEEDED(d->CreatePixelShader(ps->GetBufferPointer(), ps->GetBufferSize(), nullptr, &gpu.ps));
	}
	_RELEASE(move);
	_RELEASE(shade);
	_RELEASE(vs);
	_RELEASE(ps);
	if (!ok) return false;

	D3D11_BUFFER_DESC b = {};
	b.ByteWidth = sizeof(Constants);
	b.Usage = D3D11_USAGE_DYNAMIC;
	b.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
	b.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
	ok = SUCCEEDED(d->CreateBuffer(&b, nullptr, &gpu.constants));
	b = {};
	b.ByteWidth = Total * 32;
	b.BindFlags = D3D11_BIND_UNORDERED_ACCESS | D3D11_BIND_SHADER_RESOURCE;
	b.MiscFlags = D3D11_RESOURCE_MISC_BUFFER_STRUCTURED;
	b.StructureByteStride = 32;
	const std::vector<u8> zero(b.ByteWidth, 0);
	D3D11_SUBRESOURCE_DATA data = {zero.data()};
	ok = ok && SUCCEEDED(d->CreateBuffer(&b, &data, &gpu.specks)) &&
		SUCCEEDED(d->CreateUnorderedAccessView(gpu.specks, nullptr, &gpu.write)) &&
		SUCCEEDED(d->CreateShaderResourceView(gpu.specks, nullptr, &gpu.read));
	D3D11_TEXTURE2D_DESC t = {};
	t.Width = t.Height = Side;
	t.MipLevels = t.ArraySize = t.SampleDesc.Count = 1;
	t.Format = DXGI_FORMAT_R32G32B32A32_FLOAT;
	t.BindFlags = D3D11_BIND_SHADER_RESOURCE;
	for (u32 i = 0; i < 2; ++i)
		ok = ok && SUCCEEDED(d->CreateTexture2D(&t, nullptr, &gpu.coverMap[i])) &&
			SUCCEEDED(d->CreateShaderResourceView(gpu.coverMap[i], nullptr, &gpu.cover[i]));

	D3D11_SAMPLER_DESC s = {};
	s.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
	s.AddressU = s.AddressV = s.AddressW = D3D11_TEXTURE_ADDRESS_WRAP;
	s.MaxLOD = D3D11_FLOAT32_MAX;
	ok = ok && SUCCEEDED(d->CreateSamplerState(&s, &gpu.wrap));
	s.AddressU = s.AddressV = s.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
	ok = ok && SUCCEEDED(d->CreateSamplerState(&s, &gpu.smooth));
	s.Filter = D3D11_FILTER_COMPARISON_MIN_MAG_LINEAR_MIP_POINT;
	s.ComparisonFunc = D3D11_COMPARISON_LESS_EQUAL;
	ok = ok && SUCCEEDED(d->CreateSamplerState(&s, &gpu.compare));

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
	// Tells the smoothing over time to trust this frame, as the rain does.
	blend.RenderTarget[2].BlendEnable = TRUE;
	blend.RenderTarget[2].BlendOp = blend.RenderTarget[2].BlendOpAlpha = D3D11_BLEND_OP_MAX;
	blend.RenderTarget[2].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALPHA;
	ok = ok && SUCCEEDED(d->CreateBlendState(&blend, &gpu.blend));
	D3D11_DEPTH_STENCIL_DESC depth = {};
	depth.DepthEnable = TRUE;
	depth.DepthFunc = D3D11_COMPARISON_LESS_EQUAL;
	ok = ok && SUCCEEDED(d->CreateDepthStencilState(&depth, &gpu.depth));
	D3D11_RASTERIZER_DESC raster = {};
	raster.FillMode = D3D11_FILL_SOLID;
	raster.CullMode = D3D11_CULL_NONE;
	raster.DepthClipEnable = TRUE;
	ok = ok && SUCCEEDED(d->CreateRasterizerState(&raster, &gpu.raster));
	load();
	gpu.waves.create("fx\\wind_wave");
	gpu.leaves.create("pfx\\pfx_leaves_01");
	for (ref_texture* t : {&gpu.waves, &gpu.leaves})
		if (!(*t)->get_SRView()) (*t)->Load();

	for (u32 i = 0; i < Side * Side; ++i) order[i] = i;
	std::sort(order, order + Side * Side, [](u32 l, u32 r)
	{
		auto far2 = [](u32 i) { const float x = i % Side - 15.5f, z = i / Side - 15.5f; return x * x + z * z; };
		return far2(l) < far2(r);
	});
	Msg("* GRE air: %s, wind %d, leaves %d, crowns %u", ok ? "ready" : "refused by the video card", gpu.waves->get_SRView() != nullptr,
		gpu.leaves->get_SRView() != nullptr, crownCount);
	return gpu.ready = ok;
}

u64 square(float x, float z) { return u64(u32(iFloor(x / 32.f))) << 32 | u32(iFloor(z / 32.f)); }

const SGameMtl* pick(const Fvector& from, const Fvector& dir, float range, float& distance)
{
	collide::rq_result hit;
	if (!g_pGameLevel->ObjectSpace.RayPick(from, dir, range, collide::rqtStatic, hit, nullptr)) return nullptr;
	distance = hit.range;
	return hit.element >= 0 ? GMLib.GetMaterialByIdx(g_pGameLevel->ObjectSpace.GetStaticTris()[hit.element].material) : nullptr;
}

bool has(const SGameMtl* m, std::initializer_list<LPCSTR> words)
{
	for (LPCSTR w : words)
		if (strstr(*m->m_Name, w)) return true;
	return false;
}

// What is under the sky at this place: the floor, the ceiling, the crowns of trees.
void look(Place& p, int x, int z, float eye)
{
	p = Place();
	p.x = x;
	p.z = z;
	p.eye = eye;
	p.again = Device.dwTimeGlobal + 700;
	Fvector at = {(x + .5f) * Cell, eye + .15f, (z + .5f) * Cell};
	float d;
	const SGameMtl* m = pick(at, Fvector().set(0, -1, 0), 40, d);
	if (!m)
	{
		// The slope is above the eye.
		at.y = eye + 25;
		m = pick(at, Fvector().set(0, -1, 0), 24, d);
	}
	if (!m) return;
	p.floor = at.y - d;
	p.water = m->Flags.test(SGameMtl::flLiquid) || has(m, {"water"}) ? 1.f : 0.f;
	p.grass = has(m, {"grass", "bush"}) ? 1.f : has(m, {"earth", "dirt", "soil", "ground"}) ? .6f : 0.f;
	p.dry = has(m, {"sand", "gravel", "dirt", "dust", "earth"}) ? 1.f : has(m, {"asphalt", "concrete", "stone", "brick"}) ? .5f : .2f;
	at.y = p.floor + .4f;
	m = pick(at, Fvector().set(0, 1, 0), 40, d);
	if (m && !m->Flags.test(SGameMtl::flPassable) && !has(m, {"bush", "tree", "leaf", "leav"})) p.ceiling = at.y + d;

	for (int i = -1; i < 2; ++i)
		for (int k = -1; k < 2; ++k)
		{
			auto found = crowns.find(square(at.x + i * 32, at.z + k * 32));
			if (found == crowns.end()) continue;
			for (const Crown& w : found->second)
				if (_sqr(w.x - at.x) + _sqr(w.z - at.z) < _sqr(w.radius) && w.to > p.floor + 2 && w.from < p.floor + 30)
				{
					p.from = w.from;
					p.to = w.to;
				}
		}
}

void cover(const Fvector& eye)
{
	const int x0 = iFloor(eye.x / Cell) - int(Side / 2), z0 = iFloor(eye.z / Cell) - int(Side / 2);
	u32 left = Rays;
	for (u32 i : order)
	{
		const int x = x0 + int(i % Side), z = z0 + int(i / Side);
		Place& p = places[u32(z) % Side * Side + u32(x) % Side];
		if (p.x == x && p.z == z && _abs(p.eye - eye.y) < 2.2f && (p.floor > -999 || Device.dwTimeGlobal < p.again)) continue;
		look(p, x, z, eye.y);
		if (!--left) break;
	}
	static Fvector4 a[Side * Side], b[Side * Side];
	static float open[Side * Side], wet[Side * Side];
	for (u32 i = 0; i < Side * Side; ++i)
	{
		const int x = x0 + int(i % Side), z = z0 + int(i / Side);
		const Place& p = places[u32(z) % Side * Side + u32(x) % Side];
		const bool known = p.x == x && p.z == z;
		open[i] = known && p.ceiling > 500 ? 1.f : 0.f;
		wet[i] = known ? p.water : 0.f;
		if (known) a[i].set(p.floor - anchor.y, p.ceiling - anchor.y, p.from - anchor.y, p.to > 0 || p.from != 0 ? p.to - anchor.y : -2000.f);
		else a[i].set(-1000, 1000, 0, -2000);
		b[i].set(0, 0, known ? p.grass : 0.f, known ? p.dry : 0.f);
	}
	// Doors and windows let some air in, the damp of water reaches the banks.
	for (int z = 0; z < int(Side); ++z)
		for (int x = 0; x < int(Side); ++x)
		{
			const u32 i = z * Side + x;
			float sum = 0, count = 0, damp = 0;
			for (int k = _max(z - 2, 0); k <= _min(z + 2, int(Side) - 1); ++k)
				for (int n = _max(x - 2, 0); n <= _min(x + 2, int(Side) - 1); ++n)
				{
					const u32 j = k * Side + n;
					if (_abs(k - z) < 2 && _abs(n - x) < 2) { sum += open[j]; count += 1; }
					damp = _max(damp, wet[j]);
				}
			b[i].x = open[i] > 0 ? .5f + .5f * sum / count : .25f * sum / count;
			b[i].y = damp;
		}
	HW.pContext->UpdateSubresource(gpu.coverMap[0], 0, nullptr, a, Side * sizeof(Fvector4), 0);
	HW.pContext->UpdateSubresource(gpu.coverMap[1], 0, nullptr, b, Side * sizeof(Fvector4), 0);
	static u32 told = 0;
	if (GammaFrameLog::period && Device.dwTimeGlobal - told > u32(GammaFrameLog::period) * 1000)
	{
		told = Device.dwTimeGlobal;
		u32 sky = 0, crown = 0, damp = 0, grass = 0, unknown = 0;
		for (u32 i = 0; i < Side * Side; ++i)
		{
			unknown += a[i].x < -900;
			sky += open[i] > 0;
			crown += a[i].w > -1000;
			damp += b[i].y > 0;
			grass += b[i].z > 0;
		}
		const u32 mid = Side / 2 * Side + Side / 2;
		u32 first = 0;
		while (first < Side * Side - 1 && a[first].x >= -900) ++first;
		Msg("GRE air: here floor %.1f ceiling %.1f open %.2f eye %.1f, first unknown %u", a[mid].x, a[mid].y, b[mid].x, eye.y - anchor.y, first);
		Msg("GRE air: of %u places %u unknown, %u open, %u under crowns, %u damp, %u grass", Side * Side, unknown, sky, crown, damp, grass);
	}
}

void lamps(const Fvector& eye)
{
	std::vector<light*> close;
	auto take = [&](const xr_vector<light*>& list)
	{
		for (light* l : list)
			if (l->position.distance_to(eye) < _max(l->range + 12, 28.f)) close.push_back(l);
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
	// Insects gather around what hangs somewhere, not around a torch in a hand.
	struct Seen { light* l; Fvector at; float since; };
	static std::vector<Seen> before;
	std::vector<Seen> seen;
	const float now = Device.fTimeGlobal;
	auto rests = [&](light* l)
	{
		Seen s = {l, l->position, now};
		for (const Seen& b : before)
			if (b.l == l && b.at.distance_to_sqr(l->position) < .0004f) s = b;
		seen.push_back(s);
		return now < s.since ? 1.f : clampr(now - s.since - 1.5f, 0.f, 1.f);
	};
	float still_[Lamps] = {};
	for (u32 i = 0; i < count; ++i)
		still_[i] = close[i]->position.distance_to(eye) > .6f && close[i]->range > 3 ? rests(close[i]) : 0.f;
	before.swap(seen);
	u32 still = 0, bulbs = 0;
	// The lamps that hang somewhere come first: insects gather around them, not around the torch of the player.
	for (int pass = 0; pass < 2; ++pass)
		for (u32 i = 0, n = pass ? still : 0; i < count; ++i)
		{
			const light& l = *close[i];
			const bool hangs = still_[i] > 0;
			if (hangs == (pass == 1)) continue;
			c.lampPos[n].set(l.position.x - anchor.x, l.position.y - anchor.y, l.position.z - anchor.z, l.range);
			const bool spot = l.flags.type == IRender_Light::SPOT;
			c.lampDir[n].set(l.direction.x, l.direction.y, l.direction.z, spot ? _cos(l.cone * .5f) : -2.f);
			c.lampColor[n].set(l.color.r, l.color.g, l.color.b, still_[i]);
			if (l.bulb && n < 6) bulbs |= 1 << n;
			++n;
			if (!pass) ++still;
		}
	c.world[2] = count;
	c.world[3] = 0; // these have insects of their own
	c.moths.set(0, float(_min(still, 6u)), halo, float(bulbs));
}

void send()
{
	D3D11_MAPPED_SUBRESOURCE map;
	if (FAILED(HW.pContext->Map(gpu.constants, 0, D3D11_MAP_WRITE_DISCARD, 0, &map))) return;
	CopyMemory(map.pData, &c, sizeof(c));
	HW.pContext->Unmap(gpu.constants, 0);
}

void compute(ID3D11ComputeShader* shader, ID3D11ShaderResourceView* map)
{
	auto* x = HW.pContext;
	send();
	ID3D11ShaderResourceView* views[] = {gpu.cover[0], gpu.cover[1], gpu.waves->get_SRView(), map};
	ID3D11SamplerState* samplers[] = {gpu.wrap, gpu.compare};
	ID3D11ComputeShader* before = nullptr;
	x->CSGetShader(&before, nullptr, nullptr);
	x->CSSetShader(shader, nullptr, 0);
	x->CSSetConstantBuffers(0, 1, &gpu.constants);
	x->CSSetShaderResources(0, 4, views);
	x->CSSetSamplers(0, 2, samplers);
	x->CSSetUnorderedAccessViews(0, 1, &gpu.write, nullptr);
	x->Dispatch((Total + 63) / 64, 1, 1);
	ID3D11UnorderedAccessView* none = nullptr;
	ID3D11ShaderResourceView* empty[4] = {};
	x->CSSetUnorderedAccessViews(0, 1, &none, nullptr);
	x->CSSetShaderResources(0, 4, empty);
	x->CSSetShader(before, nullptr, 0);
	_RELEASE(before);
}

float between(float a, float b, float x)
{
	x = clampr((x - a) / (b - a), 0.f, 1.f);
	return x * x * (3 - 2 * x);
}

enum Kind { Dust, Pollen, Leaves, Midges, Fireflies, Moths, Kinds };
constexpr LPCSTR Names[Kinds] = {"dust", "pollen", "leaves", "midges", "fireflies", "moths"};

// When and where each kind lives: configs\gamma_ray\air.ltx.
struct Rule
{
	float amount = 0;
	Fvector4 hours, wind, open, more; // open: under the sky, water, grass, crown; more: indoors, dry soil, lamps
	float outside = 0, rain = 0, fog = 0;
	float wave = 0, busy = 1, days = 1; // minutes of one wave, share of time with it, share of days when it comes at all
} table[Kinds];
struct Area
{
	Fvector4 box; // x and z from, x and z to
	float share[Kinds];
	float always; // leaves fall at least so many in any weather, and they are red
};
std::vector<Area> areas;

void load()
{
	GammaTables::File file("air");
	for (Rule& r : table) r = Rule();
	areas.clear();
	if (!file)
	{
		Msg("! GRE air: no table");
		return;
	}
	CInifile& ini = *file.ini;
	auto number = [&](LPCSTR s, LPCSTR k, float d) { return ini.line_exist(s, k) ? ini.r_float(s, k) : d; };
	auto four = [&](LPCSTR s, LPCSTR k, float x, float y, float z, float w)
	{
		return ini.line_exist(s, k) ? ini.r_fvector4(s, k) : Fvector4().set(x, y, z, w);
	};
	for (u32 k = 0; k < Kinds; ++k)
	{
		LPCSTR s = Names[k];
		if (!ini.section_exist(s)) continue;
		Rule& r = table[k];
		r.amount = number(s, "amount", 1);
		r.hours = four(s, "hours", 0, 0, 24, 24);
		r.outside = number(s, "other_hours", 0);
		r.rain = number(s, "rain", 1);
		r.fog = number(s, "fog", 1);
		r.wind = four(s, "wind", 0, 0, 1, 1);
		r.wave = number(s, "wave", 0);
		r.busy = number(s, "busy", 1);
		r.days = number(s, "days", 1);
		r.open.set(number(s, "open", 0), number(s, "water", 0), number(s, "grass", 0), number(s, "crown", 0));
		r.more.set(number(s, "indoors", 0), number(s, "dry", 0), number(s, "lamps", 0), 0);
	}
	if (ini.section_exist("areas"))
		for (const auto& line : ini.r_section("areas").Data)
		{
			Area a;
			a.always = 0;
			a.share[Moths] = 1;
			if (line.second.size() && sscanf(*line.second, "%f,%f,%f,%f,%f,%f,%f,%f,%f,%f,%f", &a.box.x, &a.box.y, &a.box.z, &a.box.w,
				a.share, a.share + 1, a.share + 2, a.share + 3, a.share + 4, &a.always, a.share + Moths) >= 9) areas.push_back(a);
			else Msg("! GRE air: cannot read the area %s", *line.first);
		}
	Msg("* GRE air: table with %u areas", u32(areas.size()));
}

// Grows from x to y, stays, fades from z to w. Hours may go over midnight.
float span(const Fvector4& s, float v, bool circle)
{
	if (circle && v < s.x) v += 24;
	const float up = s.y > s.x ? between(s.x, s.y, v) : v >= s.x ? 1.f : 0.f;
	return up * (s.w > s.z ? 1 - between(s.z, s.w, v) : v <= s.w ? 1.f : 0.f);
}

// Comes and goes by itself, so that the same weather is not always the same.
float mood(const Rule& r, u32 kind, float hour)
{
	using GammaLuck::chance;
	const u32 seed = GammaLuck::seed();
	if (r.days < 1 && chance(GammaLuck::day(hour), kind + 11) >= r.days) return 0;
	if (r.wave <= 0 || r.busy >= 1) return 1;
	const float t = Device.fTimeGlobal / (r.wave * 60);
	const u32 n = u32(t);
	auto on = [&](u32 k) { return chance(seed + k, kind + 101) < r.busy ? .5f + .5f * chance(seed + k, kind + 201) : 0.f; };
	return on(n) + (on(n + 1) - on(n)) * between(.7f, 1, t - n);
}

void rules(const Fvector& eye, float hour, float strength, const CEnvDescriptor& now)
{
	float share[Kinds] = {1, 1, 1, 1, 1, 1}, always = 0, sum = 1;
	for (const Area& a : areas)
	{
		// Changes smoothly over 100 m around the borders.
		const float dx = _max(a.box.x - eye.x, eye.x - a.box.z), dz = _max(a.box.y - eye.z, eye.z - a.box.w);
		const float in = 1 - between(-50, 50, _max(dx, dz));
		if (in <= 0) continue;
		const float w = in / (1.001f - in);
		sum += w;
		always += w * a.always;
		for (u32 k = 0; k < Kinds; ++k) share[k] += w * a.share[k];
	}
	const float rain = between(0, .25f, clampr(now.rain_density, 0.f, 1.f)), fog = 1 - between(150, 350, now.fog_distance / gre_far_now);
	float got[Kinds];
	for (u32 k = 0; k < Kinds; ++k)
	{
		const Rule& r = table[k];
		got[k] = r.amount * share[k] / sum * (r.outside + (1 - r.outside) * span(r.hours, hour, true)) *
			(1 + (r.rain - 1) * rain) * (1 + (r.fog - 1) * fog) * span(r.wind, strength, false) * mood(r, k, hour);
		if (k > Fireflies) continue; // the rest does not ask for the place
		c.where[k] = r.open;
		c.where2[k] = r.more;
	}
	always /= sum;
	got[Leaves] = _max(got[Leaves], always);
	c.where2[Leaves].w = clampr(always, 0.f, 1.f);
	for (u32 k = 0; k < Kinds; ++k) got[k] *= wish[k];
	c.rates.set(got[Dust], got[Pollen], got[Leaves], got[Midges]);
	c.rates2.x = got[Fireflies];
	c.moths.x = got[Moths] * between(3, 10, GammaCold::degrees);
	static u32 told = 0;
	if (GammaFrameLog::period && Device.dwTimeGlobal - told > u32(GammaFrameLog::period) * 1000)
	{
		told = Device.dwTimeGlobal;
		Msg("GRE air: hour %.1f wind %.2f rain %.2f fog %.0f: dust %.2f pollen %.2f leaves %.2f midges %.2f fireflies %.2f moths %.2f around %.0f lamps", hour, strength,
			now.rain_density, now.fog_distance, got[0], got[1], got[2], got[3], got[4], c.moths.x, c.moths.y);
		if (c.moths.y > 0) Msg("GRE air: the nearest lamp at %.1f %.1f %.1f", c.lampPos[0].x + anchor.x, c.lampPos[0].y + anchor.y, c.lampPos[0].z + anchor.z);
	}
}

bool on() { return (amount > 0 || GammaColdR4::falling()) && g_pGameLevel && g_pGamePersistent && !Device.m_SecondViewport.IsSVPFrame() && !RImplementation.o.dx10_msaa; }
}

void tree(FTreeVisual& tree)
{
	const Fbox& b = tree.vis.box;
	const float width = _max(b.max.x - b.min.x, b.max.z - b.min.z);
	if (b.max.y - b.min.y < 3.5f || width < 2.5f || !tree.shader || !tree.shader->E[0] || tree.shader->E[0]->passes.empty()) return;
	const auto& list = tree.shader->E[0]->passes[0]->T;
	if (!list || list->empty() || !(*list)[0].second) return;
	LPCSTR name = *(*list)[0].second->cName;
	static std::unordered_map<std::string, bool> known;
	auto k = known.find(name);
	if (k == known.end())
	{
		bool leafy = strstr(name, "trees") || strstr(name, "prop_tree") || strstr(name, "vetk") || strstr(name, "list");
		for (LPCSTR bare : {"kora", "bark", "stvol", "stem", "trunk", "elka", "el_", "sosna", "pine", "spruce", "suh", "sux", "dead", "kamish", "kamysh", "spil", "byaka"})
			if (strstr(name, bare)) leafy = false;
			// The pines of the Red Forest shed their rusty crowns too.
			if ((strstr(name, "pine") || strstr(name, "spruce")) && strstr(name, "red_forest") && !strstr(name, "bark") && !strstr(name, "dead")) leafy = true;
		k = known.emplace(name, leafy).first;
		Msg("* GRE air: %s %s", leafy ? "leaves of" : "no leaves from", name);
	}
	if (!k->second || (strstr(name, "bush") && b.max.y - b.min.y < 6)) return;
	Crown w = {(b.min.x + b.max.x) * .5f, (b.min.z + b.max.z) * .5f, width * .42f,
		b.min.y + (b.max.y - b.min.y) * .3f, b.max.y - (b.max.y - b.min.y) * .1f};
	crowns[square(w.x, w.z)].push_back(w);
	++crownCount;
}

void clear()
{
	if (crownCount) Msg("* GRE air: %u crowns", crownCount);
	crowns.clear();
	crownCount = 0;
	for (Place& p : places) p = Place();
	fresh = true;
}

void step()
{
	static u32 seen = GammaTables::version;
	if (GammaTables::again(seen)) load();
	if (!on() || !create())
	{
		fresh = true;
		return;
	}
	GammaFrameLog::mark("air");
	stepped = Device.dwFrame;
	auto& env = g_pGamePersistent->Environment();
	auto& now = *env.CurrentEnv;
	const Fvector eye = Device.vCameraPosition;
	const float dt = clampr(Device.fTimeDelta, 0.f, .05f);
	if (eye.distance_to(lastEye) > 30) fresh = true;

	const Fvector old = anchor;
	anchor.set(floorf(eye.x / Anchor) * Anchor, floorf(eye.y / Anchor) * Anchor, floorf(eye.z / Anchor) * Anchor);
	c.move.set(old.x - anchor.x, old.y - anchor.y, old.z - anchor.z, dt);
	c.eye.set(eye.x - anchor.x, eye.y - anchor.y, eye.z - anchor.z, fmodf(Device.fTimeGlobal, 3600.f));
	Fvector speed;
	speed.sub(eye, lastEye).div(_max(Device.fTimeDelta, .001f));
	if (fresh || speed.magnitude() > 12) speed.set(0, 0, 0);
	c.body.set(speed.x, speed.y, speed.z, 0);
	lastEye = eye;

	gpu.waves->prepare_view();
	gpu.leaves->prepare_view();
	cover(eye);
	lamps(eye);

	const float strength = clampr(_max(now.wind_velocity, 60.f) * .001f, 0.f, 1.f);
	const float angle = -now.wind_direction + PI_DIV_2;
	c.wind.set(_cos(angle), _sin(angle), .35f + 7.5f * strength, strength);
	auto wrap = [](double v) { return float(v - floor(v)); };
	const float grass = _max(ps_ssfx_wind_grass.x, .1f);
	c.anim.set(wrap((double(anchor.x) - double(env.wind_anim.x) * grass) * .018), wrap((double(anchor.z) - double(env.wind_anim.y) * grass) * .018), wish[0], 0);
	c.grid.set((iFloor(eye.x / Cell) - int(Side / 2)) * Cell - anchor.x, (iFloor(eye.z / Cell) - int(Side / 2)) * Cell - anchor.z, 0, 0);

	const float hour = env.GetGameTime() / 3600.f;
	const float day = between(5, 7, hour) * (1 - between(19.5f, 21.5f, hour));
	c.rates2.set(0, clampr(now.rain_density, 0.f, 1.f), day, amount);
	rules(eye, hour, strength, now);

	c.sunDir.set(now.sun_dir.x, now.sun_dir.y, now.sun_dir.z, GammaHaze::exposure());
	c.sunColor.set(now.sun_color.x, now.sun_color.y, now.sun_color.z, 0);
	c.sunColor.mul(ps_r2_sun_lumscale);
	c.skyColor.set(now.hemi_color.x + now.ambient.x, now.hemi_color.y + now.ambient.y, now.hemi_color.z + now.ambient.z, 0);
	c.skyColor.mul(ps_r2_sun_lumscale_hemi);
	// No daylight in a laboratory: only lamps show the dust there.
	for (const auto& l : GammaWorld::locations)
		if (l.room && l.distance(eye) < 100.f)
		{
			c.sunColor.set(0, 0, 0, 0);
			c.skyColor.set(0, 0, 0, 0);
			break;
		}
	c.skyColor.w = 2.f / (Device.mProject._22 * Device.dwHeight);

	c.world[0] = iFloor(anchor.x + .5f);
	c.world[1] = iFloor(anchor.z + .5f);
	c.options[0] = fresh;
	c.options[1] = 0;
	c.options[3] = 0;
	if (amount > 0)
	{
		compute(gpu.move, nullptr);
		fresh = false;
	}
}

void shade(const Fmatrix& sun, bool nearest)
{
	if (stepped != Device.dwFrame || amount <= 0) return;
	Fmatrix place;
	place.translate(anchor);
	c.shadow.mul(sun, place);
	c.options[1] = nearest;
	c.options[3] = 1;
	shaded = Device.dwFrame;
	compute(gpu.shade, RImplementation.Target->rt_smap_depth->pTexture->get_SRView());
}

void draw()
{
	if (stepped != Device.dwFrame || gre_under > .5f) return; // nothing flies under water
	GammaFrameLog::mark("air");
	auto* x = HW.pContext;
	Fmatrix turn = Device.mView;
	turn.c.set(0, 0, 0);
	c.view.mul(Device.mProject, turn);
	c.right.set(Device.vCameraRight.x, Device.vCameraRight.y, Device.vCameraRight.z, 0);
	c.up.set(Device.vCameraTop.x, Device.vCameraTop.y, Device.vCameraTop.z, 0);
	c.options[3] = shaded == Device.dwFrame;
	send();
	if (amount <= 0) return;

	GammaKeepState keep;
	ID3D11ShaderResourceView* views[] = {gpu.cover[0], gpu.cover[1], gpu.waves->get_SRView(), nullptr, gpu.read};
	ID3D11ShaderResourceView* leaves = gpu.leaves->get_SRView();
	x->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
	x->VSSetShader(gpu.vs, nullptr, 0);
	x->PSSetShader(gpu.ps, nullptr, 0);
	x->VSSetConstantBuffers(0, 1, &gpu.constants);
	x->PSSetConstantBuffers(0, 1, &gpu.constants);
	x->VSSetShaderResources(0, 5, views);
	x->VSSetSamplers(0, 1, &gpu.wrap);
	x->PSSetShaderResources(5, 1, &leaves);
	x->PSSetSamplers(2, 1, &gpu.smooth);
	x->OMSetBlendState(gpu.blend, nullptr, ~0u);
	x->OMSetDepthStencilState(gpu.depth, 0);
	x->RSSetState(gpu.raster);
	x->Draw(Total * 6, 0);
	GammaFrameLog::mark("postprocess");
}

ID3D11Buffer* share(ID3D11ShaderResourceView* (&views)[2], ID3D11ShaderResourceView*& wind, Fvector& from)
{
	if (stepped != Device.dwFrame) return nullptr;
	views[0] = gpu.cover[0];
	views[1] = gpu.cover[1];
	wind = gpu.waves->get_SRView();
	from = anchor;
	return gpu.constants;
}

bool cover(ID3D11ShaderResourceView* (&views)[2], Fvector& corner)
{
	corner.set(0, 0, 0);
	if (stepped != Device.dwFrame) return false;
	views[0] = gpu.cover[0];
	views[1] = gpu.cover[1];
	corner.set(c.grid.x + anchor.x, anchor.y, c.grid.y + anchor.z);
	return true;
}

void close()
{
	_RELEASE(gpu.move);
	_RELEASE(gpu.shade);
	_RELEASE(gpu.vs);
	_RELEASE(gpu.ps);
	_RELEASE(gpu.constants);
	_RELEASE(gpu.write);
	_RELEASE(gpu.read);
	_RELEASE(gpu.specks);
	for (u32 i = 0; i < 2; ++i)
	{
		_RELEASE(gpu.cover[i]);
		_RELEASE(gpu.coverMap[i]);
	}
	_RELEASE(gpu.wrap);
	_RELEASE(gpu.compare);
	_RELEASE(gpu.smooth);
	_RELEASE(gpu.blend);
	_RELEASE(gpu.depth);
	_RELEASE(gpu.raster);
	gpu.waves.destroy();
	gpu.leaves.destroy();
	gpu.tried = gpu.ready = false;
	fresh = true;
}
}
