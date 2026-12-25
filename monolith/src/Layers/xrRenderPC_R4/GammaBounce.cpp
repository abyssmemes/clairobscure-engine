#include "stdafx.h"
#pragma hdrstop
#include "GammaCompile.h"
#include "GammaBounce.h"
#include "GammaBounceShader.h"
#include "GammaFrameLog.h"
#include "GammaKeepState.h"
#include "../../xrEngine/GameMtlLib.h"
#include "../../xrEngine/igame_level.h"
#include "../../xrEngine/igame_persistent.h"
#include "../../xrCDB/GammaCollision.h"
#include "../../xrCDB/xr_area.h"
#include <d3dcompiler.h>
#include <atomic>
#include <mutex>
#include <thread>
#include <vector>

extern Fvector4 ps_ssfx_ao;

namespace GammaBounce
{
float amount = 1.f;
float leaves = 1.f;

namespace
{
constexpr int NX = 24, NY = 10, NZ = 24, Count = NX * NY * NZ, Rays = 64, Batch = 48;
constexpr float Cell = 1.5f, Reach = 40.f, Room = 3.f;

struct Place
{
	int x, y, z;
	bool operator==(const Place& o) const { return x == o.x && y == o.y && z == o.z; }
};

struct Point
{
	Fvector4 light[3]; // by colour: xyz where it comes from, w how much
	Fvector4 room[2]; // metres of free space to the plus and to the minus; w: usable
};

// Shared with the thread that casts rays.
struct
{
	std::thread thread;
	std::atomic<bool> leave{false};
	std::mutex lock;
	Place corner; // under the lock from here on
	Fvector sun;
	CDB::MODEL* model;
	std::vector<Point> points;
	std::vector<Place> owner; // whose light the slot keeps
	std::vector<u8> known;
	bool fresh; // something to send to the video card
	u32 passes, took;
} work;

struct Skin { Fvector colour; bool clear; };
std::vector<Skin> skins; // by the number of the material

int wrap(int a, int n) { return (a % n + n) % n; }
int slot(const Place& p) { return wrap(p.x, NX) + NX * (wrap(p.y, NY) + NY * wrap(p.z, NZ)); }

// Collision knows no textures, only what a thing is made of.
void readSkins()
{
	skins.clear();
	for (u32 i = 0;; ++i)
	{
		if (i >= GMLib.CountMaterial()) break;
		const SGameMtl* m = GMLib.GetMaterialByIdx(u16(i));
		LPCSTR n = *m->m_Name;
		auto has = [n](std::initializer_list<LPCSTR> words) { for (LPCSTR w : words) if (strstr(n, w)) return true; return false; };
		Skin s;
		s.clear = m->Flags.test(SGameMtl::flPassable) || m->fVisTransparencyFactor > .3f || has({"glass"}); // flTransparent is set even for concrete
		if (has({"grass"})) s.colour.set(.11f, .13f, .05f);
		else if (has({"earth", "dirt", "sand", "gravel", "ground"})) s.colour.set(.19f, .16f, .125f);
		else if (has({"asphalt"})) s.colour.set(.13f, .13f, .13f);
		else if (has({"wood", "tree"})) s.colour.set(.19f, .15f, .11f);
		else if (has({"brick"})) s.colour.set(.23f, .15f, .12f);
		else if (has({"water"})) s.colour.set(.04f, .05f, .05f);
		else if (has({"metal"})) s.colour.set(.15f, .14f, .13f);
		else s.colour.set(.24f, .23f, .21f); // concrete, plaster, tiles
		skins.push_back(s);
	}
}

// What is met first, looking through glass and leaves.
const CDB::RESULT* cast(CDB::COLLIDER& ray, const CDB::MODEL* model, Fvector from, const Fvector& dir, float range, float& away)
{
	away = 0;
	for (int i = 0; i < 5; ++i)
	{
		ray.ray_query(model, from, dir, range - away);
		if (!ray.r_count()) break;
		const CDB::RESULT* hit = ray.r_begin();
		away += hit->range;
		if (hit->material >= skins.size() || !skins[hit->material].clear) return hit;
		away += .02f;
		if (away >= range) break;
		from.mad(dir, hit->range + .02f);
	}
	away = range;
	return nullptr;
}

void find(CDB::COLLIDER& ray, const CDB::MODEL* model, const Fvector& sun, const Place& cell, float turn, Point& out)
{
	const Fvector from = {(cell.x + .5f) * Cell, (cell.y + .5f) * Cell, (cell.z + .5f) * Cell};
	ZeroMemory(&out, sizeof(out));
	float share[6] = {}, free[6] = {};
	int behind = 0;
	for (int i = 0; i < Rays; ++i)
	{
		const float y = 1 - (2 * i + 1.f) / Rays, r = _sqrt(1 - y * y), a = i * 2.399963f + turn;
		const Fvector dir = {r * _cos(a), y, r * _sin(a)};
		float away;
		const CDB::RESULT* hit = cast(ray, model, from, dir, Reach, away);
		const float room = _min(away, Room);
		for (int k = 0; k < 3; ++k)
		{
			const float s = dir[k] * dir[k] * dir[k] * dir[k];
			const int side = dir[k] > 0 ? k : k + 3;
			share[side] += s;
			free[side] += s * room;
		}
		if (!hit) continue;
		Fvector n;
		n.mknormal(hit->verts[0], hit->verts[1], hit->verts[2]);
		if (n.dotproduct(dir) > 0)
		{
			if (away < Room) ++behind;
			n.invert();
		}
		const Fvector skin = hit->material < skins.size() ? skins[hit->material].colour : Fvector().set(.2f, .2f, .2f);
		const Fvector at = Fvector().mad(from, dir, away).mad(n, .04f);
		Fvector back = {0, 0, 0}; // light of this place: the sun and what the points already know
		const float facing = n.dotproduct(sun);
		float unused;
		if (facing > 0 && !cast(ray, model, at, sun, 150.f, unused)) back.add(facing);
		const Place near1 = {iFloor(at.x / Cell + n.x * .4f), iFloor(at.y / Cell + n.y * .4f), iFloor(at.z / Cell + n.z * .4f)};
		const int s = slot(near1); // only this thread writes them
		if (work.owner[s] == near1 && work.known[s] && work.points[s].room[0].w > .5f)
			for (int c = 0; c < 3; ++c)
			{
				const Fvector4& l = work.points[s].light[c];
				back[c] += _max(0.f, l.w + 2 * (l.x * n.x + l.y * n.y + l.z * n.z));
			}
		for (int c = 0; c < 3; ++c)
		{
			const float l = back[c] * skin[c] / Rays;
			out.light[c].x += dir.x * l;
			out.light[c].y += dir.y * l;
			out.light[c].z += dir.z * l;
			out.light[c].w += l;
		}
	}
	for (int k = 0; k < 3; ++k)
	{
		out.room[0][k] = free[k] / _max(share[k], .001f);
		out.room[1][k] = free[k + 3] / _max(share[k + 3], .001f);
	}
	out.room[0].w = behind < Rays / 4 ? 1.f : 0.f; // else it is inside of a wall
}

void run()
{
	_initialize_cpu_thread();
	SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
	CDB::COLLIDER ray;
	ray.ray_options(CDB::OPT_ONLYNEAREST);
	std::vector<Place> order;
	for (int y = 0; y < NY; ++y) for (int z = 0; z < NZ; ++z) for (int x = 0; x < NX; ++x) order.push_back({x, y, z});
	std::sort(order.begin(), order.end(), [](const Place& a, const Place& b)
	{
		auto far1 = [](const Place& p) { return _sqr(p.x - NX / 2) + _sqr(p.y - NY / 2) * 2 + _sqr(p.z - NZ / 2); };
		return far1(a) < far1(b);
	});
	Fvector lit = {0, 0, 0};
	u32 seen = ~0u, passes = 0, cursor = 0, began = GetTickCount();
	std::vector<Place> todo;
	std::vector<Point> made(Batch);
	float turn = 0;
	while (!work.leave)
	{
		Place corner;
		Fvector sun;
		CDB::MODEL* model;
		{
			std::lock_guard<std::mutex> hold(work.lock);
			corner = work.corner;
			sun = work.sun;
			model = work.model;
		}
		if (sun.dotproduct(lit) < .9998f || seen != GammaCollision::changed)
		{
			lit = sun;
			seen = GammaCollision::changed;
			passes = 0;
		}
		todo.clear();
		for (const Place& o : order)
		{
			const Place p = {corner.x + o.x, corner.y + o.y, corner.z + o.z};
			const int s = slot(p);
			if (!work.known[s] || !(work.owner[s] == p)) todo.push_back(p);
			if (todo.size() == Batch) break;
		}
		const bool urgent = !todo.empty();
		if (!urgent)
		{
			if (passes >= 5) // nothing changes any more
			{
				Sleep(100);
				continue;
			}
			for (int i = 0; i < Batch; ++i)
			{
				const Place& o = order[cursor];
				todo.push_back({corner.x + o.x, corner.y + o.y, corner.z + o.z});
				if (++cursor < order.size()) continue;
				cursor = 0;
				++passes;
				work.took = GetTickCount() - began;
				began = GetTickCount();
			}
		}
		for (size_t i = 0; i < todo.size() && !work.leave; ++i) find(ray, model, sun, todo[i], turn += 1.7f, made[i]);
		if (work.leave) break;
		{
			std::lock_guard<std::mutex> hold(work.lock);
			for (size_t i = 0; i < todo.size(); ++i)
			{
				const int s = slot(todo[i]);
				Point& p = work.points[s];
				if (!urgent && work.owner[s] == todo[i])
					for (int k = 0; k < 5; ++k)
					{
						Fvector4 &was = k < 3 ? p.light[k] : p.room[k - 3], &now = k < 3 ? made[i].light[k] : made[i].room[k - 3];
						const float w = now.w;
						was.lerp(Fvector4(was), now, .4f);
						if (k > 2) was.w = w;
					}
				else p = made[i];
				work.owner[s] = todo[i];
				work.known[s] = 1;
			}
			work.fresh = true;
			work.passes = passes;
		}
		if (!urgent) Sleep(4);
	}
}

struct Constants
{
	Fmatrix shadow[3];
	Fvector4 right, up, front, eye, sunDir, sunColor;
	int corner[4];
} c;

struct
{
	ID3D11VertexShader* vs = nullptr;
	ID3D11PixelShader *bounce = nullptr, *leaves = nullptr;
	ID3D11Buffer* constants = nullptr;
	ID3D11Texture3D* points = nullptr;
	ID3D11ShaderResourceView* view = nullptr;
	ID3D11SamplerState* smooth = nullptr;
	ID3D11BlendState* add = nullptr;
	ID3D11DepthStencilState* depth = nullptr;
	ID3D11RasterizerState* raster = nullptr;
	bool tried = false, ready = false;
} gpu;

bool create()
{
	if (gpu.tried) return gpu.ready;
	gpu.tried = true;
	auto* d = HW.pDevice;
	auto build = [](const char* entry, const char* target)
	{
		ID3DBlob *code = nullptr, *errors = nullptr;
		if (FAILED(GammaCompile(GammaBounceDraw, sizeof(GammaBounceDraw) - 1, "GammaBounce", nullptr, nullptr, entry, target, D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code, &errors)))
			Msg("! GRE bounce: %s", errors ? (LPCSTR)errors->GetBufferPointer() : "not compiled");
		_RELEASE(errors);
		return code;
	};
	ID3DBlob* code[] = {build("fullVS", "vs_5_0"), build("bouncePS", "ps_5_0"), build("leavesPS", "ps_5_0")};
	bool ok = code[0] && code[1] && code[2] &&
		SUCCEEDED(d->CreateVertexShader(code[0]->GetBufferPointer(), code[0]->GetBufferSize(), nullptr, &gpu.vs)) &&
		SUCCEEDED(d->CreatePixelShader(code[1]->GetBufferPointer(), code[1]->GetBufferSize(), nullptr, &gpu.bounce)) &&
		SUCCEEDED(d->CreatePixelShader(code[2]->GetBufferPointer(), code[2]->GetBufferSize(), nullptr, &gpu.leaves));
	for (auto& b : code) _RELEASE(b);
	D3D11_BUFFER_DESC b = {sizeof(Constants), D3D11_USAGE_DYNAMIC, D3D11_BIND_CONSTANT_BUFFER, D3D11_CPU_ACCESS_WRITE, 0, 0};
	ok = ok && SUCCEEDED(d->CreateBuffer(&b, nullptr, &gpu.constants));
	D3D11_TEXTURE3D_DESC t = {NX, NY, NZ * 5, 1, DXGI_FORMAT_R32G32B32A32_FLOAT, D3D11_USAGE_DEFAULT, D3D11_BIND_SHADER_RESOURCE, 0, 0};
	ok = ok && SUCCEEDED(d->CreateTexture3D(&t, nullptr, &gpu.points)) && SUCCEEDED(d->CreateShaderResourceView(gpu.points, nullptr, &gpu.view));
	D3D11_SAMPLER_DESC s = {};
	s.Filter = D3D11_FILTER_MIN_MAG_LINEAR_MIP_POINT;
	s.AddressU = s.AddressV = s.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
	s.ComparisonFunc = D3D11_COMPARISON_NEVER;
	ok = ok && SUCCEEDED(d->CreateSamplerState(&s, &gpu.smooth));
	D3D11_BLEND_DESC blend = {};
	auto& r = blend.RenderTarget[0];
	r.BlendEnable = TRUE;
	r.SrcBlend = r.DestBlend = r.SrcBlendAlpha = r.DestBlendAlpha = D3D11_BLEND_ONE;
	r.BlendOp = r.BlendOpAlpha = D3D11_BLEND_OP_ADD;
	r.RenderTargetWriteMask = 7;
	ok = ok && SUCCEEDED(d->CreateBlendState(&blend, &gpu.add));
	D3D11_DEPTH_STENCIL_DESC depth = {};
	ok = ok && SUCCEEDED(d->CreateDepthStencilState(&depth, &gpu.depth));
	D3D11_RASTERIZER_DESC raster = {};
	raster.FillMode = D3D11_FILL_SOLID;
	raster.CullMode = D3D11_CULL_NONE;
	raster.DepthClipEnable = TRUE;
	ok = ok && SUCCEEDED(d->CreateRasterizerState(&raster, &gpu.raster));
	Msg("* GRE bounce: %s", ok ? "ready" : "refused by the video card");
	return gpu.ready = ok;
}

bool sun(Fvector& to)
{
	light* l = (light*)RImplementation.Lights.sun_adapted._get();
	if (!l || !g_pGameLevel || !g_pGamePersistent) return false;
	auto power = [](float v) { return powf(_max(v, 0.f), 2.2f); };
	to.invert(l->direction).normalize_safe();
	c.sunDir.set(to.x, to.y, to.z, float(Device.dwFrame % 16));
	c.sunColor.set(power(l->color.r), power(l->color.g), power(l->color.b), 0);
	return _max(c.sunColor.x, _max(c.sunColor.y, c.sunColor.z)) > .0001f;
}

void full(ID3D11PixelShader* shader, ID3D11ShaderResourceView* third, ID3D11ShaderResourceView* fourth)
{
	auto* x = HW.pContext;
	CRenderTarget& target = *RImplementation.Target;
	c.right.set(Device.vCameraRight.x, Device.vCameraRight.y, Device.vCameraRight.z, 1 / Device.mProject._11);
	c.up.set(Device.vCameraTop.x, Device.vCameraTop.y, Device.vCameraTop.z, 1 / Device.mProject._22);
	c.front.set(Device.vCameraDirection.x, Device.vCameraDirection.y, Device.vCameraDirection.z, c.front.w);
	D3D11_MAPPED_SUBRESOURCE map;
	if (FAILED(x->Map(gpu.constants, 0, D3D11_MAP_WRITE_DISCARD, 0, &map))) return;
	CopyMemory(map.pData, &c, sizeof(c));
	x->Unmap(gpu.constants, 0);
	GammaKeepState keep;
	ID3D11ShaderResourceView* views[] = {target.rt_Position->pTexture->get_SRView(), target.rt_Color->pTexture->get_SRView(), third, fourth};
	x->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
	x->VSSetShader(gpu.vs, nullptr, 0);
	x->PSSetShader(shader, nullptr, 0);
	x->PSSetConstantBuffers(0, 1, &gpu.constants);
	x->PSSetShaderResources(0, 4, views);
	x->PSSetSamplers(0, 1, &gpu.smooth);
	x->OMSetBlendState(gpu.add, nullptr, ~0u);
	x->OMSetDepthStencilState(gpu.depth, 0);
	x->RSSetState(gpu.raster);
	x->Draw(3, 0);
}

void begin()
{
	readSkins();
	work.points.assign(Count, Point());
	work.owner.assign(Count, Place{0, 0, 0});
	work.known.assign(Count, 0);
	work.model = g_pGameLevel->ObjectSpace.GetStaticModel();
	work.leave = false;
	work.fresh = false;
	work.took = 0;
	work.thread = std::thread(run);
}

// The points go to the video card, those of other places marked as unknown.
void send()
{
	static std::vector<Fvector4> all(Count * 5);
	{
		std::lock_guard<std::mutex> hold(work.lock);
		for (int z = 0; z < NZ; ++z) for (int y = 0; y < NY; ++y) for (int x = 0; x < NX; ++x)
		{
			const Place& at = work.corner;
			const Place p = {at.x + wrap(x - at.x, NX), at.y + wrap(y - at.y, NY), at.z + wrap(z - at.z, NZ)};
			const int s = slot(p);
			const Point& from = work.points[s];
			for (int k = 0; k < 3; ++k) all[s + k * Count] = from.light[k];
			all[s + 3 * Count] = from.room[0];
			all[s + 4 * Count] = from.room[1];
			if (!work.known[s] || !(work.owner[s] == p)) all[s + 3 * Count].w = 0;
		}
		work.fresh = false;
	}
	HW.pContext->UpdateSubresource(gpu.points, 0, nullptr, all.data(), NX * sizeof(Fvector4), NX * NY * sizeof(Fvector4));
}
}

void shade(const Fmatrix& map, u32 cascade)
{
	Fvector to;
	if (leaves <= 0 || cascade > 2 || Device.m_SecondViewport.IsSVPFrame() || RImplementation.o.dx10_msaa || !create() || !sun(to)) return;
	Fmatrix place;
	place.translate(Device.vCameraPosition);
	c.shadow[cascade].mul(map, place);
	c.front.w = float(cascade);
	c.eye.w = leaves;
	GammaFrameLog::mark("leaves");
	CRenderTarget& target = *RImplementation.Target;
	target.phase_accumulator();
	full(gpu.leaves, target.rt_smap_depth->pTexture->get_SRView(), nullptr);
}

void draw()
{
	if (Device.m_SecondViewport.IsSVPFrame() || RImplementation.o.dx10_msaa) return;
	Fvector to;
	if (amount <= 0 || !create() || !sun(to)) return;
	const Fvector eye = Device.vCameraPosition;
	const Place corner = {iFloor(eye.x / Cell) - NX / 2, iFloor(eye.y / Cell) - NY / 2, iFloor(eye.z / Cell) - NZ / 2};
	bool fresh;
	{
		std::lock_guard<std::mutex> hold(work.lock);
		fresh = work.fresh || !(work.corner == corner);
		work.corner = corner;
		work.sun = to;
	}
	if (!work.thread.joinable()) begin();
	GammaFrameLog::mark("bounce");
	if (fresh) send();
	static u32 told = 0;
	if (GammaFrameLog::period && Device.dwTimeGlobal - told > u32(GammaFrameLog::period) * 1000)
	{
		told = Device.dwTimeGlobal;
		u32 known = 0, walls = 0;
		std::lock_guard<std::mutex> hold(work.lock);
		for (int i = 0; i < Count; ++i)
		{
			known += work.known[i];
			walls += work.known[i] && work.points[i].room[0].w < .5f;
		}
		const Point& here = work.points[slot({corner.x + NX / 2, corner.y + NY / 2, corner.z + NZ / 2})];
		Msg("GRE bounce: %u points, %u in walls, pass %u, %u ms for a pass, light here %.4f %.4f %.4f of the sun %.3f %.3f %.3f, room %.1f %.1f %.1f, %.1f %.1f %.1f", known, walls, work.passes, work.took,
			here.light[0].w, here.light[1].w, here.light[2].w, c.sunColor.x, c.sunColor.y, c.sunColor.z, here.room[0].x, here.room[0].y, here.room[0].z, here.room[1].x, here.room[1].y, here.room[1].z);
	}
	CRenderTarget& target = *RImplementation.Target;
	c.corner[0] = corner.x;
	c.corner[1] = corner.y;
	c.corner[2] = corner.z;
	c.eye.set(eye.x, eye.y, eye.z, amount * 1.3f);
	const bool corners = RImplementation.o.ssfx_ao && ps_ssfx_ao.y > 0;
	c.sunColor.w = corners;
	target.u_setrt(target.rt_Accumulator, nullptr, nullptr, nullptr);
	full(gpu.bounce, gpu.view, corners ? target.rt_ssfx_temp->pTexture->get_SRView() : nullptr);
	GammaFrameLog::mark("combine");
}

void stop()
{
	if (!work.thread.joinable()) return;
	work.leave = true;
	work.thread.join();
}

void close()
{
	stop();
	_RELEASE(gpu.vs);
	_RELEASE(gpu.bounce);
	_RELEASE(gpu.leaves);
	_RELEASE(gpu.constants);
	_RELEASE(gpu.view);
	_RELEASE(gpu.points);
	_RELEASE(gpu.smooth);
	_RELEASE(gpu.add);
	_RELEASE(gpu.depth);
	_RELEASE(gpu.raster);
	gpu.tried = gpu.ready = false;
}
}
