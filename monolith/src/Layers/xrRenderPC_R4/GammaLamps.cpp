#include "stdafx.h"
#pragma hdrstop
#include "GammaCompile.h"
#include "GammaLamps.h"
#include "GammaFrameLog.h"
#include "GammaKeepState.h"
#include "../xrRender/light.h"
#include "../xrRender/ParticleEffect.h"
#include "../xrRender/ParticleGroup.h"
#include "../../Include/xrRender/Kinematics.h"
#include "../../xrEngine/fmesh.h"
#include <d3dcompiler.h>
#include <unordered_map>
#include <vector>

bool check_grass_shadow(light* L, CFrustum VB);

namespace GammaLamps
{
int enabled = 1;

namespace
{
constexpr u32 Cell = 256, MaxCells = 32;
constexpr u32 Steady = 4; // frames a lamp stands still before its map is worth keeping
constexpr u32 Rest = 20; // the same for things around it
constexpr u32 Refresh = 90; // frames between redraws: the world is loaded in parts and small things depend on distance
constexpr float Near = 15.f; // torches closer than this get a new map every frame
constexpr float Wider = .2f; // radians added to the cone of a torch, so that its map serves several frames
constexpr float Sway = 60.f; // further away the branches in the shadow of a lamp move by less than a point of its map

struct Thing
{
	u64 pose = 0;
	u32 since = 0, seen = 0;
};

struct Lamp
{
	Fvector position, direction, right;
	float cone = 0, nearest = 0;
	u32 type = 0, seen = 0, since = 0;

	bool placed = false, ready = false, empty = false, sway = false;
	bool walks = false; // the map belongs to a torch on the move
	u32 at = 0, x = 0, y = 0, cells = 0; // page and place on it
	u32 drawn = 0;
	float range = 0; // the map reaches a little further than the lamp, fire flickers
	u64 rest = 0; // what lies around
	Fmatrix view, project, combine;
	xr_vector<dxRender_Visual*> trees;
	xr_vector<IRenderable*> moving; // of this frame
};

std::unordered_map<const light*, Lamp> lamps;
std::unordered_map<const void*, Thing> things;
u32 rows[Pages][MaxCells]; // taken cells
xr_vector<ISpatial*> around;
xr_vector<IRenderable*> resting;
struct { u32 kept, moving, usual, redrawn, walking; } count;

struct
{
	ID3D11VertexShader* vs = nullptr;
	ID3D11PixelShader *copy = nullptr, *wipe = nullptr;
	ID3D11Buffer* constants = nullptr;
	ID3D11DepthStencilState* depth = nullptr;
	ID3D11RasterizerState* raster = nullptr;
	bool tried = false, ready = false;
} gpu;

const char Source[] = R"(
Texture2D<float> kept : register(t0);
cbuffer c : register(b0) { int4 shift; }
float4 fullVS(uint i : SV_VertexID) : SV_Position { return float4(i == 1 ? 3 : -1, i == 2 ? 3 : -1, .5, 1); }
float copyPS(float4 p : SV_Position) : SV_Depth { return kept.Load(int3(int2(p.xy) + shift.xy, 0)); }
float wipePS(float4 p : SV_Position) : SV_Depth { return 1; }
)";

bool create()
{
	if (gpu.tried) return gpu.ready;
	gpu.tried = true;
	auto* d = HW.pDevice;
	auto build = [](const char* entry, const char* target)
	{
		ID3DBlob *code = nullptr, *errors = nullptr;
		if (FAILED(GammaCompile(Source, sizeof(Source) - 1, "GammaLamps", nullptr, nullptr, entry, target, D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code, &errors)))
			Msg("! GRE lamps: %s", errors ? (LPCSTR)errors->GetBufferPointer() : "not compiled");
		_RELEASE(errors);
		return code;
	};
	ID3DBlob* code[] = {build("fullVS", "vs_5_0"), build("copyPS", "ps_5_0"), build("wipePS", "ps_5_0")};
	bool ok = code[0] && code[1] && code[2] &&
		SUCCEEDED(d->CreateVertexShader(code[0]->GetBufferPointer(), code[0]->GetBufferSize(), nullptr, &gpu.vs)) &&
		SUCCEEDED(d->CreatePixelShader(code[1]->GetBufferPointer(), code[1]->GetBufferSize(), nullptr, &gpu.copy)) &&
		SUCCEEDED(d->CreatePixelShader(code[2]->GetBufferPointer(), code[2]->GetBufferSize(), nullptr, &gpu.wipe));
	for (auto& b : code) _RELEASE(b);
	D3D11_BUFFER_DESC b = {16, D3D11_USAGE_DEFAULT, D3D11_BIND_CONSTANT_BUFFER, 0, 0, 0};
	ok = ok && SUCCEEDED(d->CreateBuffer(&b, nullptr, &gpu.constants));
	D3D11_DEPTH_STENCIL_DESC depth = {};
	depth.DepthEnable = TRUE;
	depth.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL;
	depth.DepthFunc = D3D11_COMPARISON_ALWAYS;
	ok = ok && SUCCEEDED(d->CreateDepthStencilState(&depth, &gpu.depth));
	D3D11_RASTERIZER_DESC raster = {};
	raster.FillMode = D3D11_FILL_SOLID;
	raster.CullMode = D3D11_CULL_NONE;
	raster.DepthClipEnable = TRUE;
	ok = ok && SUCCEEDED(d->CreateRasterizerState(&raster, &gpu.raster));
	Msg("* GRE lamps: %s", ok ? "ready" : "refused by the video card");
	return gpu.ready = ok;
}

// Fills the place of a lamp in the bound map: with the kept depth or with nothing.
void fill(ID3D11ShaderResourceView* from, int dx, int dy)
{
	auto* x = HW.pContext;
	const int shift[4] = {dx, dy, 0, 0};
	x->UpdateSubresource(gpu.constants, 0, nullptr, shift, 0, 0);
	GammaKeepState keep;
	x->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
	x->VSSetShader(gpu.vs, nullptr, 0);
	x->PSSetShader(from ? gpu.copy : gpu.wipe, nullptr, 0);
	x->PSSetConstantBuffers(0, 1, &gpu.constants);
	if (from) x->PSSetShaderResources(0, 1, &from);
	x->OMSetDepthStencilState(gpu.depth, 0);
	x->RSSetState(gpu.raster);
	x->Draw(3, 0);
}

u32 side() { return _min(RImplementation.o.smapsize / Cell, MaxCells); }

void leave(Lamp& l)
{
	if (l.placed) for (u32 y = 0; y < l.cells; ++y) rows[l.at][l.y + y] &= ~(((l.cells < 32 ? 1u << l.cells : 0u) - 1) << l.x);
	l.placed = l.ready = false;
}

bool find(Lamp& l, u32 cells)
{
	const u32 n = side(), line = (cells < 32 ? 1u << cells : 0u) - 1;
	for (u32 p = 0; p < Pages; ++p)
		for (u32 y = 0; y + cells <= n; ++y)
			for (u32 x = 0; x + cells <= n; ++x)
			{
				bool is_free = true;
				for (u32 k = 0; k < cells && is_free; ++k) is_free = !(rows[p][y + k] & line << x);
				if (!is_free) continue;
				for (u32 k = 0; k < cells; ++k) rows[p][y + k] |= line << x;
				l.at = p;
				l.x = x;
				l.y = y;
				l.cells = cells;
				return l.placed = true;
			}
	return false;
}

bool place(Lamp& l, u32 cells)
{
	leave(l);
	while (!find(l, cells))
	{
		// The lamp unseen for the longest time gives its place away
		Lamp* oldest = nullptr;
		for (auto& i : lamps)
			if (i.second.placed && Device.dwFrame - i.second.seen > 2 && (!oldest || i.second.seen < oldest->seen)) oldest = &i.second;
		if (!oldest) return false;
		leave(*oldest);
	}
	return true;
}

u64 mix(u64 h, const void* data, u32 size)
{
	const u32* w = (const u32*)data;
	for (u32 i = 0; i < size / 4; ++i) h = (h ^ w[i]) * 1099511628211ull;
	return h;
}

bool casts(dxRender_Visual* v);

bool castsAny(const xr_vector<dxRender_Visual*>& list)
{
	for (dxRender_Visual* v : list) if (casts(v)) return true;
	return false;
}

// Flames and smoke cast nothing, only solid particles do.
bool casts(dxRender_Visual* v)
{
	if (!v) return false;
	if (v->Type == MT_PARTICLE_GROUP)
	{
		for (auto& i : ((PS::CParticleGroup*)v)->items)
			if (casts(i._effect) || castsAny(i._children_related) || castsAny(i._children_free)) return true;
		return false;
	}
	return v->Type != MT_PARTICLE_EFFECT || (v->shader && v->shader->E[SE_R2_SHADOW]._get());
}

// Whether the thing has kept its pose for a while; adds it to the sum when it has.
bool rests(IRenderable* r, dxRender_Visual* v, u64& sum)
{
	if (v->Type == MT_SKELETON_ANIM || v->Type == MT_PARTICLE_GROUP || v->Type == MT_PARTICLE_EFFECT) return false;
	Thing& t = things[r];
	if (t.seen != Device.dwFrame)
	{
		u64 h = mix(1469598103934665603ull, &v, sizeof(v));
		h = mix(h, &r->renderable.xform, sizeof(Fmatrix));
		if (IKinematics* k = v->dcast_PKinematics())
		{
			k->CalculateBones(TRUE);
			const u64 seen = k->LL_GetBonesVisible();
			h = mix(h, &seen, sizeof(seen));
			for (u16 b = 0, n = k->LL_BoneCount(); b < n; ++b) h = mix(h, &k->LL_GetTransform(b), sizeof(Fmatrix));
		}
		if (h != t.pose || Device.dwFrame - t.seen > 200)
		{
			t.pose = h;
			t.since = Device.dwFrame;
		}
		t.seen = Device.dwFrame;
	}
	if (Device.dwFrame - t.since < Rest) return false;
	sum += t.pose * 0x9E3779B97F4A7C15ull; // the order does not matter
	return true;
}

void look(Lamp& l, u64& sum)
{
	resting.clear();
	l.moving.clear();
	CFrustum view;
	view.CreateFromMatrix(l.combine, FRUSTUM_P_ALL & (~FRUSTUM_P_NEAR));
	// The six sides of a lamp share one search
	static Fvector where = {0, 0, 0};
	static float reach = 0;
	static u32 when = 0;
	if (when != Device.dwFrame || reach != l.range || !where.similar(l.position, EPS_S))
	{
		g_SpatialSpace->q_sphere(around, 0, STYPE_RENDERABLE, l.position, l.range);
		where = l.position;
		reach = l.range;
		when = Device.dwFrame;
	}
	for (ISpatial* s : around)
	{
		if (!s->spatial.sector || !view.testSphere_dirty(s->spatial.sphere.P, s->spatial.sphere.R)) continue;
		IRenderable* r = s->dcast_Renderable();
		if (!r) continue;
		dxRender_Visual* v = (dxRender_Visual*)r->renderable.visual;
		if (v && !casts(v)) continue;
		(v && rests(r, v, sum) ? resting : l.moving).push_back(r);
	}
}

void put(const xr_vector<IRenderable*>& list)
{
	RImplementation.set_Object(0);
	for (IRenderable* r : list) r->renderable_Render();
}

bool collected()
{
	return RImplementation.mapNormalPasses[0][0].size() || RImplementation.mapMatrixPasses[0][0].size();
}

void matrices(const Lamp& l)
{
	RCache.set_xform_world(Fidentity);
	RCache.set_xform_view(l.view);
	RCache.set_xform_project(l.project);
}

void show(light& L, const Lamp& l)
{
	L.X.S.view = l.view;
	L.X.S.project = l.project;
	L.X.S.combine = l.combine;
	L.X.S.size = l.cells * Cell;
	L.X.S.posX = l.x * Cell;
	L.X.S.posY = l.y * Cell;
	L.X.S.transluent = FALSE;
}

void draw(light& L, Lamp& l)
{
	CRender& R = RImplementation;
	CRenderTarget& target = *R.Target;
	GammaFrameLog::mark("lamp kept");
	++count.redrawn;
	R.phase = CRender::PHASE_SMAP;
	R.r_pmask(true, false);
	l.trees.clear();
	R.val_trees = l.sway ? &l.trees : nullptr;
	R.r_dsgraph_render_subspace(L.spatial.sector, l.combine, l.position, l.walks);
	R.val_trees = nullptr;
	put(resting);
	l.empty = !collected();
	if (!l.empty)
	{
		target.give(target.rt_smap_depth, target.rt_smap_lamps[l.at]);
		target.phase_smap_spot(&L);
		fill(nullptr, 0, 0);
		matrices(l);
		R.r_dsgraph_render_graph(0);
		target.give(target.rt_smap_depth, target.rt_smap_lamps[l.at]);
	}
	l.drawn = Device.dwFrame;
	l.ready = true;
}

// Whether the map of a torch still holds all its light.
bool holds(const light& L, const Lamp& l)
{
	Fmatrix from;
	from.invert(L.beam_view);
	const float side = L.range / L.beam_project._11;
	for (int i = 0; i < 4; ++i)
	{
		Fvector p;
		p.mad(from.c, from.k, L.range);
		p.mad(from.i, i & 1 ? side : -side);
		p.mad(from.j, i & 2 ? side : -side);
		Fvector4 far_;
		l.combine.transform(far_, p);
		if (far_.w <= 0 || _abs(far_.x) > far_.w || _abs(far_.y) > far_.w || far_.z > far_.w) return false;
	}
	return true;
}

// A torch in the hands of someone far away or a flying ball of light: its shadows may be a few frames old, the light itself never is.
bool walk(light& L, Lamp& l)
{
	const float away = Device.vCameraPosition.distance_to(L.position);
	if (away < Near) return false;
	const u32 want = _min((L.X.S.size + Cell - 1) / Cell, side());
	if (!l.walks) leave(l);
	l.walks = true;
	if ((!l.placed || want > l.cells || want + 2 < l.cells) && !place(l, want)) return false;
	const u32 lasts = away < 30.f ? 2 : away < 60.f ? 3 : away < 150.f ? 5 : 8;
	const bool turn = (Device.dwFrame + L.omnipart_num + u32(size_t(&L) >> 5)) % lasts == 0; // not all in one frame
	if (l.ready && !turn && Device.dwFrame - l.drawn < lasts && holds(L, l))
	{
		show(L, l);
		++count.walking;
		return true;
	}
	const float cone = L.cone, range = L.range;
	const Fmatrix view = L.beam_view, project = L.beam_project;
	L.cone = _min(cone + Wider, PI * .9f);
	l.range = L.range = range * 1.1f;
	RImplementation.LR.compute_xf_spot(&L);
	L.cone = cone;
	L.range = range;
	L.beam_view = view;
	L.beam_project = project;
	l.view = L.X.S.view;
	l.project = L.X.S.project;
	l.combine = L.X.S.combine;
	l.sway = false;
	show(L, l);
	resting.clear();
	draw(L, l);
	return true;
}

void forget()
{
	static u32 last = 0;
	if (Device.dwFrame - last < 600) return;
	last = Device.dwFrame;
	for (auto i = lamps.begin(); i != lamps.end();)
		if (last - i->second.seen > 600)
		{
			leave(i->second);
			i = lamps.erase(i);
		}
		else ++i;
	for (auto i = things.begin(); i != things.end();) if (last - i->second.seen > 600) i = things.erase(i); else ++i;
}
}

Way pick(light& L)
{
	const auto usual = [] { ++count.usual; return Usual; };
	if (!enabled || L.flags.bHudMode || L.sss_is_playerlight || !L.spatial.sector || !RImplementation.o.HW_smap || RImplementation.o.Tshadows || !create()) return usual();
	if (RImplementation.Details && check_grass_shadow(&L, RImplementation.ViewBase)) return usual();
	forget();
	const u32 now = Device.dwFrame;
	Lamp& l = lamps[&L];
	if (!l.since || !l.position.similar(L.position, .001f) || !l.direction.similar(L.direction, .001f) || !l.right.similar(L.right, .001f) ||
		l.cone != L.cone || l.nearest != L.virtual_size || l.type != L.flags.type)
	{
		if (!l.walks) leave(l);
		l.position = L.position;
		l.direction = L.direction;
		l.right = L.right;
		l.cone = L.cone;
		l.nearest = L.virtual_size;
		l.type = L.flags.type;
		l.since = now;
	}
	l.seen = now;
	if (now - l.since < Steady) return walk(L, l) ? Kept : usual();
	if (l.walks)
	{
		leave(l);
		l.walks = false;
	}

	const u32 want = _min((L.X.S.size + Cell - 1) / Cell, side());
	if (!l.placed || want > l.cells || want + 2 < l.cells) if (!place(l, want)) return usual();
	if (!l.ready || L.range > l.range || L.range < l.range * .6f)
	{
		const Fmatrix view = L.beam_view, project = L.beam_project;
		const float range = L.range;
		const u32 size = L.X.S.size;
		l.range = L.range = range * 1.1f;
		RImplementation.LR.compute_xf_spot(&L);
		L.range = range;
		l.view = L.X.S.view;
		l.project = L.X.S.project;
		l.combine = L.X.S.combine;
		L.X.S.size = size;
		L.beam_view = view;
		L.beam_project = project;
		l.ready = false;
	}
	u64 sum = 0;
	look(l, sum);
	const bool sway = L.vis.distance < (l.sway ? Sway + 5 : Sway);
	show(L, l);
	if (!l.ready || sum != l.rest || sway != l.sway || now - l.drawn > Refresh + (u32(size_t(&L) >> 5) & 31))
	{
		l.rest = sum;
		l.sway = sway;
		draw(L, l);
	}
	if (l.moving.empty() && l.trees.empty())
	{
		++count.kept;
		return Kept;
	}
	++count.moving;
	return Moving;
}

int page(const light& L)
{
	const Lamp& l = lamps[&L];
	return l.empty ? -1 : int(l.at);
}

bool drawMoving(light& L)
{
	CRender& R = RImplementation;
	Lamp& l = lamps[&L];
	++R.marker;
	for (dxRender_Visual* tree : l.trees) R.r_dsgraph_insert_static(tree);
	put(l.moving);
	const bool any = collected();
	if (!any && l.empty) return false;
	CRenderTarget& target = *R.Target;
	target.phase_smap_spot(&L);
	if (!l.empty) fill(target.rt_smap_lamps[l.at]->pTexture->get_SRView(), int(l.x * Cell) - int(L.X.S.posX), int(l.y * Cell) - int(L.X.S.posY));
	if (any)
	{
		matrices(l);
		R.r_dsgraph_render_graph(0);
	}
	return true;
}

void clear()
{
	lamps.clear();
	things.clear();
	ZeroMemory(rows, sizeof(rows));
}

void close()
{
	clear();
	_RELEASE(gpu.vs);
	_RELEASE(gpu.copy);
	_RELEASE(gpu.wipe);
	_RELEASE(gpu.constants);
	_RELEASE(gpu.depth);
	_RELEASE(gpu.raster);
	gpu.tried = gpu.ready = false;
}

void report()
{
	static u32 told = 0, frames = 0;
	++frames;
	if (!GammaFrameLog::period || Device.dwTimeGlobal - told < u32(GammaFrameLog::period) * 1000) return;
	told = Device.dwTimeGlobal;
	const float n = float(frames);
	Msg("GRE lamps: maps a frame: %.1f kept, %.1f with something moving, %.1f usual, %.1f of torches reused, %.2f redrawn", count.kept / n, count.moving / n, count.usual / n, count.walking / n, count.redrawn / n);
	ZeroMemory(&count, sizeof(count));
	frames = 0;
}
}
