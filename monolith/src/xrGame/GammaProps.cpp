#include "stdafx.h"
#pragma hdrstop
#include "GammaProps.h"
#include "Level.h"
#include "level_sounds.h"
#include "ParticlesObject.h"
#include "../xrCDB/GammaCollision.h"
#include "../xrEngine/PS_instance.h"
#include "../xrEngine/IGame_Persistent.h"
#include "../Include/xrRender/Kinematics.h"
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace GammaProps
{
namespace
{
// A still model: only its picture, the walls of all of them stand in one page of the collision
class Model : public ISpatial, public IRenderable
{
public:
	std::vector<Fvector> verts;
	std::vector<CDB::TRI> tris;

	Model(IRenderVisual* visual, const Fmatrix& place) : ISpatial(g_SpatialSpace)
	{
		spatial.type |= STYPE_RENDERABLE;
		renderable.visual = visual;
		renderable.xform = place;
		if (auto* bones = PKinematics(visual)) bones->CalculateBones_Invalidate(), bones->CalculateBones(TRUE);
		const auto& vis = visual->getVisData();
		place.transform_tiny(spatial.sphere.P, vis.sphere.P);
		spatial.sphere.R = vis.sphere.R * _max(place.i.magnitude(), _max(place.j.magnitude(), place.k.magnitude()));
		spatial_register();
	}
	virtual ~Model() { spatial_unregister(); }
	virtual void renderable_Render()
	{
		::Render->set_Transform(&renderable.xform);
		::Render->add_Visual(renderable.visual);
	}
	virtual BOOL renderable_ShadowGenerate() { return TRUE; }
	virtual BOOL renderable_ShadowReceive() { return TRUE; }
	virtual IRenderable* dcast_Renderable() { return this; }
};

std::map<std::string, SStaticSound> sounds;
std::map<std::string, CParticlesObject*> effects;
std::map<std::string, std::unique_ptr<Model>> models;
bool walls = false;

std::vector<u8> bytes(LPCSTR hex)
{
	std::vector<u8> out;
	auto digit = [](char c) { return c <= '9' ? c - '0' : (c | 32) - 'a' + 10; };
	for (; hex[0] && hex[1]; hex += 2) out.push_back(u8(digit(hex[0]) << 4 | digit(hex[1])));
	return out;
}

// The sector of the level under a place: walls without one break the search of the room
u32 sector(const Fvector& p, float up)
{
	collide::rq_result hit;
	const Fvector from = {p.x, p.y + up + 1.f, p.z};
	for (const float side : {-1.f, 1.f})
		if (Level().ObjectSpace.RayPick(from, Fvector().set(0, side, 0), 500.f, collide::rqtStatic, hit, nullptr) && !hit.O)
			return Level().ObjectSpace.GetStaticTris()[hit.element].sector;
	return Level().ObjectSpace.GetStaticTris()[0].sector;
}

Model* make(LPCSTR path, std::vector<u8>& data, const Fmatrix& place)
{
	if (data.empty()) return nullptr;
	IReader in(data.data(), int(data.size()));
	auto* visual = ::Render->model_Create(path, &in);
	if (!visual) return nullptr;
	auto* model = new Model(visual, place);
	IReader again(data.data(), int(data.size()));
	if (IReader* c = again.open_chunk(0x47524543)) // walls, written by the editor after the picture
	{
		model->verts.resize(c->r_u32());
		c->r(model->verts.data(), int(model->verts.size() * sizeof(Fvector)));
		for (auto& v : model->verts) place.transform_tiny(v);
		model->tris.resize(c->r_u32());
		c->r(model->tris.data(), int(model->tris.size() * sizeof(CDB::TRI)));
		c->close();
		g_pGameLevel->Load_GameSpecific_CFORM(model->tris.data(), u32(model->tris.size()));
		const u32 room = sector(model->spatial.sphere.P, model->spatial.sphere.R);
		for (auto& t : model->tris) t.sector = room;
	}
	return model;
}

Model* load(LPCSTR path, const Fmatrix& place)
{
	string_path own;
	if (!strchr(path, ':')) // of a finished game or a mod
	{
		FS.update_path(own, "$game_meshes$", path);
		IReader* in = FS.exist(own) ? FS.r_open(own) : nullptr;
		if (!in) { Msg("! GRE scene: no file %s", path); return nullptr; }
		std::vector<u8> data(static_cast<u8*>(in->pointer()), static_cast<u8*>(in->pointer()) + in->length());
		FS.r_close(in);
		return make(path, data, place);
	}
	FILE* f = nullptr;
	if (fopen_s(&f, path, "rb") || !f) { Msg("! GRE scene: no file %s", path); return nullptr; }
	fseek(f, 0, SEEK_END);
	std::vector<u8> data(ftell(f));
	fseek(f, 0, SEEK_SET);
	const bool whole = fread(data.data(), 1, data.size(), f) == data.size();
	fclose(f);
	return whole ? make(path, data, place) : nullptr;
}
}

bool put(LPCSTR kind, LPCSTR name, LPCSTR hex)
{
	if (!g_pGameLevel || !Level().bReady) return false;
	auto data = bytes(hex);
	const std::string key = name;
	IReader in(data.data(), int(data.size()));
	if (!xr_strcmp(kind, "sound"))
	{
		const auto old = sounds.find(key);
		if (old != sounds.end()) { old->second.m_Source.destroy(); sounds.erase(old); }
		if (!data.empty()) sounds[key].Load(in);
		return true;
	}
	if (!xr_strcmp(kind, "effect"))
	{
		const auto old = effects.find(key);
		if (old != effects.end()) { CParticlesObject::Destroy(old->second); effects.erase(old); }
		if (data.empty()) return true;
		string256 ref;
		Fmatrix place;
		in.r_u16();
		in.r_stringZ(ref, sizeof(ref));
		in.r(&place, sizeof(place));
		place.c.y += .01f;
		auto* effect = CParticlesObject::Create(ref, FALSE, false);
		effect->UpdateParent(place, Fvector().set(0, 0, 0));
		effect->Play(false);
		effects[key] = effect;
		return true;
	}
	if (!xr_strcmp(kind, "model"))
	{
		if (models.erase(key)) walls = true;
		if (data.empty()) return true;
		string_path path;
		Fmatrix place;
		in.r_stringZ(path, sizeof(path));
		in.r(&place, sizeof(place));
		auto* model = load(path, place);
		if (!model) return false;
		models[key].reset(model);
		walls = true;
		return true;
	}
	if (data.size() < sizeof(Fvector)) return false;
	Fvector p;
	in.r_fvector3(p);
	return Level().silence(!xr_strcmp(kind, "-sound"), p);
}

void frame()
{
	if (!g_pGameLevel || !Level().bReady) return;
	if (walls)
	{
		walls = false;
		std::vector<Fvector> verts;
		std::vector<CDB::TRI> tris;
		for (auto& [name, m] : models)
		{
			const u32 first = u32(verts.size());
			verts.insert(verts.end(), m->verts.begin(), m->verts.end());
			for (auto t : m->tris)
			{
				for (auto& v : t.verts) v += first;
				tris.push_back(t);
			}
		}
		if (!GammaCollision::spare(verts, tris)) Msg("! GRE scene: too many walls, build the level");
	}
	if (Device.Paused() || Device.dwPrecacheFrame) return;
	for (auto& [name, s] : sounds) s.Update(Level().GetGameDayTimeMS(), Device.dwTimeGlobal);
}

void clear()
{
	for (auto& [name, s] : sounds) s.m_Source.destroy();
	for (auto& [name, e] : effects) CParticlesObject::Destroy(e);
	sounds.clear();
	effects.clear();
	models.clear();
	walls = false;
}
}
