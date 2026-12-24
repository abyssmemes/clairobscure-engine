#include "stdafx.h"
#pragma hdrstop
#include "GammaCull.h"
#include "GammaOcclusion.h"
#include "../xrRender/FLOD.h"
#include "../xrRender/HOM.h"
#include "../../xrCore/GammaWork.h"
#include <unordered_map>
#include <vector>

extern int opt_static;
extern float r_ssaDISCARD, r_ssaLOD_A, r_ssaLOD_B;
extern Fvector4 o_optimize_static_l1_dist, o_optimize_static_l1_size, o_optimize_static_l2_dist, o_optimize_static_l2_size,
	o_optimize_static_l3_dist, o_optimize_static_l3_size, o_optimize_static_l4_dist, o_optimize_static_l4_size,
	o_optimize_static_l5_dist, o_optimize_static_l5_size;

namespace GammaCull
{
int enabled = 1;

namespace
{
constexpr u32 Grain = 1024; // nodes for one task

enum Kind : u8
{
	Leaf,
	Group,
	Lod,
	Other // particles and skeletons, the engine takes them itself
};
struct Node
{
	Fsphere sphere;
	Fbox box;
	u32 wait; // the frame of the next test for being hidden
	u32 next; // the node after the whole branch
	dxRender_Visual* visual;
	float lod;
	Kind kind;
	bool always; // stays however small and far it is
	u16 spare;
};
static_assert(sizeof(Node) == 64, "one line of the cache");
using Tree = std::vector<Node>;
std::unordered_map<dxRender_Visual*, Tree> trees;

struct Found
{
	dxRender_Visual* visual;
	float away, ssa;
	u32 planes;
	Kind kind;
};
struct Task
{
	u32 from, to, planes;
};
std::vector<Task> tasks;
std::vector<std::vector<Found>> found;

struct
{
	const CFrustum* frustum;
	Fvector eye;
	u32 frame;
	bool sizes;
	float radius[5], away[5]; // smaller than this and farther than this (squared) is not drawn
} now;

void build(Tree& tree, dxRender_Visual* v)
{
	const u32 at = u32(tree.size());
	Node n = {};
	n.sphere = v->vis.sphere;
	n.box = v->vis.box;
	n.visual = v;
	n.always = v->Type == MT_LOD || v->Type == MT_TREE_PM || v->Type == MT_TREE_ST || v->flags.test(IRenderVisualFlags::eIgnoreOptimization);
	const xr_vector<IRenderVisual*>* children = nullptr;
	switch (v->Type)
	{
	case MT_HIERRARHY:
		n.kind = Group;
		children = &((FHierrarhyVisual*)v)->children;
		break;
	case MT_LOD:
		n.kind = Lod;
		n.lod = ((FLOD*)v)->lod_factor;
		children = &((FLOD*)v)->children;
		break;
	case MT_PARTICLE_GROUP:
	case MT_SKELETON_ANIM:
	case MT_SKELETON_RIGID: n.kind = Other; break;
	default: n.kind = Leaf;
	}
	tree.push_back(n);
	if (children)
		for (IRenderVisual* c : *children) build(tree, (dxRender_Visual*)c);
	tree[at].next = u32(tree.size());
}

void prepare(const CFrustum& view)
{
	now.frustum = &view;
	now.eye = Device.vCameraPosition;
	now.frame = Device.dwFrame;
	now.sizes = opt_static >= 1;
	const Fvector4* size[5] = {&o_optimize_static_l1_size, &o_optimize_static_l2_size, &o_optimize_static_l3_size, &o_optimize_static_l4_size, &o_optimize_static_l5_size};
	const Fvector4* away[5] = {&o_optimize_static_l1_dist, &o_optimize_static_l2_dist, &o_optimize_static_l3_dist, &o_optimize_static_l4_dist, &o_optimize_static_l5_dist};
	const int level = opt_static >= 2 && opt_static <= 4 ? opt_static - 1 : 0;
	const float zoom = 67.f / Device.fFOV; // as GetDistFromCamera
	for (int i = 0; i < 5; ++i)
	{
		now.radius[i] = powf((&size[i]->x)[level] * .75f / PI, 1.f / 3.f);
		now.away[i] = _sqr((&away[i]->x)[level] * zoom);
	}
}

// The planes left to test are 0 when the parent is seen whole.
bool seen(Node& n, u32& planes)
{
	if (now.sizes && !n.always)
	{
		const float d = now.eye.distance_to_sqr(n.sphere.P);
		for (int i = 0; i < 5; ++i)
			if (n.sphere.R < now.radius[i] && d > now.away[i]) return false;
	}
	if (planes && now.frustum->testSAABB(n.sphere.P, n.sphere.R, n.box.data(), planes) == fcvNone) return false;
	if (now.frame < n.wait) return true;
	if (!RImplementation.HOM.visible(n.box) || GammaOcclusion::hidden(n.box)) return false;
	n.wait = now.frame + 10 + ((u32(uintptr_t(&n) >> 6) * 2654435761u ^ now.frame * 40503u) >> 16) % 15;
	return true;
}

void walk(Node* tree, u32 from, u32 to, u32 all, std::vector<Found>& out)
{
	for (u32 i = from; i < to; i = tree[i].next)
	{
		Node& n = tree[i];
		u32 planes = all;
		if (!seen(n, planes)) continue;
		if (n.kind == Group)
		{
			walk(tree, i + 1, n.next, planes, out);
			continue;
		}
		const float away = now.eye.distance_to_sqr(n.sphere.P) + EPS;
		float ssa = n.sphere.R / away;
		if (n.kind == Lod)
		{
			ssa *= n.lod;
			if (ssa < r_ssaLOD_A)
			{
				if (ssa < r_ssaDISCARD) continue;
				out.push_back({n.visual, away, ssa, 0, Lod});
			}
			if (ssa > r_ssaLOD_B) walk(tree, i + 1, n.next, 0, out);
			continue;
		}
		if (n.kind == Leaf && ssa <= r_ssaDISCARD) continue;
		out.push_back({n.visual, away, ssa, planes, n.kind});
	}
}

// Big branches are opened here, small ones go to the tasks in their order.
void split(Node* tree, u32 i, u32 planes)
{
	const u32 next = tree[i].next;
	if (tree[i].kind != Group || next - i <= Grain)
	{
		if (!tasks.empty())
		{
			Task& last = tasks.back();
			if (last.to == i && last.planes == planes && next - last.from <= Grain)
			{
				last.to = next;
				return;
			}
		}
		tasks.push_back({i, next, planes});
		return;
	}
	if (!seen(tree[i], planes)) return;
	for (u32 c = i + 1; c < next; c = tree[c].next) split(tree, c, planes);
}
}

void add(dxRender_Visual* root, const CFrustum& view)
{
	Tree& tree = trees[root];
	if (tree.empty())
	{
		build(tree, root);
		tree.shrink_to_fit();
		if (tree.size() > 10000) Msg("* GRE cull: %u visuals in one tree, %u MB", u32(tree.size()), u32(tree.size() * sizeof(Node) >> 20));
	}
	prepare(view);
	tasks.clear();
	split(tree.data(), 0, view.getMask());
	if (found.size() < tasks.size()) found.resize(tasks.size());
	const auto work = [&](u32 i)
	{
		found[i].clear();
		walk(tree.data(), tasks[i].from, tasks[i].to, tasks[i].planes, found[i]);
	};
	if (tasks.size() > 2) GammaWork::parallel(u32(tasks.size()), work);
	else for (u32 i = 0; i < tasks.size(); ++i) work(i);

	CRender& r = RImplementation;
	for (size_t t = 0; t < tasks.size(); ++t)
	{
		const std::vector<Found>& list = found[t];
		const size_t count = list.size();
		for (size_t i = 0; i < count; ++i)
		{
			if (i + 6 < count)
			{
				const char* ahead = (const char*)list[i + 6].visual;
				_mm_prefetch(ahead, _MM_HINT_T0);
				_mm_prefetch(ahead + 64, _MM_HINT_T0);
			}
			const Found& f = list[i];
			if (f.kind == Leaf) r.r_dsgraph_insert_static(f.visual);
			else if (f.kind == Lod)
			{
				auto* n = r.mapLOD.insertInAnyWay(f.away);
				n->val.ssa = f.ssa;
				n->val.pVisual = f.visual;
			}
			else if (f.planes) r.add_Static(f.visual, f.planes);
			else r.add_leafs_Static(f.visual);
		}
	}
}

void close()
{
	trees.clear();
	tasks.clear();
	found.clear();
}
}
