#include "stdafx.h"
#pragma hdrstop
#include "GammaCompile.h"
#include "GammaStageDraw.h"
#include "GammaStageShader.h"
#include "GammaTextures.h"
#include "GammaKeepState.h"
#include "../../xrEngine/GammaStage.h"
#include "../xrRender/FHierrarhyVisual.h"
#include "../xrRender/SkeletonCustom.h"
#include "../xrRender/dxRenderDeviceRender.h"
#include "../../Include/xrRender/Kinematics.h"
#include "../../Include/xrRender/KinematicsAnimated.h"
#include <d3dcompiler.h>
#include <vector>
#include <map>
#include <string>
#include <algorithm>

namespace GammaStageDraw
{
namespace
{
constexpr u32 Shadow = 2048;

struct Constants
{
	Fmatrix full, shadow, view;
	Fvector4 eye, right, up, front, sun, light, fog, look, frame, air, bits;
};
struct Target
{
	ID3D11Texture2D* texture = nullptr;
	ID3D11RenderTargetView* write = nullptr;
	ID3D11ShaderResourceView* read = nullptr;
};
struct Part
{
	ref_texture texture;
	u32 from, count;
	int base;
	bool cut, sway, ground, blood;
};
constexpr u32 Point = 32; // bytes of a point in the file
// Pictures of the ground beside its own: the mask of the location and what the mask chooses between
LPCSTR const Ground[] = {"terrain\\terrain_prypiat_mask", "detail\\detail_grnd_grass", "detail\\ground_asphalt_01", "detail\\detail_grnd_earth", "detail\\detail_grnd_plates", "detail\\detail_asfalt_det1", "detail\\detail_grnd_pebbles"};
ref_texture grounds[7];
struct Gpu
{
	ID3D11VertexShader *scene = nullptr, *sway = nullptr, *screen = nullptr;
	ID3D11PixelShader *solid = nullptr, *cut = nullptr, *cutShadow = nullptr, *light = nullptr, *last = nullptr, *still = nullptr, *doll = nullptr, *ground = nullptr, *blood = nullptr;
	ID3D11InputLayout* layout = nullptr;
	ID3D11Buffer* constants = nullptr;
	ID3D11SamplerState *close = nullptr, *wide = nullptr, *compare = nullptr;
	ID3D11BlendState* blend = nullptr;
	ID3D11DepthStencilState *test = nullptr, *none = nullptr;
	ID3D11RasterizerState *raster = nullptr, *rasterShadow = nullptr;
	bool tried = false, ready = false;
	Target place, colour, lit, kept;
	ID3D11Texture2D *depth = nullptr, *shadow = nullptr;
	ID3D11DepthStencilView *depthView = nullptr, *shadowView = nullptr;
	ID3D11ShaderResourceView* shadowRead = nullptr;
	u32 width = 0, height = 0;
	bool have = false; // a picture of the game is kept
} gpu;

ID3D11Buffer *vb = nullptr, *ib = nullptr;
std::vector<Part> parts;
shared_str loaded;
u32 lastTime = 0;
GammaStage* now = &gamma_stage; // the one that is drawn
float clock = 0;

ID3DBlob* compile(const char* entry, const char* target, bool cut = false, bool sway = false)
{
	const D3D_SHADER_MACRO macros[] = {{cut ? "CUT" : "WHOLE", "1"}, {sway ? "SWAY" : "STILL", "1"}, {nullptr, nullptr}};
	ID3DBlob *code = nullptr, *errors = nullptr;
	if (FAILED(GammaCompile(GammaStageShader, xr_strlen(GammaStageShader), "GammaStage", macros, nullptr, entry, target, D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code, &errors)))
	{
		Msg("! GRE stage: %s: %s", entry, errors ? (LPCSTR)errors->GetBufferPointer() : "not compiled");
		_RELEASE(code);
	}
	_RELEASE(errors);
	return code;
}

bool create()
{
	if (gpu.tried) return gpu.ready;
	gpu.tried = true;
	auto* d = HW.pDevice;
	bool ok = true;
	auto pixel = [&](const char* entry, ID3D11PixelShader*& s, bool cut = false)
	{
		ID3DBlob* b = compile(entry, "ps_5_0", cut);
		ok = b && SUCCEEDED(d->CreatePixelShader(b->GetBufferPointer(), b->GetBufferSize(), nullptr, &s)) && ok;
		_RELEASE(b);
	};
	pixel("scenePS", gpu.solid);
	pixel("scenePS", gpu.cut, true);
	pixel("groundPS", gpu.ground);
	pixel("bloodPS", gpu.blood);
	pixel("sceneShadowPS", gpu.cutShadow, true);
	pixel("lightPS", gpu.light);
	pixel("lastPS", gpu.last);
	pixel("dollPS", gpu.doll);
	pixel("stillPS", gpu.still);
	if (ID3DBlob* b = compile("sceneVS", "vs_5_0"))
	{
		const D3D11_INPUT_ELEMENT_DESC e[] = {
			{"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0},
			{"NORMAL", 0, DXGI_FORMAT_R8G8B8A8_SNORM, 0, 12, D3D11_INPUT_PER_VERTEX_DATA, 0},
			{"TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 16, D3D11_INPUT_PER_VERTEX_DATA, 0},
			{"ROOT", 0, DXGI_FORMAT_R16G16B16A16_SINT, 0, 24, D3D11_INPUT_PER_VERTEX_DATA, 0}};
		ok = SUCCEEDED(d->CreateVertexShader(b->GetBufferPointer(), b->GetBufferSize(), nullptr, &gpu.scene)) &&
			SUCCEEDED(d->CreateInputLayout(e, 4, b->GetBufferPointer(), b->GetBufferSize(), &gpu.layout)) && ok;
		_RELEASE(b);
	}
	else ok = false;
	if (ID3DBlob* b = compile("sceneVS", "vs_5_0", false, true))
	{
		ok = SUCCEEDED(d->CreateVertexShader(b->GetBufferPointer(), b->GetBufferSize(), nullptr, &gpu.sway)) && ok;
		_RELEASE(b);
	}
	else ok = false;
	if (ID3DBlob* b = compile("screenVS", "vs_5_0"))
	{
		ok = SUCCEEDED(d->CreateVertexShader(b->GetBufferPointer(), b->GetBufferSize(), nullptr, &gpu.screen)) && ok;
		_RELEASE(b);
	}
	else ok = false;
	D3D11_BUFFER_DESC b = {sizeof(Constants), D3D11_USAGE_DYNAMIC, D3D11_BIND_CONSTANT_BUFFER, D3D11_CPU_ACCESS_WRITE, 0, 0};
	ok = SUCCEEDED(d->CreateBuffer(&b, nullptr, &gpu.constants)) && ok;
	CD3D11_DEFAULT def;
	CD3D11_SAMPLER_DESC s(def);
	s.Filter = D3D11_FILTER_MIN_MAG_MIP_POINT;
	ok = SUCCEEDED(d->CreateSamplerState(&s, &gpu.close)) && ok;
	s.Filter = D3D11_FILTER_ANISOTROPIC;
	s.MaxAnisotropy = 8;
	s.AddressU = s.AddressV = D3D11_TEXTURE_ADDRESS_WRAP;
	ok = SUCCEEDED(d->CreateSamplerState(&s, &gpu.wide)) && ok;
	s = CD3D11_SAMPLER_DESC(def);
	s.Filter = D3D11_FILTER_COMPARISON_MIN_MAG_LINEAR_MIP_POINT;
	s.ComparisonFunc = D3D11_COMPARISON_LESS_EQUAL;
	ok = SUCCEEDED(d->CreateSamplerState(&s, &gpu.compare)) && ok;
	CD3D11_BLEND_DESC blend(def);
	ok = SUCCEEDED(d->CreateBlendState(&blend, &gpu.blend)) && ok;
	CD3D11_DEPTH_STENCIL_DESC z(def);
	z.DepthFunc = D3D11_COMPARISON_LESS_EQUAL;
	ok = SUCCEEDED(d->CreateDepthStencilState(&z, &gpu.test)) && ok;
	z.DepthEnable = FALSE;
	z.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
	ok = SUCCEEDED(d->CreateDepthStencilState(&z, &gpu.none)) && ok;
	CD3D11_RASTERIZER_DESC r(def);
	r.CullMode = D3D11_CULL_NONE;
	ok = SUCCEEDED(d->CreateRasterizerState(&r, &gpu.raster)) && ok;
	r.SlopeScaledDepthBias = 1.5f;
	r.DepthClipEnable = FALSE;
	ok = SUCCEEDED(d->CreateRasterizerState(&r, &gpu.rasterShadow)) && ok;
	return gpu.ready = ok;
}

void drop(Target& t)
{
	_RELEASE(t.write);
	_RELEASE(t.read);
	_RELEASE(t.texture);
}
bool target(Target& t, u32 w, u32 h, DXGI_FORMAT format)
{
	CD3D11_TEXTURE2D_DESC d(format, w, h, 1, 1, D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET);
	return SUCCEEDED(HW.pDevice->CreateTexture2D(&d, nullptr, &t.texture)) && SUCCEEDED(HW.pDevice->CreateRenderTargetView(t.texture, nullptr, &t.write)) &&
		SUCCEEDED(HW.pDevice->CreateShaderResourceView(t.texture, nullptr, &t.read));
}
void dropTargets()
{
	drop(gpu.place);
	drop(gpu.colour);
	drop(gpu.lit);
	_RELEASE(gpu.depthView);
	_RELEASE(gpu.depth);
	_RELEASE(gpu.shadowRead);
	_RELEASE(gpu.shadowView);
	_RELEASE(gpu.shadow);
	gpu.width = gpu.height = 0;
}
bool targets(u32 w, u32 h)
{
	if (gpu.width == w && gpu.height == h) return true;
	dropTargets();
	bool ok = target(gpu.place, w, h, DXGI_FORMAT_R16G16B16A16_FLOAT) && target(gpu.colour, w, h, DXGI_FORMAT_R8G8B8A8_UNORM) &&
		target(gpu.lit, w, h, DXGI_FORMAT_R16G16B16A16_FLOAT);
	CD3D11_TEXTURE2D_DESC z(DXGI_FORMAT_D24_UNORM_S8_UINT, w, h, 1, 1, D3D11_BIND_DEPTH_STENCIL);
	ok = ok && SUCCEEDED(HW.pDevice->CreateTexture2D(&z, nullptr, &gpu.depth)) && SUCCEEDED(HW.pDevice->CreateDepthStencilView(gpu.depth, nullptr, &gpu.depthView));
	CD3D11_TEXTURE2D_DESC s(DXGI_FORMAT_R32_TYPELESS, Shadow, Shadow, 1, 1, D3D11_BIND_DEPTH_STENCIL | D3D11_BIND_SHADER_RESOURCE);
	CD3D11_DEPTH_STENCIL_VIEW_DESC sv(D3D11_DSV_DIMENSION_TEXTURE2D, DXGI_FORMAT_D32_FLOAT);
	CD3D11_SHADER_RESOURCE_VIEW_DESC sr(D3D11_SRV_DIMENSION_TEXTURE2D, DXGI_FORMAT_R32_FLOAT);
	ok = ok && SUCCEEDED(HW.pDevice->CreateTexture2D(&s, nullptr, &gpu.shadow)) && SUCCEEDED(HW.pDevice->CreateDepthStencilView(gpu.shadow, &sv, &gpu.shadowView)) &&
		SUCCEEDED(HW.pDevice->CreateShaderResourceView(gpu.shadow, &sr, &gpu.shadowRead));
	if (!ok)
	{
		Msg("! GRE stage: no memory for the picture");
		dropTargets();
		return false;
	}
	gpu.width = w;
	gpu.height = h;
	return true;
}

void dropScenery()
{
	parts.clear();
	for (auto& g : grounds) g = nullptr;
	_RELEASE(vb);
	_RELEASE(ib);
	loaded = nullptr;
}
void scenery(GammaStage& stage)
{
	const shared_str& name = stage.scenery;
	if (loaded == name) return;
	dropScenery();
	loaded = name;
	if (!name.size()) return;
	string_path path;
	FS.update_path(path, "$game_config$", *name);
	IReader* f = FS.exist(path) ? FS.r_open(path) : nullptr;
	if (!f || f->r_u32() != 'C' + ('L' << 8) + ('S' << 16) + ('1' << 24))
	{
		Msg("! GRE stage: no scenery %s", path);
		if (f) FS.r_close(f);
		return;
	}
	CTimer timer;
	timer.Start();
	std::vector<u8> points;
	constexpr int Half = GammaStage::Ground, Side = Half * 2 + 1;
	stage.ground.assign(Side * Side, 1000.f);
	std::vector<u32> order;
	for (u32 n = f->r_u32(); n--;)
	{
		char texture[65] = {};
		f->r(texture, 64);
		const u32 flags = f->r_u32(), v = f->r_u32(), i = f->r_u32();
		Part p;
		p.texture.create(texture);
		p.cut = flags & 1;
		p.sway = flags & 4;
		p.ground = flags & 8;
		p.blood = flags & 16;
		if (p.ground) for (u32 k = 0; k < 7; ++k) grounds[k].create(Ground[k]);
		p.base = int(points.size() / Point);
		p.from = u32(order.size());
		p.count = i;
		const u8* own = (const u8*)f->pointer();
		points.insert(points.end(), (const u8*)f->pointer(), (const u8*)f->pointer() + v * Point);
		f->advance(v * Point);
		order.insert(order.end(), (const u32*)f->pointer(), (const u32*)f->pointer() + i);
		if (!p.sway && !p.blood && !strstr(texture, "koleso") && !strstr(texture, "tree"))
			for (u32 k = 0; k + 2 < i; k += 3)
			{
				// the lowest floor at every metre
				const u32* t = (const u32*)f->pointer() + k;
				const Fvector &a = *(const Fvector*)(own + t[0] * Point), &b = *(const Fvector*)(own + t[1] * Point), &c = *(const Fvector*)(own + t[2] * Point);
				const float D = (b.x - a.x) * (c.z - a.z) - (c.x - a.x) * (b.z - a.z);
				if (_abs(D) < 1e-5f) continue;
				const int x0 = _max(iCeil(_min(a.x, _min(b.x, c.x))), -Half), x1 = _min(iFloor(_max(a.x, _max(b.x, c.x))), Half);
				const int z0 = _max(iCeil(_min(a.z, _min(b.z, c.z))), -Half), z1 = _min(iFloor(_max(a.z, _max(b.z, c.z))), Half);
				for (int z = z0; z <= z1; ++z)
					for (int x = x0; x <= x1; ++x)
					{
						const float u = ((x - a.x) * (c.z - a.z) - (c.x - a.x) * (z - a.z)) / D, w = ((b.x - a.x) * (z - a.z) - (x - a.x) * (b.z - a.z)) / D;
						if (u < 0 || w < 0 || u + w > 1) continue;
						float& g = stage.ground[(z + Half) * Side + x + Half];
						g = _min(g, a.y + u * (b.y - a.y) + w * (c.y - a.y));
					}
			}
		f->advance(i * 4);
		parts.push_back(p);
	}
	FS.r_close(f);
	auto buffer = [](const void* data, size_t bytes, u32 bind, ID3D11Buffer*& b)
	{
		CD3D11_BUFFER_DESC d(u32(bytes), bind, D3D11_USAGE_IMMUTABLE);
		D3D11_SUBRESOURCE_DATA s = {data};
		return bytes && SUCCEEDED(HW.pDevice->CreateBuffer(&d, &s, &b));
	};
	if (!buffer(points.data(), points.size(), D3D11_BIND_VERTEX_BUFFER, vb) || !buffer(order.data(), order.size() * 4, D3D11_BIND_INDEX_BUFFER, ib)) parts.clear();
	Msg("* GRE stage: %s, %u parts, %u triangles, %u ms", *name, u32(parts.size()), u32(order.size() / 3), timer.GetElapsed_ms());
}

template <class F> void words(const shared_str& list, F f)
{
	if (!list.size()) return;
	string256 word;
	for (int i = 0, n = _GetItemCount(*list); i < n; ++i)
	{
		_GetItem(*list, i, word);
		if (word[0] && f(word)) return;
	}
}
// Is there anything on it but glass and glow, which have no place in this light?
bool solid(dxRender_Visual* v)
{
	if (!v) return false;
	if (v->Type == MT_HIERRARHY || v->Type == MT_SKELETON_ANIM || v->Type == MT_SKELETON_RIGID)
	{
		for (IRenderVisual* c : ((FHierrarhyVisual*)v)->children)
			if (solid((dxRender_Visual*)c)) return true;
		return false;
	}
	if (v->Type == MT_PARTICLE_GROUP || v->Type == MT_PARTICLE_EFFECT || v->Type == MT_LOD || !v->shader) return false;
	ShaderElement* first = &*v->shader->E[SE_R2_NORMAL_HQ];
	return first && !first->flags.bStrictB2F && first->flags.iPriority <= 1;
}

void play(IKinematicsAnimated* a, const shared_str& motions, bool mix)
{
	bool found = false;
	words(motions, [&](LPCSTR name)
	{
		// with a plus: for legs and for hands together
		bool any = false;
		string128 one;
		for (int k = 0, n = _GetItemCount(name, '+'); k < n; ++k)
		{
			const MotionID id = a->ID_Cycle_Safe(_GetItem(name, k, one, '+'));
			if (id.valid()) a->PlayCycle(id, mix), any = found = true;
		}
		return any;
	});
	if (motions.size() && !found) Msg("! GRE stage: none of the motions %s", *motions);
}
// The bones are not counted anew while the clock of the game stands, and in the menu it does.
void step(IKinematicsAnimated* a, IKinematics* k, float dt, bool force)
{
	static u32 ticks = 1;
	const u32 time = Device.dwTimeGlobal;
	Device.dwTimeGlobal = ++ticks;
	a->LL_UpdateTracks(dt, force, false);
	k->CalculateBones_Invalidate();
	k->CalculateBones(TRUE);
	Device.dwTimeGlobal = time;
}
// How fast it has to go for the feet to stand still on the ground: whatever is lowest goes back at this speed.
float pace(IKinematicsAnimated* a, IKinematics* k)
{
	constexpr float Dt = 1 / 60.f;
	constexpr int Steps = 100;
	const u16 bones = k->LL_BoneCount();
	std::vector<Fvector> at(Steps * bones);
	for (int i = -20; i < Steps; ++i)
	{
		step(a, k, Dt, true);
		if (i >= 0) for (u16 b = 0; b < bones; ++b) at[i * bones + b] = k->LL_GetTransform(b).c;
	}
	// The root lies on the ground and never moves, it is not a foot. Every foot is measured near its own lowest place.
	float floor = 1e9f;
	std::vector<float> low(bones, 1e9f), high(bones, -1e9f), speeds;
	for (u16 b = 0; b < bones; ++b)
	{
		float back = 1e9f, front = -1e9f;
		for (int i = 0; i < Steps; ++i)
		{
			const Fvector& p = at[i * bones + b];
			low[b] = _min(low[b], p.y), high[b] = _max(high[b], p.y), back = _min(back, p.z), front = _max(front, p.z);
		}
		if (front - back < .05f) low[b] = 1e9f;
		floor = _min(floor, low[b]);
	}
	for (u16 b = 0; b < bones; ++b)
		if (low[b] < floor + .06f)
			for (int i = 1; i < Steps; ++i)
			{
				const Fvector &p = at[i * bones + b], &o = at[(i - 1) * bones + b];
				if (p.y < low[b] + (high[b] - low[b]) * .12f && o.z - p.z > .001f) speeds.push_back((o.z - p.z) / Dt);
			}
	if (speeds.size() < 8) return 0;
	std::nth_element(speeds.begin(), speeds.begin() + speeds.size() / 2, speeds.end());
	return speeds[speeds.size() / 2];
}

void prepare(GammaStage::Model& m)
{
	if (m.ready || m.failed) return;
	string_path path, name;
	xr_strcpy(name, *m.visual);
	if (strext(name)) *strext(name) = 0;
	if (FS.exist(path, "$game_meshes$", name, ".ogf")) m.made = RImplementation.model_Create(name);
	else Msg("! GRE stage: no model %s", name);
	if (m.made && !solid((dxRender_Visual*)m.made)) ::Render->model_Delete(m.made);
	if (!m.made)
	{
		m.failed = true;
		return;
	}
	if (IKinematics* k = m.made->dcast_PKinematics())
	{
		words(m.hide, [&](LPCSTR bone)
		{
			const u16 id = k->LL_BoneID(bone);
			if (id != BI_NONE) k->LL_SetBoneVisible(id, FALSE, TRUE);
			return false;
		});
		if (IKinematicsAnimated* a = m.made->dcast_PKinematicsAnimated())
		{
			play(a, m.motions, false);
			if (m.size == 0 && m.holder < 0 && m.pose < 0 && now->scenery.size())
			{
				static std::map<std::string, float> known;
				const std::string key = std::string(*m.visual) + ' ' + (m.motions.size() ? *m.motions : "");
				const auto it = known.find(key);
				if (it != known.end()) m.pace = it->second;
				else
				{
					m.pace = known[key] = pace(a, k);
					Msg("* GRE stage: %s goes at %.2f", key.c_str(), m.pace);
				}
				if (m.pose < 0) step(a, k, ::Random.randF(0, 3), true); // nobody walks in step
			}
			else step(a, k, 0, true);
			// The dead keep one moment of a motion.
			if (m.pose >= 0)
			{
				play(a, m.motions, false);
				for (float t = 0; t < m.pose; t += .05f) step(a, k, .05f, true);
			}
		}
		else
		{
			k->CalculateBones_Invalidate();
			k->CalculateBones(TRUE);
		}
	}
	m.ready = true;
}

void place(const GammaStage::Model& m, Fmatrix& to)
{
	if (m.holder >= 0)
	{
		// as the weapons of the game are held: between the two hands
		const auto& who = now->models[m.holder];
		IKinematics* k = who.ready && !who.hidden ? who.made->dcast_PKinematics() : nullptr;
		const u16 r = k ? k->LL_BoneID("bip01_r_finger1") : BI_NONE, l = k ? k->LL_BoneID("bip01_l_finger1") : BI_NONE;
		to.scale(0, 0, 0);
		if (r == BI_NONE || l == BI_NONE) return;
		const Fmatrix &R = k->LL_GetTransform(r), &L = k->LL_GetTransform(l);
		Fmatrix body, hands;
		place(who, body);
		Fvector d, s, n;
		d.sub(L.c, R.c).normalize_safe();
		s.crossproduct(R.j, d);
		n.crossproduct(d, s).normalize_safe();
		hands.set(s, n, d, R.c);
		to.mul_43(body, hands);
		to.mulB_43(m.grip);
		return;
	}
	Fmatrix turn;
	Fmatrix heading, nod;
	heading.rotateY(m.yaw);
	nod.rotateX(m.pitch);
	turn.mul_43(nod, heading); // the nod is seen from the side of the viewer
	if (m.roll != 0)
	{
		Fmatrix lean, whole;
		lean.rotateZ(m.roll);
		whole.mul_43(heading, nod);
		turn.mul_43(whole, lean);
	}
	if (m.size > 0)
	{
		const vis_data& vis = m.made->getVisData();
		Fvector middle;
		vis.box.getcenter(middle);
		const float ball = _max(vis.box.getradius(), .01f), k = m.size / ball;
		Fmatrix scale, back;
		back.translate(-middle.x, -middle.y, -middle.z);
		scale.scale(k, k, k);
		to.mul_43(scale, back);
		to.mulA_43(turn);
	}
	else to = turn;
	to.c.add(m.at);
}

void mesh(dxRender_Visual* v, const Fmatrix& at, u32 element)
{
	if (!v) return;
	if (v->Type == MT_HIERRARHY || v->Type == MT_SKELETON_ANIM || v->Type == MT_SKELETON_RIGID)
	{
		for (IRenderVisual* c : ((FHierrarhyVisual*)v)->children) mesh((dxRender_Visual*)c, at, element);
		return;
	}
	if (v->Type == MT_PARTICLE_GROUP || v->Type == MT_PARTICLE_EFFECT || v->Type == MT_LOD || !v->shader) return;
	ShaderElement* e = &*v->shader->E[element];
	ShaderElement* first = &*v->shader->E[SE_R2_NORMAL_HQ];
	if (!e || !first || !solid(v)) return;
	for (u32 pass = 0; pass < e->passes.size(); ++pass)
	{
		RCache.set_Element(e, pass);
		RCache.set_xform_world(at);
		RImplementation.apply_lmaterial();
		RCache.LOD.set_LOD(1.f);
		v->Render(1.f);
	}
}

void constants(const Constants& c)
{
	D3D11_MAPPED_SUBRESOURCE map;
	if (FAILED(HW.pContext->Map(gpu.constants, 0, D3D11_MAP_WRITE_DISCARD, 0, &map))) return;
	memcpy(map.pData, &c, sizeof(c));
	HW.pContext->Unmap(gpu.constants, 0);
}
void common()
{
	auto* x = HW.pContext;
	x->VSSetConstantBuffers(0, 1, &gpu.constants);
	x->PSSetConstantBuffers(0, 1, &gpu.constants);
	ID3D11SamplerState* s[] = {gpu.close, gpu.wide, gpu.compare};
	x->PSSetSamplers(0, 3, s);
	const float factor[4] = {};
	x->OMSetBlendState(gpu.blend, factor, ~0u);
}
void scene(bool shadow)
{
	if (parts.empty()) return;
	GammaKeepState keep;
	auto* x = HW.pContext;
	common();
	x->OMSetDepthStencilState(gpu.test, 0);
	x->RSSetState(shadow ? gpu.rasterShadow : gpu.raster);
	x->IASetInputLayout(gpu.layout);
	x->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
	ID3D11Buffer* oldV = nullptr;
	ID3D11Buffer* oldI = nullptr;
	u32 oldStride, oldOffset, oldStart;
	DXGI_FORMAT oldFormat;
	x->IAGetVertexBuffers(0, 1, &oldV, &oldStride, &oldOffset);
	x->IAGetIndexBuffer(&oldI, &oldFormat, &oldStart);
	const u32 stride = Point, offset = 0;
	x->IASetVertexBuffers(0, 1, &vb, &stride, &offset);
	x->IASetIndexBuffer(ib, DXGI_FORMAT_R32_UINT, 0);
	const bool wind = now->wind > 0;
	for (Part& p : parts)
	{
		if (shadow && p.blood) continue;
		x->VSSetShader(p.sway && wind ? gpu.sway : gpu.scene, nullptr, 0);
		if (!shadow || p.cut)
		{
			p.texture->prepare_view();
			ID3D11ShaderResourceView* view = p.texture->get_SRView();
			x->PSSetShaderResources(0, 1, &view);
		}
		if (!shadow && p.ground)
		{
			ID3D11ShaderResourceView* views[7];
			for (u32 k = 0; k < 7; ++k) grounds[k]->prepare_view(), views[k] = grounds[k]->get_SRView();
			x->PSSetShaderResources(3, 7, views);
		}
		x->PSSetShader(shadow ? (p.cut ? gpu.cutShadow : nullptr) : p.blood ? gpu.blood : p.ground ? gpu.ground : (p.cut ? gpu.cut : gpu.solid), nullptr, 0);
		x->DrawIndexed(p.count, p.from, p.base);
	}
	x->IASetVertexBuffers(0, 1, &oldV, &oldStride, &oldOffset);
	x->IASetIndexBuffer(oldI, oldFormat, oldStart);
	_RELEASE(oldV);
	_RELEASE(oldI);
}
void screen(ID3D11PixelShader* ps, ID3D11RenderTargetView* to, std::initializer_list<ID3D11ShaderResourceView*> views)
{
	RCache.set_RT(to, 0);
	RCache.set_RT(nullptr, 1);
	RCache.set_RT(nullptr, 2);
	RCache.set_RT(nullptr, 3);
	RCache.set_ZB(nullptr);
	GammaKeepState keep;
	auto* x = HW.pContext;
	common();
	x->OMSetDepthStencilState(gpu.none, 0);
	x->RSSetState(gpu.raster);
	x->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
	x->VSSetShader(gpu.screen, nullptr, 0);
	x->PSSetShader(ps, nullptr, 0);
	x->PSSetShaderResources(0, u32(views.size()), views.begin());
	x->Draw(3, 0);
	ID3D11ShaderResourceView* none[3] = {};
	x->PSSetShaderResources(0, 3, none);
}
void view(u32 w, u32 h)
{
	const D3D11_VIEWPORT v = {0, 0, float(w), float(h), 0, 1};
	HW.pContext->RSSetViewports(1, &v);
}
}

static void picture(GammaStage& stage, ID3DRenderTargetView* to, u32 wide, u32 tall_, float aspect)
{
	if (!create() || !targets(wide, tall_)) return;
	now = &stage;
	GammaTextures::update();
	const u32 ticks = GetTickCount();
	const float dt = clampr(float(ticks - lastTime) * .001f, 0.f, .1f);
	lastTime = ticks;
	clock += dt;
	scenery(stage);
	bool more = !stage.hold;
	for (auto& m : stage.models)
	{
		if (more && !m.ready && !m.failed)
		{
			prepare(m);
			more = !stage.slow;
		}
		if (!m.ready || m.hidden) continue;
		if (IKinematicsAnimated* a = m.made->dcast_PKinematicsAnimated())
		{
			if (m.again) play(a, m.motions, true);
			m.again = false;
			if (m.pose < 0) step(a, m.made->dcast_PKinematics(), dt, false);
		}
	}

	auto* x = HW.pContext;
	const float w = float(gpu.width), h = float(gpu.height), side_ = aspect > 0 ? aspect : w / h;
	const u32 phase = RImplementation.phase;
	const Fmatrix oldV = Device.mView, oldP = Device.mProject, oldF = Device.mFullTransform;
	const Fvector oldEye = Device.vCameraPosition, oldFront = Device.vCameraDirection, oldTop = Device.vCameraTop, oldRight = Device.vCameraRight;

	Constants c;
	Fvector front, right, up;
	front.sub(stage.look, stage.eye).normalize_safe();
	right.crossproduct(Fvector().set(0, 1, 0), front).normalize_safe();
	up.crossproduct(front, right);
	Fmatrix V, P;
	V.build_camera_dir(stage.eye, front, up);
	const float farSide = stage.scenery.size() ? 260.f : 60.f;
	P.build_projection(deg2rad(stage.fov), 1 / side_, .05f, farSide * 1.5f);
	P._31 += stage.shift; // the middle of the picture goes aside
	P._32 += stage.rise;
	c.view = V;
	c.full.mul(P, V);
	Fvector sun = stage.sun;
	sun.normalize_safe();
	const float tall = tanf(deg2rad(stage.fov) * .5f);
	c.eye.set(stage.eye.x, stage.eye.y, stage.eye.z, 0);
	c.right.set(right.x, right.y, right.z, 0);
	c.up.set(up.x, up.y, up.z, 0);
	c.front.set(front.x, front.y, front.z, farSide);
	c.sun.set(sun.x, sun.y, sun.z, 0);
	c.light.set(stage.power, stage.around, stage.rim, stage.sky);
	c.fog.set(stage.fog, stage.fogHeight, clock, stage.colour);
	c.look.set(stage.shade, stage.grain, w, h);
	c.air.set(stage.night, stage.cover, stage.rain, stage.flash);
	c.bits.set(stage.wind, stage.leaves, stage.flies, stage.dust);
	c.frame.set(stage.shift, stage.rise, tall * side_, tall);

	// --- what the light sees
	Fvector side;
	side.crossproduct(_abs(sun.y) > .95f ? Fvector().set(0, 0, 1) : Fvector().set(0, 1, 0), sun).normalize_safe();
	Fvector top;
	top.crossproduct(sun, side);
	Fvector middle = stage.look;
	if (stage.scenery.size())
	{
		middle = stage.eye;
		middle.mad(Fvector().set(front.x, 0, front.z), stage.reach * .8f);
	}
	Fmatrix LV, LP;
	LV.build_camera_dir(Fvector().mad(middle, sun, -stage.reach * 2), sun, top);
	LP.build_projection_ortho(stage.reach * 2, stage.reach * 2, .1f, stage.reach * 4);
	c.shadow.mul(LP, LV);

	RCache.set_xform_view_prev(V);
	RCache.set_xform_project_prev(P);
	Constants s = c;
	s.full = c.shadow;
	constants(s);
	RCache.set_Stencil(FALSE);
	for (u32 i = 0; i < 4; ++i) RCache.set_RT(nullptr, i);
	RCache.set_ZB(gpu.shadowView);
	RCache.ApplyRTandZB();
	x->ClearDepthStencilView(gpu.shadowView, D3D11_CLEAR_DEPTH, 1, 0);
	view(Shadow, Shadow);
	RImplementation.phase = CRender::PHASE_SMAP;
	auto look = [&](const Fmatrix& a, const Fmatrix& b, const Fvector& eye, const Fvector& dir)
	{
		Device.mView = a;
		Device.mProject = b;
		Device.mFullTransform.mul(b, a);
		Device.vCameraPosition = eye;
		Device.vCameraDirection = dir;
		Device.vCameraTop = up;
		Device.vCameraRight = right;
		RCache.set_xform_view(a);
		RCache.set_xform_project(b);
	};
	scene(true);
	look(LV, LP, stage.eye, front);
	RCache.set_CullMode(CULL_CCW);
	RCache.set_ColorWriteEnable();
	Fmatrix at;
	for (auto& m : stage.models)
		if (m.ready && !m.hidden)
		{
			place(m, at);
			mesh((dxRender_Visual*)m.made, at, SE_R2_SHADOW);
		}

	// --- what the eye sees
	constants(c);
	RCache.set_RT(gpu.place.write, 0);
	RCache.set_RT(gpu.colour.write, 1);
	RCache.set_ZB(gpu.depthView);
	RCache.ApplyRTandZB();
	const float black[4] = {};
	x->ClearRenderTargetView(gpu.place.write, black);
	x->ClearRenderTargetView(gpu.colour.write, black);
	x->ClearDepthStencilView(gpu.depthView, D3D11_CLEAR_DEPTH | D3D11_CLEAR_STENCIL, 1, 0);
	view(gpu.width, gpu.height);
	RImplementation.phase = CRender::PHASE_NORMAL;
	scene(false);
	look(V, P, stage.eye, front);
	RCache.set_CullMode(CULL_CCW);
	RCache.set_ColorWriteEnable();
	for (auto& m : stage.models)
		if (m.ready && !m.hidden)
		{
			place(m, at);
			mesh((dxRender_Visual*)m.made, at, SE_R2_NORMAL_HQ);
		}

	screen(gpu.light, gpu.lit.write, {gpu.place.read, gpu.colour.read, gpu.shadowRead});
	if (&stage == &gamma_doll)
	{
		view(gpu.width / 2, gpu.height / 2);
		screen(gpu.doll, to, {gpu.lit.read, gpu.place.read});
		RCache.set_RT(nullptr, 0);
	}
	else screen(gpu.last, to, {gpu.lit.read});

	RImplementation.phase = phase;
	Device.mView = oldV;
	Device.mProject = oldP;
	Device.mFullTransform = oldF;
	Device.vCameraPosition = oldEye;
	Device.vCameraDirection = oldFront;
	Device.vCameraTop = oldTop;
	Device.vCameraRight = oldRight;
	RCache.set_xform_world(Fidentity);
	RCache.set_xform_view(oldV);
	RCache.set_xform_project(oldP);
}

void draw(GammaStage& stage, ID3DRenderTargetView* to) { picture(stage, to, Device.dwWidth, Device.dwHeight, 0); }
void doll(GammaStage& stage, ID3DRenderTargetView* to)
{
	static u32 frame = 0;
	if (frame == Device.dwFrame) return;
	frame = Device.dwFrame;
	picture(stage, to, DollWide * 2, DollTall * 2, stage.aspect); // four points for each one of the picture
}

void keep(ID3DBaseTexture* picture)
{
	gpu.have = false;
	D3D11_TEXTURE2D_DESC d, k;
	((ID3D11Texture2D*)picture)->GetDesc(&d);
	if (gpu.kept.texture)
	{
		gpu.kept.texture->GetDesc(&k);
		if (k.Width != d.Width || k.Height != d.Height || k.Format != d.Format) drop(gpu.kept);
	}
	if (d.SampleDesc.Count != 1 || (!gpu.kept.texture && !target(gpu.kept, d.Width, d.Height, d.Format))) return;
	HW.pContext->CopyResource(gpu.kept.texture, picture);
	gpu.have = true;
}
void still(ID3DRenderTargetView* to)
{
	if (!gpu.have || !create()) return;
	Constants c = {};
	c.look.set(1, 1, float(Device.dwWidth), float(Device.dwHeight));
	constants(c);
	view(Device.dwWidth, Device.dwHeight);
	screen(gpu.still, to, {gpu.kept.read});
}

void rest(GammaStage& stage)
{
	if (gpu.width) dropTargets();
	if (loaded.size() && !stage.scenery.size()) dropScenery();
}

void close()
{
	dropScenery();
	dropTargets();
	drop(gpu.kept);
	_RELEASE(gpu.scene);
	_RELEASE(gpu.sway);
	_RELEASE(gpu.screen);
	_RELEASE(gpu.solid);
	_RELEASE(gpu.cut);
	_RELEASE(gpu.cutShadow);
	_RELEASE(gpu.ground);
	_RELEASE(gpu.blood);
	_RELEASE(gpu.light);
	_RELEASE(gpu.last);
	_RELEASE(gpu.doll);
	_RELEASE(gpu.still);
	_RELEASE(gpu.layout);
	_RELEASE(gpu.constants);
	_RELEASE(gpu.close);
	_RELEASE(gpu.wide);
	_RELEASE(gpu.compare);
	_RELEASE(gpu.blend);
	_RELEASE(gpu.test);
	_RELEASE(gpu.none);
	_RELEASE(gpu.raster);
	_RELEASE(gpu.rasterShadow);
	gpu = Gpu();
}
}
