#include "stdafx.h"
#pragma hdrstop
#include "xrCDB.h"
#include "GammaCollision.h"
#include "Opcode.h"
#include "../xrEngine/xrLevel.h"
#include <atomic>
#include <memory>
#include <thread>
#include <vector>

namespace Opcode
{
#include "OPC_TreeBuilders.h"
extern std::atomic<int> gWaiting;
}
using namespace Opcode;

namespace GammaCollision
{
u32 changed = 0;
namespace
{
constexpr float Near = 300.f; // metres to a location when its collision is read
constexpr float Far = 550.f; // and when it is given up
constexpr float Must = 60.f; // closer than this the game waits for it
constexpr u32 Hold = 5000; // ms before the memory really goes, for whoever still looks at a triangle

enum State { Empty, Loading, Built, Ready, Leaving };

struct Page
{
	std::atomic<int> state{Empty};
	OPCODE_Model* tree = nullptr;
	std::thread reader;
	u32 left = 0, began = 0, took = 0, file = 0, tidy = 0;
};

CDB::MODEL* model = nullptr;
CDB::build_callback* callback = nullptr;
std::vector<std::unique_ptr<Page>> pages;
Fvector next; // where the player is about to appear
u32 until = 0; // and till when it counts like the camera

// Four places for the walls of the editor, used in turn: somebody may still look at the last ones
constexpr u32 SpareVerts = 1 << 20, SpareTris = 1 << 20, Spares = 4;
struct Old { OPCODE_Model* tree; u32 when; };
std::vector<Old> old;
OPCODE_Model *whole = nullptr, *extra = nullptr;
u32 sparePage = 0, spareVerts = 0, spareTris = 0, turn = 0;

template <typename T>
void commit(T* from, u32 count)
{
	R_ASSERT2(VirtualAlloc(from, count * sizeof(T), MEM_COMMIT, PAGE_READWRITE), "No memory for collision");
}

template <typename T>
void decommit(T* from, u32 count)
{
	// Pages at the ends may belong to the neighbours too.
	const size_t page = 4096, a = (size_t(from) + page - 1) & ~(page - 1), b = size_t(from + count) & ~(page - 1);
	if (b > a) VirtualFree((void*)a, b - a, MEM_DECOMMIT);
}

void read(u32 index)
{
	_initialize_cpu_thread();
	const auto& l = GammaWorld::locations[index];
	auto& page = *pages[index];
	IReader* file = GammaWorld::read(l, "level.cform");
	R_ASSERT2(file, l.name.c_str());
	hdrCFORM header;
	file->r(&header, sizeof(header));
	R_ASSERT(header.version == CFORM_CURRENT_VERSION);
	R_ASSERT2(header.vertcount == l.vertices && header.facecount == l.triangles,
	          "The list of the world does not match the location");

	Fvector* verts = model->get_verts() + l.firstVertex;
	CDB::TRI* tris = model->get_tris() + l.firstTriangle;
	commit(verts, l.vertices);
	commit(tris, l.triangles);
	file->r(verts, l.vertices * sizeof(Fvector));
	file->r(tris, l.triangles * sizeof(CDB::TRI));
	FS.r_close(file);
	page.file = GetTickCount() - page.began;
	callback(verts, l.vertices, tris, l.triangles, nullptr);
	for (u32 i = 0; i < l.vertices; ++i) verts[i].add(l.offset);

	std::vector<u32> kept; // number in the tree -> number in the world
	{
		std::vector<u32> indices;
		indices.reserve(size_t(l.triangles) * 3);
		kept.reserve(l.triangles);
		for (u32 i = 0; i < l.triangles; ++i)
		{
			auto& t = tris[i];
			if (l.triangle(i))
			{
				kept.push_back(i + l.firstTriangle);
				for (u32 v : t.verts) indices.push_back(v);
			}
			for (auto& v : t.verts) v += l.firstVertex;
			t.sector = l.sector(t.sector);
		}
		page.tidy = GetTickCount() - page.began;
		OPCODECREATE order;
		order.NbTris = u32(kept.size());
		order.NbVerts = l.vertices;
		order.Tris = (unsigned*)indices.data();
		order.Verts = (Point*)verts;
		order.Rules = SPLIT_COMPLETE | SPLIT_SPLATTERPOINTS | SPLIT_GEOMCENTER;
		order.NoLeaf = true;
		order.Quantized = false;
		page.tree = xr_new<OPCODE_Model>();
		R_ASSERT2(page.tree->Build(order), l.name.c_str());
	}

	// The tree speaks of triangles by their numbers in the whole world.
	auto* tree = (AABBNoLeafTree*)page.tree->GetTree();
	auto* nodes = const_cast<AABBNoLeafNode*>(tree->GetNodes());
	for (udword i = 0; i < tree->GetNbNodes(); ++i)
	{
		if (nodes[i].HasLeaf()) nodes[i].mData = size_t(kept[nodes[i].mData >> 1]) << 1 | 1;
		if (nodes[i].HasLeaf2()) nodes[i].mData2 = size_t(kept[nodes[i].mData2 >> 1]) << 1 | 1;
	}
	page.took = GetTickCount() - page.began;
	page.state = Built;
}

OPCODE_Model* grow(const std::vector<u32>& indices, const Fvector* verts, u32 vertCount, u32 first)
{
	OPCODECREATE order;
	order.NbTris = u32(indices.size() / 3);
	order.NbVerts = vertCount;
	order.Tris = (unsigned*)indices.data();
	order.Verts = (Point*)verts;
	order.Rules = SPLIT_COMPLETE | SPLIT_SPLATTERPOINTS | SPLIT_GEOMCENTER;
	order.NoLeaf = true;
	order.Quantized = false;
	auto* model_ = xr_new<OPCODE_Model>();
	R_ASSERT(model_->Build(order));
	auto* tree = (AABBNoLeafTree*)model_->GetTree();
	auto* nodes = const_cast<AABBNoLeafNode*>(tree->GetNodes());
	if (first) for (udword i = 0; i < tree->GetNbNodes(); ++i)
	{
		if (nodes[i].HasLeaf()) nodes[i].mData = ((nodes[i].mData >> 1) + first) << 1 | 1;
		if (nodes[i].HasLeaf2()) nodes[i].mData2 = ((nodes[i].mData2 >> 1) + first) << 1 | 1;
	}
	return model_;
}

void begin(u32 i)
{
	auto& p = *pages[i];
	p.state = Loading;
	p.began = GetTickCount();
	p.reader = std::thread(read, i);
}

void publish(u32 i)
{
	auto& p = *pages[i];
	++gWaiting;
	p.reader.join();
	--gWaiting;
	model->page(i, GammaWorld::locations[i].bounds, p.tree);
	p.state = Ready;
	++changed;
	Msg("* GRE collision: %s in %u ms (file %u, sorted %u), %u triangles", GammaWorld::locations[i].name.c_str(),
	    p.took, p.file, p.tidy, GammaWorld::locations[i].triangles);
}

void drop(u32 i)
{
	auto& p = *pages[i];
	const auto& l = GammaWorld::locations[i];
	xr_delete(p.tree);
	++changed;
	decommit(model->get_verts() + l.firstVertex, l.vertices);
	decommit(model->get_tris() + l.firstTriangle, l.triangles);
	p.state = Empty;
}
}

void open(CDB::MODEL& m, CDB::build_callback c)
{
	model = &m;
	callback = c;
	const auto& all = GammaWorld::locations;
	const auto& last = all.back();
	sparePage = u32(all.size());
	spareVerts = last.firstVertex + last.vertices;
	spareTris = last.firstTriangle + last.triangles;
	const u32 more = editable() ? Spares : 0;
	m.reserve(sparePage + (more ? 1 : 0), spareVerts + more * SpareVerts, spareTris + more * SpareTris);
	pages.clear();
	for (u32 i = 0; i < all.size(); ++i) pages.push_back(std::make_unique<Page>());
	update(GammaWorld::start);
	for (u32 i = 0; i < pages.size(); ++i)
		if (pages[i]->state == Loading || pages[i]->state == Built) publish(i);
}

bool editable()
{
	// Also a finished game or mod with a scene of the author in the big world
	string_path scene;
	static const bool key = !!strstr(Core.Params, "-gre_live") || !!FS.exist(scene, "$game_config$", "gre_scene.ltx");
	return key;
}

void single(CDB::MODEL& m, const Fvector* verts, u32 vertCount, const CDB::TRI* tris, u32 triCount, CDB::build_callback c)
{
	model = &m;
	sparePage = 1;
	spareVerts = vertCount;
	spareTris = triCount;
	m.reserve(2, vertCount + Spares * SpareVerts, triCount + Spares * SpareTris);
	commit(m.get_verts(), vertCount);
	commit(m.get_tris(), triCount);
	CopyMemory(m.get_verts(), verts, vertCount * sizeof(Fvector));
	CopyMemory(m.get_tris(), tris, triCount * sizeof(CDB::TRI));
	c(m.get_verts(), vertCount, m.get_tris(), triCount, nullptr);
	std::vector<u32> indices;
	indices.reserve(size_t(triCount) * 3);
	for (u32 i = 0; i < triCount; ++i) for (u32 v : m.get_tris()[i].verts) indices.push_back(v);
	Fbox box;
	box.invalidate();
	for (u32 i = 0; i < vertCount; ++i) box.modify(verts[i]);
	whole = grow(indices, m.get_verts(), vertCount, 0);
	m.page(0, box, whole);
}

bool spare(const std::vector<Fvector>& verts, const std::vector<CDB::TRI>& tris)
{
	if (!model || !editable() || verts.size() > SpareVerts || tris.size() > SpareTris) return false;
	const u32 now = GetTickCount();
	Fbox box;
	box.invalidate();
	auto* last = extra;
	extra = nullptr;
	if (tris.size() > 1)
	{
		turn = (turn + 1) % Spares;
		const u32 firstVertex = spareVerts + turn * SpareVerts, firstTriangle = spareTris + turn * SpareTris;
		Fvector* v = model->get_verts() + firstVertex;
		CDB::TRI* t = model->get_tris() + firstTriangle;
		commit(v, u32(verts.size()));
		commit(t, u32(tris.size()));
		CopyMemory(v, verts.data(), verts.size() * sizeof(Fvector));
		CopyMemory(t, tris.data(), tris.size() * sizeof(CDB::TRI));
		std::vector<u32> indices;
		indices.reserve(tris.size() * 3);
		for (u32 i = 0; i < tris.size(); ++i) for (auto& n : t[i].verts) { indices.push_back(n); n += firstVertex; }
		for (auto& p : verts) box.modify(p);
		box.grow(.01f);
		extra = grow(indices, v, u32(verts.size()), firstTriangle);
	}
	else box.set(Fvector().set(0, 0, 0), Fvector().set(0, 0, 0));
	model->page(sparePage, box, extra);
	++changed;
	if (last) old.push_back({last, now});
	while (!old.empty() && now - old.front().when > Hold) { xr_delete(old.front().tree); old.erase(old.begin()); }
	return true;
}

void update(const Fvector& eye)
{
	if (!model) return;
	const u32 now = GetTickCount();
	for (u32 i = 0; i < pages.size(); ++i)
	{
		auto& p = *pages[i];
		float away = GammaWorld::locations[i].distance(eye);
		if (now < until) away = _min(away, GammaWorld::locations[i].distance(next));
		if (p.state == Empty && away < Near) begin(i);
		if (p.state == Built || (p.state == Loading && away < Must)) publish(i);
		if (p.state == Ready && away > Far)
		{
			model->page(i, GammaWorld::locations[i].bounds, nullptr);
			p.state = Leaving;
			p.left = now;
		}
		if (p.state == Leaving)
		{
			if (away < Near)
			{
				model->page(i, GammaWorld::locations[i].bounds, p.tree);
				p.state = Ready;
				++changed;
			}
			else if (now - p.left > Hold) drop(i);
		}
	}
}

void arrive(const Fvector& there)
{
	next = there;
	until = GetTickCount() + 3000;
	// The first call begins to read, the second one waits for it.
	update(there);
	update(there);
}

void close()
{
	if (!model) return;
	for (auto& p : pages)
	{
		if (p->reader.joinable()) p->reader.join();
		xr_delete(p->tree);
	}
	pages.clear();
	for (auto& o : old) xr_delete(o.tree);
	old.clear();
	xr_delete(whole);
	xr_delete(extra);
	model = nullptr;
}
}
