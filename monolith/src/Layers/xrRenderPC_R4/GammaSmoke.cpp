#include "stdafx.h"
#pragma hdrstop
#include "GammaSmoke.h"
#include "GammaSmokeShader.h"
#include "GammaAir.h"
#include "GammaFrameLog.h"
#include "../../xrEngine/GameMtlLib.h"
#include "../../xrEngine/igame_level.h"
#include "../../xrCDB/xr_area.h"
#include "../../xrCore/GammaWorld.h"
#include <d3dcompiler.h>
#include <string>
#include <vector>

namespace GammaSmoke
{
float amount = 1.f;

namespace
{
constexpr int X = 64, Y = 32, Z = 64, Brick = 8, Sources = 32;
constexpr float Cell = .5f;

struct Kind
{
	std::string part; // of the name of a particle effect
	float much, spread;
	bool flows; // all the time it plays, not once
};
std::vector<Kind> kinds;
float leaves = 100, leavesOpen = 5, spreading = .8f, rising = .35f;
bool loaded = false;

struct Constants
{
	int corner[4];
	Fvector4 step, wind, cover, source[Sources], rate[Sources];
};

struct Source
{
	Fvector place;
	float much, spread;
};
std::vector<Source> waiting;
xrCriticalSection guard;
u32 lastSource = 0;
bool smoky = false;

struct Gpu
{
	ID3D11ComputeShader* shader = nullptr;
	ID3D11Buffer* constants = nullptr;
	ID3D11Texture3D *smoke[2] = {}, *walls = nullptr;
	ID3D11UnorderedAccessView* write[2] = {};
	ID3D11ShaderResourceView *read[2] = {}, *wallsRead = nullptr;
	bool tried = false, ready = false;
} gpu;
u32 turn = 0;
int corner[3] = {};

struct Place
{
	int at[3] = {INT_MIN, 0, 0};
	bool known = false;
} bricks[X / Brick][Y / Brick][Z / Brick];

void load()
{
	if (loaded) return;
	loaded = true;
	string_path path;
	FS.update_path(path, "$game_config$", "gamma_ray\\smoke.ltx");
	if (!FS.exist(path))
	{
		Msg("! GRE smoke: no table %s", path);
		return;
	}
	CInifile ini(path);
	auto number = [&](LPCSTR k, float& v) { if (ini.line_exist("smoke", k)) v = _max(ini.r_float("smoke", k), .01f); };
	number("stays", leaves);
	number("stays_outside", leavesOpen);
	number("spreads", spreading);
	number("rises", rising);
	for (LPCSTR s : {"once", "always"})
		if (ini.section_exist(s))
			for (const auto& line : ini.r_section(s).Data)
			{
				Kind k;
				k.part = *line.first;
				k.flows = s[0] == 'a';
				if (line.second.size() && sscanf(*line.second, "%f,%f", &k.much, &k.spread) == 2) kinds.push_back(k);
				else Msg("! GRE smoke: cannot read %s", *line.first);
			}
	Msg("* GRE smoke: %u kinds of sources", u32(kinds.size()));
}

bool create()
{
	if (gpu.tried) return gpu.ready;
	gpu.tried = true;
	auto* d = HW.pDevice;
	ID3DBlob *code = nullptr, *errors = nullptr;
	bool ok = SUCCEEDED(D3DCompile(GammaSmokeCells, sizeof(GammaSmokeCells) - 1, "GammaSmoke", nullptr, nullptr, "smokeCS", "cs_5_0",
		D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code, &errors));
	if (!ok) Msg("! GRE smoke: %s", errors ? (LPCSTR)errors->GetBufferPointer() : "not compiled");
	ok = ok && SUCCEEDED(d->CreateComputeShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, &gpu.shader));
	_RELEASE(code);
	_RELEASE(errors);
	D3D11_BUFFER_DESC b = {sizeof(Constants), D3D11_USAGE_DYNAMIC, D3D11_BIND_CONSTANT_BUFFER, D3D11_CPU_ACCESS_WRITE, 0, 0};
	ok = ok && SUCCEEDED(d->CreateBuffer(&b, nullptr, &gpu.constants));
	D3D11_TEXTURE3D_DESC t = {u32(X), u32(Y), u32(Z), 1, DXGI_FORMAT_R16G16_FLOAT, D3D11_USAGE_DEFAULT,
		D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS, 0, 0};
	for (u32 i = 0; i < 2; ++i)
		ok = ok && SUCCEEDED(d->CreateTexture3D(&t, nullptr, &gpu.smoke[i])) &&
			SUCCEEDED(d->CreateUnorderedAccessView(gpu.smoke[i], nullptr, &gpu.write[i])) &&
			SUCCEEDED(d->CreateShaderResourceView(gpu.smoke[i], nullptr, &gpu.read[i]));
	t.Format = DXGI_FORMAT_R8_UINT;
	t.BindFlags = D3D11_BIND_SHADER_RESOURCE;
	ok = ok && SUCCEEDED(d->CreateTexture3D(&t, nullptr, &gpu.walls)) && SUCCEEDED(d->CreateShaderResourceView(gpu.walls, nullptr, &gpu.wallsRead));
	Msg("* GRE smoke: %s", ok ? "ready" : "refused by the video card");
	return gpu.ready = ok;
}

// Does the triangle touch a cube around zero with the given half side.
bool touches(const Fvector& a, const Fvector& b, const Fvector& c, float half)
{
	auto apart = [&](const Fvector& axis)
	{
		const float x = a.dotproduct(axis), y = b.dotproduct(axis), z = c.dotproduct(axis);
		const float reach = half * (_abs(axis.x) + _abs(axis.y) + _abs(axis.z));
		return _min(x, _min(y, z)) > reach || _max(x, _max(y, z)) < -reach;
	};
	Fvector e[3], n;
	e[0].sub(b, a);
	e[1].sub(c, b);
	e[2].sub(a, c);
	n.crossproduct(e[0], e[1]);
	if (apart(n)) return false;
	for (const Fvector& s : e)
		if (apart({0, -s.z, s.y}) || apart({s.z, 0, -s.x}) || apart({-s.y, s.x, 0})) return false;
	return true;
}

// Nets, bars and leaves let the smoke through, glass does not.
bool lets(u32 material)
{
	static std::vector<char> known;
	if (material >= known.size()) known.resize(material + 1, 2);
	char& k = known[material];
	if (k != 2) return k == 1;
	const SGameMtl* m = GMLib.GetMaterialByIdx(material);
	k = m && !strstr(*m->m_Name, "glass") && (m->Flags.test(SGameMtl::flPassable) || m->fVisTransparencyFactor > .3f) ? 1 : 0;
	if (k) Msg("* GRE smoke: goes through %s", *m->m_Name);
	return k == 1;
}

void upload(const int (&at)[3], const u8* cells)
{
	const u32 x = u32(at[0]) % (X / Brick) * Brick, y = u32(at[1]) % (Y / Brick) * Brick, z = u32(at[2]) % (Z / Brick) * Brick;
	const D3D11_BOX box = {x, y, z, x + Brick, y + Brick, z + Brick};
	HW.pContext->UpdateSubresource(gpu.walls, 0, &box, cells, Brick, Brick * Brick);
}

void measure(const int (&at)[3])
{
	static CDB::COLLIDER query;
	u8 cells[Brick * Brick * Brick] = {};
	const float side = Brick * Cell;
	const Fvector from = {at[0] * side, at[1] * side, at[2] * side};
	const Fvector half = {side / 2, side / 2, side / 2};
	query.box_options(0);
	query.box_query(g_pGameLevel->ObjectSpace.GetStaticModel(), Fvector().add(from, half), half);
	for (int i = 0; i < query.r_count(); ++i)
	{
		const CDB::RESULT& r = query.r_begin()[i];
		if (lets(r.material)) continue;
		Fvector v[3];
		int low[3], high[3];
		for (int k = 0; k < 3; ++k) v[k].sub(r.verts[k], from);
		for (int k = 0; k < 3; ++k)
		{
			low[k] = _max(iFloor(_min(v[0][k], _min(v[1][k], v[2][k])) / Cell), 0);
			high[k] = _min(iFloor(_max(v[0][k], _max(v[1][k], v[2][k])) / Cell), Brick - 1);
		}
		for (int z = low[2]; z <= high[2]; ++z)
			for (int y = low[1]; y <= high[1]; ++y)
				for (int x = low[0]; x <= high[0]; ++x)
				{
					u8& cell = cells[(z * Brick + y) * Brick + x];
					if (cell) continue;
					// Moved a little, or a wall right between two cells closes both or none.
					const Fvector m = {(x + .5f) * Cell - .013f, (y + .5f) * Cell - .013f, (z + .5f) * Cell - .013f};
					cell = touches(Fvector().sub(v[0], m), Fvector().sub(v[1], m), Fvector().sub(v[2], m), Cell * .5f);
				}
	}
	query.r_free();
	upload(at, cells);
}

void walls(const Fvector& eye)
{
	const float side = Brick * Cell;
	const int count[3] = {X / Brick, Y / Brick, Z / Brick};
	int middle[3] = {iFloor(eye.x / side + .5f), iFloor(eye.y / side + .5f), iFloor(eye.z / side + .5f)};
	int first[3];
	for (int k = 0; k < 3; ++k)
	{
		first[k] = middle[k] - count[k] / 2;
		corner[k] = first[k] * Brick;
	}
	struct Job { float far_; int at[3]; Place* place; };
	static std::vector<Job> jobs;
	jobs.clear();
	static u8 unknown[Brick * Brick * Brick];
	unknown[0] || (FillMemory(unknown, sizeof(unknown), 2), true);
	for (int x = 0; x < count[0]; ++x)
		for (int y = 0; y < count[1]; ++y)
			for (int z = 0; z < count[2]; ++z)
			{
				const int at[3] = {first[0] + x, first[1] + y, first[2] + z};
				Place& p = bricks[u32(at[0]) % count[0]][u32(at[1]) % count[1]][u32(at[2]) % count[2]];
				if (p.at[0] != at[0] || p.at[1] != at[1] || p.at[2] != at[2])
				{
					CopyMemory(p.at, at, sizeof(at));
					p.known = false;
					upload(at, unknown);
				}
				if (!p.known)
					jobs.push_back({Fvector().set((at[0] + .5f) * side, (at[1] + .5f) * side, (at[2] + .5f) * side).distance_to_sqr(eye), {at[0], at[1], at[2]}, &p});
			}
	if (jobs.empty()) return;
	std::sort(jobs.begin(), jobs.end(), [](const Job& l, const Job& r) { return l.far_ < r.far_; });
	CTimer time;
	time.Start();
	for (Job& j : jobs)
	{
		measure(j.at);
		j.place->known = true;
		if (time.GetElapsed_sec() > .0004f) break;
	}
}
}

int kind(const shared_str& effect)
{
	xrCriticalSectionGuard lock(guard);
	load();
	int best = -1;
	for (u32 i = 0; i < kinds.size(); ++i)
		if (effect.size() && strstr(*effect, kinds[i].part.c_str()) && (best < 0 || kinds[i].part.size() > kinds[best].part.size())) best = i;
	return best >= 0 && kinds[best].much > 0 ? best : -1;
}

void burn(int number, const Fvector& place, float seconds, bool started)
{
	if (number < 0 || amount <= 0 || !GammaWorld::active()) return;
	const Kind& k = kinds[number];
	if ((!k.flows && !started) || place.distance_to_sqr(Device.vCameraPosition) > 20 * 20) return;
	xrCriticalSectionGuard lock(guard);
	waiting.push_back({place, k.flows ? k.much * seconds : k.much, k.spread});
}

void step(float wind_x, float wind_z)
{
	std::vector<Source> sources;
	{
		xrCriticalSectionGuard lock(guard);
		sources.swap(waiting);
	}
	if (amount <= 0 || !g_pGameLevel || !GammaWorld::active() || !create())
	{
		smoky = false;
		return;
	}
	if (!sources.empty()) lastSource = Device.dwTimeGlobal;
	else if (!smoky) return;
	GammaFrameLog::mark("smoke");
	if (!smoky)
	{
		const float none[4] = {};
		for (auto* w : gpu.write) HW.pContext->ClearUnorderedAccessViewFloat(w, none);
	}
	// After so long nothing of it can be seen.
	smoky = Device.dwTimeGlobal - lastSource < u32(leaves * 5000);
	walls(Device.vCameraPosition);

	const float dt = _min(Device.fTimeDelta, 1 / 20.f);
	Constants c;
	ZeroMemory(&c, sizeof(c));
	CopyMemory(c.corner, corner, sizeof(corner));
	const Fvector zero = {corner[0] * Cell, corner[1] * Cell, corner[2] * Cell};
	c.step.set(_min(spreading * dt / (Cell * Cell), .14f), _min(rising * dt / Cell, .1f), expf(-dt / leaves), expf(-dt / leavesOpen));
	auto share = [&](float v) { return clampr(v * dt / Cell, -.2f, .2f); };
	ID3D11ShaderResourceView* cover[2] = {};
	Fvector at;
	const bool known = GammaAir::cover(cover, at);
	c.cover.set(at.x - zero.x, at.z - zero.z, at.y - zero.y, 0);
	std::sort(sources.begin(), sources.end(), [](const Source& l, const Source& r) { return l.much > r.much; });
	const int count = _min(int(sources.size()), Sources);
	for (int i = 0; i < count; ++i)
	{
		const Source& s = sources[i];
		const float spread = _max(s.spread, Cell * .8f);
		c.source[i].set(s.place.x - zero.x, s.place.y - zero.y, s.place.z - zero.z, spread);
		c.rate[i].set(amount * s.much / (15.75f * spread * spread * spread), 0, 0, 0);
	}
	c.wind.set(share(wind_x), share(wind_z), float(count), known);

	auto* x = HW.pContext;
	D3D11_MAPPED_SUBRESOURCE map;
	if (FAILED(x->Map(gpu.constants, 0, D3D11_MAP_WRITE_DISCARD, 0, &map))) return;
	CopyMemory(map.pData, &c, sizeof(c));
	x->Unmap(gpu.constants, 0);
	++turn;
	ID3D11ComputeShader* before = nullptr;
	x->CSGetShader(&before, nullptr, nullptr);
	ID3D11ShaderResourceView *views[] = {gpu.read[~turn & 1], gpu.wallsRead, cover[0]}, *empty[3] = {};
	ID3D11UnorderedAccessView* none = nullptr;
	x->CSSetShader(gpu.shader, nullptr, 0);
	x->CSSetConstantBuffers(0, 1, &gpu.constants);
	x->CSSetShaderResources(0, 3, views);
	x->CSSetUnorderedAccessViews(0, 1, &gpu.write[turn & 1], nullptr);
	x->Dispatch(X / 8, Y / 8, Z / 8);
	x->CSSetUnorderedAccessViews(0, 1, &none, nullptr);
	x->CSSetShaderResources(0, 3, empty);
	x->CSSetShader(before, nullptr, 0);
	_RELEASE(before);

	static u32 told = 0, all = 0;
	static float much = 0;
	all += sources.size();
	for (const Source& s : sources) much += s.much;
	if (GammaFrameLog::period && Device.dwTimeGlobal - told > u32(GammaFrameLog::period) * 1000)
	{
		told = Device.dwTimeGlobal;
		Msg("GRE smoke: %u sources gave %.2f", all, much);
		all = 0;
		much = 0;
	}
}

ID3D11ShaderResourceView* view(Fvector& from)
{
	from.set(corner[0] * Cell, corner[1] * Cell, corner[2] * Cell);
	return smoky && gpu.ready ? gpu.read[turn & 1] : nullptr;
}

void close()
{
	_RELEASE(gpu.shader);
	_RELEASE(gpu.constants);
	for (u32 i = 0; i < 2; ++i)
	{
		_RELEASE(gpu.write[i]);
		_RELEASE(gpu.read[i]);
		_RELEASE(gpu.smoke[i]);
	}
	_RELEASE(gpu.wallsRead);
	_RELEASE(gpu.walls);
	gpu.tried = gpu.ready = false;
	smoky = false;
	for (auto& a : bricks) for (auto& b : a) for (Place& p : b) p = Place();
}
}
