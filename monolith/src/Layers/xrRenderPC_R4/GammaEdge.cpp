#include "stdafx.h"
#pragma hdrstop
#include "GammaEdge.h"
#include "GammaTrees.h"
#include "GammaOcclusion.h"
#include "GammaFrameLog.h"
#include "../xrRender/ResourceManager.h"
#include "../xrRender/dxRenderDeviceRender.h"
#include "../xrRenderDX10/dx10BufferUtils.h"
#include "../../xrCore/GammaWorld.h"
#include <string>
#include <vector>

namespace GammaEdge
{
int enabled = 1;

namespace
{
constexpr u32 FirstSlot = 104, Cells = 8; // cells of a patch along its side

// As tools/world-edge.mjs writes it.
struct Head
{
	char name[4];
	u32 version, step, patch, wide, deep, looks, patches, trees;
	float x, z;
	u32 spare;
};
struct Patch
{
	float x, z, low, high;
	u32 first, count;
};
Head head;
std::vector<Patch> patches;
ID3DBuffer* buffers[3] = {}; // looks, heights, trees
ID3DShaderResourceView* views[3] = {};

ID3DVertexBuffer* vertices = nullptr;
ID3DIndexBuffer* indices = nullptr;
ref_geom geometry;
ref_shader shader;

struct Way
{
	ref_vs vs;
	ref_ps ps;
	ref_ctable constants;
	ref_constant base, eye, grid;
} ground, wood;
bool tried = false, ready = false;

const char* Lines = R"(
#include "common.h"
#include "screenspace_mvectors.h"
struct Look { float4 low, top, size; };
struct Tree { float3 place; uint kind; };
StructuredBuffer<Look> gamma_looks : register(t104);
StructuredBuffer<uint> gamma_heights : register(t105);
StructuredBuffer<Tree> gamma_places : register(t106);
uniform float4 gamma_base; // first tree, or corner of the patch: cell x, cell z
uniform float4 gamma_eye;
uniform float4 gamma_grid; // x, z, step, points in a row
struct vf
{
	float3 Pe : TEXCOORD0;
	float2 tc0 : TEXCOORD1;
	float2 tc1 : TEXCOORD2;
	float4 af : COLOR1;
	float4 vel_curr : VEL_CURRENT;
	float4 vel_prev : VEL_PREVIOUS;
	float4 hpos : SV_Position;
};
vf finish(float4 P)
{
	vf o = (vf)0;
	o.hpos = mul(m_VP, P);
	o.Pe = mul(m_V, P);
	o.vel_curr = o.hpos;
	o.vel_prev = mul(m_vp_prev, P);
	o.hpos.xy = ssfx_taa_jitter(o.hpos);
	return o;
}
#ifdef GAMMA_WOOD
vf main(v_detail v, uint id : SV_InstanceID)
{
	Tree t = gamma_places[uint(gamma_base.x + 0.5f) + id];
	Look l = gamma_looks[t.kind & 255];
	float2 c = v.pos.xz / 8.0f, away = t.place.xz - gamma_eye.xz;
	float size = (t.kind >> 8 & 255) * 0.01f, far = max(length(away), 1.0f);
	float2 side = float2(away.y, -away.x) / far;
	if (t.kind >> 16 & 1) c.x = 1 - c.x;
	float4 P = float4(t.place, 1);
	P.xz += side * (v.pos.x / 8.0f - 0.5f) * l.size.x * size;
	P.y += c.y * l.size.y * size;
	vf o = finish(P);
	o.tc0 = lerp(lerp(l.low.xy, l.low.zw, c.x), lerp(l.top.xy, l.top.zw, c.x), c.y);
	o.tc1 = float2((t.kind >> 24) / 255.0f, (t.kind >> 16 & 255) / 255.0f);
	o.af = float4(l.size.z * lerp(0.35f, 1.0f, c.y), 0, 1, 0);
	return o;
}
#else
float raised(int2 at) { return (gamma_heights[at.y * int(gamma_grid.w + 0.5f) + at.x] & 65535) / 64.0f - 200; }
vf main(v_detail v)
{
	int2 at = int2(gamma_base.xy + v.pos.xz + 0.5f), most = int2(gamma_grid.w - 1.5f, 1 << 30);
	uint d = gamma_heights[at.y * int(gamma_grid.w + 0.5f) + at.x];
	float4 P = float4(gamma_grid.x + at.x * gamma_grid.z, raised(at), gamma_grid.y + at.y * gamma_grid.z, 1);
	float h = P.y, a = raised(min(at + int2(1, 0), most)), b = raised(at + int2(0, 1));
	if (a < -199) a = h; // the land itself
	if (b < -199) b = h;
	vf o = finish(P);
	o.tc0 = P.xz;
	o.tc1 = float2((d >> 24) / 255.0f, 0);
	o.af = float4(mul((float3x3)m_V, normalize(float3(h - a, gamma_grid.z, h - b))), (d >> 16 & 255) / 255.0f);
	return o;
}
#endif
)";

// The ground has no picture of its own: grass between the woods, dark litter and crowns under them.
const char* Paint = R"(
float gammaHash(float2 p) { p = frac(p * float2(.1031, .1030)); p += dot(p, p.yx + 33.33); return frac((p.x + p.y) * p.x); }
float gammaSpots(float2 p)
{
	float2 i = floor(p), f = p - i;
	f = f * f * (3 - 2 * f);
	return lerp(lerp(gammaHash(i), gammaHash(i + float2(1, 0)), f.x), lerp(gammaHash(i + float2(0, 1)), gammaHash(i + 1), f.x), f.y);
}
void gammaGround(inout float4 D, inout float4 H, float2 at, float red, float4 n, float3 eye)
{
	float far = length(eye), fine = saturate(1 - far / 260), rough = saturate(1 - far / 1800);
	float s = lerp(.5, gammaSpots(at * 1.7), fine) * .3 + lerp(.5, gammaSpots(at * .23), rough) * .35 + gammaSpots(at * .031) * .35;
	float3 grass = lerp(float3(.120, .134, .078), float3(.180, .186, .112), s);
	float3 litter = lerp(float3(.050, .062, .032), float3(.094, .108, .056), s);
	grass = lerp(grass, grass.rrb * float3(1.15, .82, .75), red);
	litter = lerp(litter, litter.ggb * float3(1.35, .85, .7), red);
	D = float4(lerp(grass, litter, smoothstep(.15, .7, n.w + (s - .5) * .5)), 1);
	H = float4(normalize(n.xyz), .55);
}
)";

ID3DBuffer* create(const void* from, u32 count, u32 size, ID3DShaderResourceView*& view)
{
	D3D11_BUFFER_DESC desc = {count * size, D3D11_USAGE_IMMUTABLE, D3D11_BIND_SHADER_RESOURCE, 0, D3D11_RESOURCE_MISC_BUFFER_STRUCTURED, size};
	D3D11_SUBRESOURCE_DATA data = {from};
	ID3DBuffer* buffer = nullptr;
	if (FAILED(HW.pDevice->CreateBuffer(&desc, &data, &buffer))) return nullptr;
	if (FAILED(HW.pDevice->CreateShaderResourceView(buffer, nullptr, &view))) _RELEASE(buffer);
	return buffer;
}

bool load()
{
	string_path name;
	if (!GammaWorld::active() || !FS.exist(name, "$level$", "world.edge")) return false;
	IReader* file = FS.r_open(name);
	if (!file) return false;
	bool good = file->length() > sizeof(Head);
	if (good) file->r(&head, sizeof(Head));
	good = good && !strncmp(head.name, "GEDG", 4) && head.version == 1 && head.patch == head.step * Cells && head.looks && head.patches && head.trees &&
		file->elapsed() == intptr_t(size_t(head.looks) * 48 + size_t(head.patches) * sizeof(Patch) + size_t(head.wide) * head.deep * 4 + size_t(head.trees) * 16);
	if (good)
	{
		const u8* at = (const u8*)file->pointer();
		buffers[0] = create(at, head.looks, 48, views[0]);
		at += size_t(head.looks) * 48;
		patches.resize(head.patches);
		CopyMemory(patches.data(), at, head.patches * sizeof(Patch));
		at += size_t(head.patches) * sizeof(Patch);
		buffers[1] = create(at, head.wide * head.deep, 4, views[1]);
		at += size_t(head.wide) * head.deep * 4;
		buffers[2] = create(at, head.trees, 16, views[2]);
		good = buffers[0] && buffers[1] && buffers[2];
		Msg("* GRE edge: %u patches, %u trees", head.patches, head.trees);
	}
	else Msg("! GRE edge: %s does not fit", name);
	FS.r_close(file);
	return good;
}

bool compile(Way& way, LPCSTR name, bool trees, const std::string& paint, R_constant_table* pass)
{
	std::string text = trees ? "#define GAMMA_WOOD\n" : "";
	text += Lines;
	string_path key;
	const auto build = [&](auto* object, auto& keep, LPCSTR end, LPCSTR target, const std::string& source)
	{
		object->set_name(strconcat(sizeof(key), key, name, end));
		keep = object;
		void* to = object;
		return SUCCEEDED(::Render->shader_compile(key, (DWORD const*)source.c_str(), UINT(source.size()), "main", target, D3D10_SHADER_PACK_MATRIX_ROW_MAJOR, to));
	};
	if (!build(xr_new<SVS>(), way.vs, ".vs", "vs_2_0", text) || !way.vs->vs || !build(xr_new<SPS>(), way.ps, ".ps", "ps_2_0", paint) || !way.ps->ps) return false;
	R_constant_table table;
	table.merge(&way.ps->constants);
	table.merge(&way.vs->constants);
	if (!GammaTrees::adopt(name, table, pass)) return false;
	way.constants = DEV->_CreateConstantTable(table);
	way.base = way.constants->get("gamma_base");
	way.eye = way.constants->get("gamma_eye");
	way.grid = way.constants->get("gamma_grid");
	return true;
}

bool create()
{
	if (tried) return ready;
	tried = true;
	if (!load()) return false;
	shader.create("details\\lod", "l01_escape\\level_lods");
	ShaderElement* element = shader ? &*shader->E[SE_R1_LMODELS] : nullptr;
	string_path file;
	strconcat(sizeof(file), file, ::Render->getShaderPath(), "lod.ps");
	FS.update_path(file, "$game_shaders$", file);
	IReader* reader = FS.r_open(file);
	if (!element || !reader) return false;
	std::string text((const char*)reader->pointer(), reader->length());
	FS.r_close(reader);
	const std::string take = "sample_Textures(D, H, I.tc1, I.tc0, I.af, float2(0,0));";
	const size_t at = text.find(take), body = text.find("void sample_Textures");
	if (at == std::string::npos || body == std::string::npos)
	{
		Msg("~ GRE edge: the shader of flat trees is unknown, there will be no hills behind the map");
		return false;
	}
	std::string land = text, trees = text;
	land.replace(at, take.size(), "gammaGround(D, H, I.tc0, I.tc1.x, I.af, I.position);");
	land.insert(body, Paint);
	trees.replace(at, take.size(), "D = s_base.Sample(smp_base, I.tc0); H = s_hemi.Sample(smp_linear, I.tc0); H.xyz = H.xyz * 2 - 1; H.w *= I.af.x * 2;"
		" D.xyz *= lerp(.8, 1.1, I.tc1.y); D.xyz = lerp(D.xyz, D.ggb * float3(1.5, .85, .6), I.tc1.x * .8);");
	R_constant_table* pass = &*element->passes[0]->constants;
	if (!compile(ground, "gamma_edge_land1", false, land, pass) || !compile(wood, "gamma_edge_wood1", true, trees, pass)) return false;

	struct Vertex
	{
		float x, y, z;
		short u, v, t, mid;
	};
	static D3DVERTEXELEMENT9 decl[] =
	{
		{0, 0, D3DDECLTYPE_FLOAT3, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_POSITION, 0},
		{0, 12, D3DDECLTYPE_SHORT4, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_TEXCOORD, 0},
		D3DDECL_END()
	};
	std::vector<Vertex> v;
	std::vector<u16> n;
	constexpr u16 Row = Cells + 1, Last = Row * Row - 1;
	for (u32 z = 0; z <= Cells; ++z)
		for (u32 x = 0; x <= Cells; ++x) v.push_back({float(x), 0, float(z), 0, 0, 0, 0});
	// a tree first, then the patch
	for (u16 i : {u16(0), u16(Last - Cells), u16(Cells), u16(Cells), u16(Last - Cells), Last}) n.push_back(i);
	for (u32 z = 0; z < Cells; ++z)
		for (u32 x = 0; x < Cells; ++x)
		{
			const u16 a = u16(z * Row + x), b = u16(a + 1), c = u16(a + Row), d = u16(c + 1);
			for (u16 i : {a, c, b, b, c, d}) n.push_back(i);
		}
	R_CHK(dx10BufferUtils::CreateVertexBuffer(&vertices, v.data(), UINT(v.size() * sizeof(Vertex))));
	R_CHK(dx10BufferUtils::CreateIndexBuffer(&indices, n.data(), UINT(n.size() * 2)));
	geometry.create(decl, vertices, indices);
	return ready = true;
}

void use(Way& way)
{
	RCache.set_VS(way.vs);
	RCache.set_PS(way.ps);
	RCache.set_Constants(way.constants);
	RCache.set_Geometry(geometry);
	const Fvector& eye = Device.vCameraPosition;
	if (way.eye) RCache.set_c(&*way.eye, eye.x, eye.y, eye.z, 0.f);
	if (way.grid) RCache.set_c(&*way.grid, head.x, head.z, float(head.step), float(head.wide));
	HW.pContext->VSSetShaderResources(FirstSlot, 3, views);
}

struct Seen
{
	const Patch* patch;
	float away;
};
std::vector<Seen> seen;
}

void draw()
{
	if (!enabled || !GammaWorld::active() || RImplementation.o.dx10_msaa || !create()) return;
	CFrustum view;
	view.CreateFromMatrix(Device.mFullTransform, FRUSTUM_P_LRTB + FRUSTUM_P_FAR);
	const Fvector& eye = Device.vCameraPosition;
	const float last = g_pGamePersistent->Environment().CurrentEnv->far_plane, side = float(head.patch);
	seen.clear();
	for (const Patch& p : patches)
	{
		const float x = _max(0.f, _max(p.x - eye.x, eye.x - p.x - side)), z = _max(0.f, _max(p.z - eye.z, eye.z - p.z - side));
		const float away = _sqrt(x * x + z * z);
		if (away > last) continue;
		Fbox box;
		box.min.set(p.x - 6, p.low - 2, p.z - 6);
		box.max.set(p.x + side + 6, p.high, p.z + side + 6);
		u32 mask = view.getMask();
		if (view.testAABB(box.data(), mask) == fcvNone || GammaOcclusion::hidden(box)) continue;
		seen.push_back({&p, away});
	}
	if (seen.empty()) return;
	GammaFrameLog::mark("scene edge");
	std::sort(seen.begin(), seen.end(), [](const Seen& a, const Seen& b) { return a.away < b.away; });

	RCache.set_xform_world(Fidentity);
	RCache.set_Element(shader->E[SE_R1_LMODELS]);
	RCache.set_CullMode(CULL_NONE);
	use(wood);
	for (const Seen& s : seen)
	{
		if (!s.patch->count) continue;
		RCache.set_c(&*wood.base, float(s.patch->first), 0.f, 0.f, 0.f);
		RCache.RenderInstanced(0, (Cells + 1) * (Cells + 1), 0, 2, s.patch->count);
	}
	use(ground);
	for (const Seen& s : seen)
	{
		RCache.set_c(&*ground.base, (s.patch->x - head.x) / head.step, (s.patch->z - head.z) / head.step, 0.f, 0.f);
		RCache.RenderInstanced(0, (Cells + 1) * (Cells + 1), 6, Cells * Cells * 2, 1);
	}
	RCache.set_CullMode(CULL_CCW);
}

void close()
{
	for (u32 i = 0; i < 3; ++i)
	{
		_RELEASE(views[i]);
		_RELEASE(buffers[i]);
	}
	patches.clear();
	seen.clear();
	geometry = nullptr;
	_RELEASE(vertices);
	_RELEASE(indices);
	ground = Way();
	wood = Way();
	shader = nullptr;
	tried = ready = false;
}
}
