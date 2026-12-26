#include "stdafx.h"
#pragma hdrstop
#include "GammaCompile.h"
#include "GammaMeadow.h"
#include "GammaTrees.h"
#include "GammaOcclusion.h"
#include "GammaKeepState.h"
#include "GammaFrameLog.h"
#include "../xrRender/DetailManager.h"
#include "../xrRender/ResourceManager.h"
#include "../xrRender/dxRenderDeviceRender.h"
#include "../xrRenderDX10/dx10BufferUtils.h"
#include "../../xrCore/GammaWork.h"
#include "../../xrCore/GammaWorld.h"
#include <future>
#include <map>
#include <string>
#include <vector>

namespace GammaMeadow
{
int distance = 280;

namespace
{
constexpr u32 TuftSlot = 103, Side = 16, Blades = 28, FarBlades = 12;

struct Tuft
{
	Fvector place;
	u32 shape, low, top; // height in cm, thickness of the growth, light, chance; colours below and above
};

struct Chunk
{
	Fbox box;
	u32 first, count;
};

struct Field
{
	ID3DBuffer* buffer = nullptr;
	ID3DShaderResourceView* view = nullptr;
	ID3D11ShaderResourceView* colours = nullptr; // one point for a cell, w tells how thick the grass is
	std::vector<Chunk> chunks;
};
std::map<const CDetailManager*, Field> fields;
std::map<const CDetailManager*, std::future<Field>> jobs;

const Field* find(const CDetailManager& grass)
{
	const auto job = jobs.find(&grass);
	if (job != jobs.end())
	{
		if (job->second.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return nullptr;
		fields[&grass] = job->second.get();
		jobs.erase(job);
	}
	const auto found = fields.find(&grass);
	return found == fields.end() || !found->second.buffer ? nullptr : &found->second;
}

struct Vertex
{
	float x, y, z;
	short u, v, t, mid;
};
ID3DVertexBuffer* vertices = nullptr;
ID3DIndexBuffer* indices = nullptr;
ref_geom geometry;

ref_vs vs;
ref_ps ps;
ref_ctable constants;
ref_constant base, eye, range;
R_constant_table* made = nullptr; // for the constants of this pass

const char* Lines = R"(
#define SSFX_WIND_ISGRASS
#include "common.h"
#include "check_screenspace.h"
#include "screenspace_mvectors.h"
#ifdef SSFX_WIND
	#include "screenspace_wind.h"
#endif
struct Tuft { float3 place; uint shape, low, top; };
StructuredBuffer<Tuft> gamma_tufts : register(t103);
uniform float4 gamma_base;
uniform float4 gamma_eye;
uniform float4 gamma_range; // grows from, is whole at, starts to go at, is gone at

float3 gammaColour(uint c) { return float3(c & 255, c >> 8 & 255, c >> 16 & 255) / 255.0f; }

v2p_bumped main(v_detail v, uint id : SV_InstanceID)
{
	Tuft t = gamma_tufts[uint(gamma_base.x + 0.5f) + id];
	float chance = (t.shape >> 24) / 255.0f, hemi = (t.shape >> 16 & 255) / 255.0f;
	float2 away = t.place.xz - gamma_eye.xz;
	float d = max(length(away), 0.01f);
	float grown = smoothstep(gamma_range.x, gamma_range.y, d) * (1 - smoothstep(gamma_range.z, gamma_range.w, d));
	// The farther the fewer and the wider.
	float share = lerp(1.0f, 0.42f, saturate((d - gamma_range.y) / (gamma_eye.w - gamma_range.y)));
	float blade = v.pos.x;
	grown *= saturate(1 + share * 28.0f - blade) * saturate(1 + (t.shape >> 8 & 255) / 255.0f * share * 28.0f - blade);
	// Never thinner than a point of the screen.
	float height = (t.shape & 255) * 0.01f * grown, width = max(0.07f, d * 0.0013f) / share;
	float3 r = frac(sin((blade + 1) * float3(12.9898f, 78.233f, 37.719f) + chance * 91.7f) * 43758.547f);
	float2 side = float2(away.y, -away.x) / d;
	float4 P = float4(t.place, 1);
	P.xz += (r.xy - 0.5f) * 2.6f;
	float H = height * lerp(0.45f, 1.0f, r.z) * v.pos.y;
	P.xz += side * width * v.pos.z * (grown > 0.01f);
	P.xz += (r.yz - 0.5f) * H * 0.9f;
	P.y += H - 0.1f;
	float4 was = P;
#ifdef SSFX_WIND
	was.xyz += ssfx_wind_grass(P.xyz, H, ssfx_wind_setup(), true);
	P.xyz += ssfx_wind_grass(P.xyz, H, ssfx_wind_setup(), false);
#endif
	v2p_bumped O = (v2p_bumped)0;
	float3 N = mul((float3x3)m_WV, float3(0, 1, 0));
	O.M1 = float3(1, 0, N.x);
	O.M2 = float3(0, 0, N.y);
	O.M3 = float3(0, 0, N.z);
	O.RDrops = float4(lerp(gammaColour(t.low), gammaColour(t.top), v.pos.y) * lerp(0.75f, 1.2f, r.x), 0);
	O.position = float4(mul(m_V, P), clamp(hemi, 0.05f, 1.0f));
	O.hpos = mul(m_VP, P);
	O.vel_curr = O.hpos;
	O.vel_prev = mul(m_vp_prev, was);
	O.sss_extra = float4(0, 0, chance, H);
	O.hpos.xy = ssfx_taa_jitter(O.hpos);
	return O;
}
)";

const char GroundLines[] = R"(
cbuffer Ground : register(b0) { float4 right, up, front, eye, map, range; } // w: tangents of half the view
Texture2D<float4> position : register(t0);
Texture2D<float4> colours : register(t1);
SamplerState smooth : register(s0);
float4 fullVS(uint v : SV_VertexID) : SV_Position { return float4(float2((v << 1) & 2, v & 2) * float2(2, -2) + float2(-1, 1), 0, 1); }
float hash(float2 p) { p = frac(p * float2(.1031, .1030)); p += dot(p, p.yx + 33.33); return frac((p.x + p.y) * p.x); }
float patches(float2 p)
{
	float2 i = floor(p), f = p - i;
	f = f * f * (3 - 2 * f);
	return lerp(lerp(hash(i), hash(i + float2(1, 0)), f.x), lerp(hash(i + float2(0, 1)), hash(i + 1), f.x), f.y);
}
float4 groundPS(float4 clip : SV_Position) : SV_Target0
{
	float4 g = position.Load(int3(clip.xy, 0));
	if (g.z < range.x * .6) discard;
	uint bits = asuint(g.w);
	float mtl = float(((bits >> 21) & 15) + ((bits & 0x80000000) ? 16 : 0)) / 31. * 1.3333;
	if (abs(mtl - .95) > .04) discard; // land only
	float2 n = clip.xy * range.zw * float2(2, -2) + float2(-1, 1);
	float3 at = eye.xyz + (front.xyz + right.xyz * (n.x * right.w) + up.xyz * (n.y * up.w)) * g.z;
	float2 turn;
	sincos(g.x * 3.14159, turn.x, turn.y);
	float side = sqrt(saturate(1 - g.y * g.y));
	float high = right.y * turn.y * side + up.y * turn.x * side + front.y * g.y;
	float2 uv = at.xz * map.xy + map.zw;
	float4 c = colours.SampleLevel(smooth, uv, 0);
	float amount = c.w * smoothstep(range.x, range.y, distance(at.xz, eye.xz)) * smoothstep(.45, .75, high) * all(uv == saturate(uv));
	float spots = patches(at.xz * .9) * .5 + patches(at.xz * .21 + 5) * .5;
	return float4(c.rgb / max(c.w, .01) * lerp(.7, 1.05, spots), amount * .85);
}
)";

struct Ground
{
	ID3D11VertexShader* vs = nullptr;
	ID3D11PixelShader* ps = nullptr;
	ID3D11Buffer* constants = nullptr;
	ID3D11BlendState* blend = nullptr;
	ID3D11DepthStencilState* depth = nullptr;
	ID3D11RasterizerState* raster = nullptr;
	ID3D11SamplerState* sampler = nullptr;
	bool tried = false, ready = false;
} painting;

bool createGround()
{
	if (painting.tried) return painting.ready;
	painting.tried = true;
	auto* d = HW.pDevice;
	auto build = [](const char* entry, const char* target)
	{
		ID3DBlob *code = nullptr, *errors = nullptr;
		if (FAILED(GammaCompile(GroundLines, sizeof(GroundLines) - 1, "GammaMeadow", nullptr, nullptr, entry, target, D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code, &errors)))
			Msg("! GRE meadow: %s", errors ? (LPCSTR)errors->GetBufferPointer() : "not compiled");
		_RELEASE(errors);
		return code;
	};
	ID3DBlob *v = build("fullVS", "vs_5_0"), *p = build("groundPS", "ps_5_0");
	bool ok = v && p && SUCCEEDED(d->CreateVertexShader(v->GetBufferPointer(), v->GetBufferSize(), nullptr, &painting.vs)) &&
		SUCCEEDED(d->CreatePixelShader(p->GetBufferPointer(), p->GetBufferSize(), nullptr, &painting.ps));
	_RELEASE(v);
	_RELEASE(p);
	D3D11_BUFFER_DESC b = {6 * sizeof(Fvector4), D3D11_USAGE_DYNAMIC, D3D11_BIND_CONSTANT_BUFFER, D3D11_CPU_ACCESS_WRITE, 0, 0};
	ok = ok && SUCCEEDED(d->CreateBuffer(&b, nullptr, &painting.constants));
	D3D11_BLEND_DESC blend = {};
	auto& r = blend.RenderTarget[0]; // the shine stays
	r.BlendEnable = TRUE;
	r.SrcBlend = D3D11_BLEND_SRC_ALPHA;
	r.DestBlend = D3D11_BLEND_INV_SRC_ALPHA;
	r.BlendOp = r.BlendOpAlpha = D3D11_BLEND_OP_ADD;
	r.SrcBlendAlpha = D3D11_BLEND_ZERO;
	r.DestBlendAlpha = D3D11_BLEND_ONE;
	r.RenderTargetWriteMask = 7;
	ok = ok && SUCCEEDED(d->CreateBlendState(&blend, &painting.blend));
	D3D11_DEPTH_STENCIL_DESC depth = {};
	ok = ok && SUCCEEDED(d->CreateDepthStencilState(&depth, &painting.depth));
	D3D11_RASTERIZER_DESC raster = {};
	raster.FillMode = D3D11_FILL_SOLID;
	raster.CullMode = D3D11_CULL_NONE;
	raster.DepthClipEnable = TRUE;
	ok = ok && SUCCEEDED(d->CreateRasterizerState(&raster, &painting.raster));
	D3D11_SAMPLER_DESC s = {};
	s.Filter = D3D11_FILTER_MIN_MAG_LINEAR_MIP_POINT;
	s.AddressU = s.AddressV = s.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
	ok = ok && SUCCEEDED(d->CreateSamplerState(&s, &painting.sampler));
	return painting.ready = ok;
}

bool read(std::string& text, LPCSTR name)
{
	string_path file;
	strconcat(sizeof(file), file, ::Render->getShaderPath(), name);
	FS.update_path(file, "$game_shaders$", file);
	IReader* reader = FS.r_open(file);
	if (!reader) return false;
	text.assign((const char*)reader->pointer(), reader->length());
	FS.r_close(reader);
	return true;
}

template <class T, class R>
bool compile(R& result, LPCSTR name, LPCSTR target, const std::string& text)
{
	T* shader = xr_new<T>();
	shader->set_name(name);
	R keep = shader;
	void* to = shader;
	if (FAILED(::Render->shader_compile(name, (DWORD const*)text.c_str(), UINT(text.size()), "main", target,
		D3D10_SHADER_PACK_MATRIX_ROW_MAJOR, to))) return false;
	result = keep;
	return true;
}

// The pixel shader is the one of the near grass, only its colour comes from the blade and not from a picture.
bool create(R_constant_table* pass)
{
	if (made == pass) return !!constants;
	made = pass;
	constants = nullptr;
	if (!vs || !ps)
	{
		std::string text;
		if (!read(text, "deffer_grass.ps")) return false;
		const size_t branch = text.find("!defined(MSAA_ALPHATEST_DX10_1)"), load = branch == std::string::npos ? branch : text.find("surface_bumped", branch);
		const size_t end = load == std::string::npos ? load : text.find(';', load);
		if (end != std::string::npos)
		{
			text.replace(load, end + 1 - load, "surface_bumped S = (surface_bumped)0; S.base = float4(I.RDrops.xyz, 1);");
			text.insert(0, "#define clip(x)\n");
		}
		if (end == std::string::npos || !compile<SVS>(vs, "gamma_meadow2.vs", "vs_2_0", Lines) || !vs->vs ||
			!compile<SPS>(ps, "gamma_meadow1.ps", "ps_2_0", text) || !ps->ps)
		{
			Msg("~ GRE meadow: the grass shaders of the pack are unknown, there will be no distant grass");
			vs = nullptr;
			ps = nullptr;
			return false;
		}
	}
	R_constant_table table;
	table.merge(&ps->constants);
	table.merge(&vs->constants);
	if (!GammaTrees::adopt("meadow", table, pass)) return false;
	constants = DEV->_CreateConstantTable(table);
	base = constants->get("gamma_base");
	eye = constants->get("gamma_eye");
	range = constants->get("gamma_range");
	if (geometry) return true;

	static D3DVERTEXELEMENT9 decl[] =
	{
		{0, 0, D3DDECLTYPE_FLOAT3, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_POSITION, 0},
		{0, 12, D3DDECLTYPE_SHORT4, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_TEXCOORD, 0},
		D3DDECL_END()
	};
	Vertex v[Blades * 3];
	u16 n[Blades * 3];
	for (u32 i = 0; i < Blades * 3; ++i)
	{
		const float corner[3][2] = {{0, -.5f}, {1, 0}, {0, .5f}};
		v[i] = {float(i / 3), corner[i % 3][0], corner[i % 3][1], 0, 0, 0, 0};
		n[i] = u16(i);
	}
	R_CHK(dx10BufferUtils::CreateVertexBuffer(&vertices, v, sizeof(v)));
	R_CHK(dx10BufferUtils::CreateIndexBuffer(&indices, n, sizeof(n)));
	geometry.create(decl, vertices, indices);
	return true;
}

// Small level of a block compressed picture.
struct Picture
{
	int width = 0, height = 0;
	std::vector<u8> pixels; // rgba

	bool load(LPCSTR name)
	{
		string_path file;
		if (!GammaWorld::texture(file, name) && !FS.exist(file, "$level$", name, ".dds") &&
			!FS.exist(file, "$game_textures$", name, ".dds")) return false;
		IReader* reader = FS.r_open(file);
		if (!reader) return false;
		const u8* d = (const u8*)reader->pointer();
		const size_t size = reader->length();
		u32 head[32] = {};
		if (size > 128) CopyMemory(head, d, 128);
		const bool one = head[21] == MAKEFOURCC('D', 'X', 'T', '1'), five = head[21] == MAKEFOURCC('D', 'X', 'T', '5');
		width = int(head[4]);
		height = int(head[3]);
		size_t at = 128;
		const u32 block = one ? 8 : 16;
		for (u32 level = 1; level < head[7] && width > 512; ++level)
		{
			at += size_t(_max(1, width / 4)) * _max(1, height / 4) * block;
			width /= 2;
			height /= 2;
		}
		const bool good = (one || five) && width >= 4 && height >= 4 && at + size_t(width / 4) * (height / 4) * block <= size;
		if (good) decode(d + at, block);
		FS.r_close(reader);
		return good;
	}

	void decode(const u8* d, u32 block)
	{
		pixels.resize(size_t(width) * height * 4);
		for (int by = 0; by < height / 4; ++by)
			for (int bx = 0; bx < width / 4; ++bx, d += block)
			{
				const u8* c = d + block - 8;
				const u16 a = *(const u16*)c, b = *(const u16*)(c + 2);
				const u32 bits = *(const u32*)(c + 4);
				int colour[4][3];
				for (int i = 0; i < 2; ++i)
				{
					const u16 v = i ? b : a;
					colour[i][0] = (v >> 11) * 255 / 31;
					colour[i][1] = (v >> 5 & 63) * 255 / 63;
					colour[i][2] = (v & 31) * 255 / 31;
				}
				const bool four = block == 16 || a > b;
				for (int k = 0; k < 3; ++k)
				{
					colour[2][k] = four ? (2 * colour[0][k] + colour[1][k]) / 3 : (colour[0][k] + colour[1][k]) / 2;
					colour[3][k] = four ? (colour[0][k] + 2 * colour[1][k]) / 3 : 0;
				}
				u64 alphas = 0;
				if (block == 16) CopyMemory(&alphas, d + 2, 6);
				for (int i = 0; i < 16; ++i)
				{
					const u32 k = bits >> i * 2 & 3;
					int alpha = 255;
					if (block == 16)
					{
						const int e = int(alphas >> i * 3 & 7), p = d[0], q = d[1];
						alpha = e == 0 ? p : e == 1 ? q : p > q ? ((8 - e) * p + (e - 1) * q) / 7 : e < 6 ? ((6 - e) * p + (e - 1) * q) / 5 : e == 6 ? 0 : 255;
					}
					else if (!four && k == 3) alpha = 0;
					u8* to = &pixels[(size_t(by * 4 + i / 4) * width + bx * 4 + i % 4) * 4];
					to[0] = u8(colour[k][0]);
					to[1] = u8(colour[k][1]);
					to[2] = u8(colour[k][2]);
					to[3] = u8(alpha);
				}
			}
	}

	const u8* at(float u, float v) const
	{
		const int x = ((iFloor(u * width) % width) + width) % width, y = ((iFloor(v * height) % height) + height) % height;
		return &pixels[(size_t(y) * width + x) * 4];
	}
};

struct Kind
{
	float height = .4f, share = 0; // how much of its place the plant covers
	u32 low = 0, top = 0;
};

u32 pack(const Fvector& c)
{
	const auto one = [](float v) { return u32(clampr(iFloor(v + .5f), 0, 255)); };
	return one(c.x) | one(c.y) << 8 | one(c.z) << 16;
}

Kind study(const CDetail& plant, std::map<std::string, Picture>& pictures)
{
	Kind kind;
	kind.height = _max(.05f, plant.bv_bb.max.y) * (plant.m_fMinScale + plant.m_fMaxScale) * .5f;
	const shared_str& name = plant.texture;
	auto found = pictures.find(*name);
	if (found == pictures.end())
	{
		found = pictures.emplace(*name, Picture()).first;
		if (!found->second.load(*name)) found->second.pixels.clear();
	}
	const Picture& picture = found->second;
	if (picture.pixels.empty()) return kind;
	Fvector sum[2] = {{0, 0, 0}, {0, 0, 0}};
	float weight[2] = {0, 0}, area = 0;
	const float middle = plant.bv_bb.max.y * .5f;
	for (u32 i = 0; i + 2 < plant.number_indices; i += 3)
	{
		const auto &a = plant.vertices[plant.indices[i]], &b = plant.vertices[plant.indices[i + 1]], &c = plant.vertices[plant.indices[i + 2]];
		Fvector p, q, n;
		p.sub(b.P, a.P);
		q.sub(c.P, a.P);
		n.crossproduct(p, q);
		const float piece = n.magnitude() / 72.f;
		for (int s = 0; s < 8; ++s)
			for (int t = 0; s + t < 8; ++t)
			{
				const float u = (s + .33f) / 8.f, v = (t + .33f) / 8.f;
				const u8* x = picture.at(a.u + (b.u - a.u) * u + (c.u - a.u) * v, a.v + (b.v - a.v) * u + (c.v - a.v) * v);
				if (x[3] < 128) continue;
				const int half = a.P.y + p.y * u + q.y * v > middle;
				sum[half].add(Fvector().set(x[0], x[1], x[2]).mul(piece));
				weight[half] += piece;
				area += piece;
			}
	}
	for (int half = 0; half < 2; ++half)
		if (weight[half] <= 0)
		{
			sum[half] = sum[!half];
			weight[half] = weight[!half];
		}
	if (area <= 0) return kind;
	kind.share = area;
	// The feet of the blades stand in the shade of the others.
	kind.low = pack(sum[0].mul(.7f / weight[0]));
	kind.top = pack(sum[1].mul(1.f / weight[1]));
	return kind;
}

Field make(const CDetailManager& grass)
{
	CTimer spent;
	spent.Start();
	std::map<std::string, Picture> pictures;
	std::vector<Kind> kinds;
	for (u32 i = 0; i < grass.objects.size(); ++i) kinds.push_back(study(*grass.objects[i], pictures));

	const u32 wide = (grass.dtH.size_x + Side - 1) / Side, deep = (grass.dtH.size_z + Side - 1) / Side;
	std::vector<std::vector<Tuft>> parts(wide * deep);
	std::vector<Fbox> boxes(parts.size());
	std::vector<u32> map(size_t(grass.dtH.size_x) * grass.dtH.size_z, 0);
	GammaWork::parallel(u32(parts.size()), [&](u32 index)
	{
		CRandom random(index * 7919 + 13);
		Fbox& box = boxes[index];
		box.invalidate();
		const u32 x0 = index % wide * Side, z0 = index / wide * Side;
		for (u32 z = z0; z < _min(z0 + Side, grass.dtH.size_z); ++z)
			for (u32 x = x0; x < _min(x0 + Side, grass.dtH.size_x); ++x)
			{
				DetailSlot& cell = grass.dtSlots[z * grass.dtH.size_x + x];
				float amount[4], all = 0, covered = 0;
				Fvector mean = {0, 0, 0};
				for (int k = 0; k < 4; ++k)
				{
					amount[k] = 0;
					const u32 id = cell.r_id(k);
					if (id == DetailSlot::ID_Empty || id >= kinds.size() || kinds[id].share <= 0) continue;
					const DetailPalette& p = cell.palette[k];
					amount[k] = float(p.a0 + p.a1 + p.a2 + p.a3) / 60.f;
					all += amount[k];
					covered += amount[k] * kinds[id].share;
					const Kind& kind = kinds[id];
					const auto part = [](u32 c, int i) { return float(c >> i * 8 & 255); };
					for (int i = 0; i < 3; ++i) mean[i] += amount[k] * kind.share * (part(kind.low, i) * .4f + part(kind.top, i) * .6f);
				}
				if (all < .02f) continue;
				// Colours are kept multiplied by w, so bare cells beside do not darken them.
				const float thickness = _min(1.f, _sqrt(covered * 6.f));
				map[size_t(z) * grass.dtH.size_x + x] = pack(mean.mul(thickness / covered)) | u32(thickness * 255.f) << 24;
				float pick = random.randF(all);
				int which = 0;
				while (which < 3 && (pick -= amount[which]) > 0) ++which;
				while (which > 0 && amount[which] <= 0) --which;
				while (which < 3 && amount[which] <= 0) ++which;
				const Kind& kind = kinds[cell.r_id(which)];
				Tuft t;
				t.place.set(float(int(x) - grass.dtH.offs_x) * dm_slot_size + random.randF(-.6f, .6f),
					cell.r_ybase() + grass.m_shift.y + cell.r_yheight() * .5f,
					float(int(z) - grass.dtH.offs_z) * dm_slot_size + random.randF(-.6f, .6f));
				const float thick = 255.f * (.25f + .75f * thickness);
				const u32 high = u32(clampr(iFloor(kind.height * 100.f), 12, 255));
				t.shape = high | u32(thick) << 8 | u32(cell.r_qclr(cell.c_hemi, 15) * 255.f) << 16 | u32(random.randI(256)) << 24;
				t.low = kind.low;
				t.top = kind.top;
				parts[index].push_back(t);
				box.modify(t.place);
			}
		box.grow(3.f);
	});

	std::vector<Tuft> all;
	Field field;
	for (u32 i = 0; i < parts.size(); ++i)
	{
		if (parts[i].empty()) continue;
		field.chunks.push_back({boxes[i], u32(all.size()), u32(parts[i].size())});
		all.insert(all.end(), parts[i].begin(), parts[i].end());
	}
	if (all.empty()) return {};
	D3D11_BUFFER_DESC desc = {};
	desc.ByteWidth = UINT(all.size() * sizeof(Tuft));
	desc.Usage = D3D11_USAGE_IMMUTABLE;
	desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
	desc.MiscFlags = D3D11_RESOURCE_MISC_BUFFER_STRUCTURED;
	desc.StructureByteStride = sizeof(Tuft);
	D3D11_SUBRESOURCE_DATA data = {all.data()};
	if (FAILED(HW.pDevice->CreateBuffer(&desc, &data, &field.buffer))) return {};
	if (FAILED(HW.pDevice->CreateShaderResourceView(field.buffer, nullptr, &field.view)))
	{
		_RELEASE(field.buffer);
		return {};
	}
	D3D11_TEXTURE2D_DESC sheet = {grass.dtH.size_x, grass.dtH.size_z, 1, 1, DXGI_FORMAT_R8G8B8A8_UNORM, {1, 0}, D3D11_USAGE_IMMUTABLE, D3D11_BIND_SHADER_RESOURCE, 0, 0};
	D3D11_SUBRESOURCE_DATA dots = {map.data(), grass.dtH.size_x * 4, 0};
	ID3D11Texture2D* texture = nullptr;
	if (SUCCEEDED(HW.pDevice->CreateTexture2D(&sheet, &dots, &texture))) HW.pDevice->CreateShaderResourceView(texture, nullptr, &field.colours);
	_RELEASE(texture);
	Msg("* GRE meadow: %u tufts, %.1f MB, %.0f ms", u32(all.size()), desc.ByteWidth / 1048576.f, spent.GetElapsed_sec() * 1000.f);
	return field;
}
}

void load(const CDetailManager& grass, bool aside)
{
	unload(grass);
	if (!grass.dtFS) return;
	if (aside) jobs[&grass] = std::async(std::launch::async, [&grass] { return make(grass); });
	else fields[&grass] = make(grass);
}

void unload(const CDetailManager& grass)
{
	// It reads the cells of this grass: they have to stay until it is done.
	const auto job = jobs.find(&grass);
	if (job != jobs.end())
	{
		fields[&grass] = job->second.get();
		jobs.erase(job);
	}
	const auto found = fields.find(&grass);
	if (found == fields.end()) return;
	_RELEASE(found->second.view);
	_RELEASE(found->second.colours);
	_RELEASE(found->second.buffer);
	fields.erase(found);
}

void draw(const CDetailManager& grass)
{
	if (!distance || RImplementation.phase != CRender::PHASE_NORMAL || RImplementation.o.dx10_msaa || Device.m_SecondViewport.IsSVPFrame()) return;
	const Field* found = find(grass);
	if (!found || !grass.objects.size()) return;
	ShaderElement* element = &*grass.objects[0]->shader->E[0];
	if (!element || !create(&*element->passes[0]->constants)) return;

	const float whole = dm_fade * .85f, thin = whole + 60.f, last = _max(float(distance), whole + 20.f);
	const Fvector& from = Device.vCameraPosition;
	RCache.set_Element(element);
	RCache.set_CullMode(CULL_NONE);
	RCache.set_VS(vs);
	RCache.set_PS(ps);
	RCache.set_Constants(constants);
	RCache.set_Geometry(geometry);
	RCache.set_c(&*eye, from.x, from.y, from.z, thin);
	RCache.set_c(&*range, dm_fade * .45f, whole, last * .8f, last);
	HW.pContext->VSSetShaderResources(TuftSlot, 1, &found->view);
	CFrustum view;
	view.CreateFromMatrix(Device.mFullTransform, FRUSTUM_P_LRTB + FRUSTUM_P_FAR);
	const auto& chunks = found->chunks;
	u32 first = 0, count = 0, blades = 0;
	const auto flush = [&]
	{
		if (!count) return;
		RCache.set_c(&*base, float(first), 0.f, 0.f, 0.f);
		RCache.RenderInstanced(0, blades * 3, 0, blades, count);
		count = 0;
	};
	for (const Chunk& c : chunks)
	{
		const float x = _max(0.f, _max(c.box.min.x - from.x, from.x - c.box.max.x)), z = _max(0.f, _max(c.box.min.z - from.z, from.z - c.box.max.z));
		const float fx = _max(_abs(c.box.min.x - from.x), _abs(c.box.max.x - from.x)), fz = _max(_abs(c.box.min.z - from.z), _abs(c.box.max.z - from.z));
		if (x * x + z * z > last * last || fx * fx + fz * fz < _sqr(dm_fade * .45f)) continue;
		u32 mask = view.getMask();
		if (view.testAABB(c.box.data(), mask) == fcvNone || GammaOcclusion::hidden(c.box)) continue;
		const u32 want = x * x + z * z > thin * thin ? FarBlades : Blades;
		if (count && (first + count != c.first || want != blades)) flush();
		if (!count) first = c.first;
		blades = want;
		count += c.count;
	}
	flush();
}

void ground(const CDetailManager& grass)
{
	if (!distance || RImplementation.o.dx10_msaa) return;
	const Field* found = find(grass);
	if (!found || !found->colours || !createGround()) return;
	GammaFrameLog::mark("far grass land");
	auto* x = HW.pContext;
	CRenderTarget& target = *RImplementation.Target;
	const float wide = float(grass.dtH.size_x), deep = float(grass.dtH.size_z);
	Fvector4 v[6];
	v[0].set(Device.vCameraRight.x, Device.vCameraRight.y, Device.vCameraRight.z, 1 / Device.mProject._11);
	v[1].set(Device.vCameraTop.x, Device.vCameraTop.y, Device.vCameraTop.z, 1 / Device.mProject._22);
	v[2].set(Device.vCameraDirection.x, Device.vCameraDirection.y, Device.vCameraDirection.z, 0);
	v[3].set(Device.vCameraPosition.x, Device.vCameraPosition.y, Device.vCameraPosition.z, 0);
	v[4].set(1 / (dm_slot_size * wide), 1 / (dm_slot_size * deep), (grass.dtH.offs_x + .5f) / wide, (grass.dtH.offs_z + .5f) / deep);
	v[5].set(dm_fade * .35f, dm_fade * .85f, 1.f / Device.dwWidth, 1.f / Device.dwHeight);
	D3D11_MAPPED_SUBRESOURCE map;
	if (FAILED(x->Map(painting.constants, 0, D3D11_MAP_WRITE_DISCARD, 0, &map))) return;
	CopyMemory(map.pData, v, sizeof(v));
	x->Unmap(painting.constants, 0);
	target.u_setrt(target.rt_Color, nullptr, nullptr, nullptr);
	GammaKeepState keep;
	ID3D11ShaderResourceView* views[] = {target.rt_Position->pTexture->get_SRView(), found->colours};
	x->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
	x->VSSetShader(painting.vs, nullptr, 0);
	x->PSSetShader(painting.ps, nullptr, 0);
	x->PSSetConstantBuffers(0, 1, &painting.constants);
	x->PSSetShaderResources(0, 2, views);
	x->PSSetSamplers(0, 1, &painting.sampler);
	x->OMSetBlendState(painting.blend, nullptr, ~0u);
	x->OMSetDepthStencilState(painting.depth, 0);
	x->RSSetState(painting.raster);
	x->Draw(3, 0);
}

void close()
{
	for (auto& j : jobs) fields[j.first] = j.second.get();
	jobs.clear();
	for (auto& f : fields)
	{
		_RELEASE(f.second.view);
		_RELEASE(f.second.colours);
		_RELEASE(f.second.buffer);
	}
	fields.clear();
	_RELEASE(painting.vs);
	_RELEASE(painting.ps);
	_RELEASE(painting.constants);
	_RELEASE(painting.blend);
	_RELEASE(painting.depth);
	_RELEASE(painting.raster);
	_RELEASE(painting.sampler);
	painting = Ground();
	geometry = nullptr;
	_RELEASE(vertices);
	_RELEASE(indices);
	vs = nullptr;
	ps = nullptr;
	constants = nullptr;
	base = eye = range = nullptr;
	made = nullptr;
}
}
