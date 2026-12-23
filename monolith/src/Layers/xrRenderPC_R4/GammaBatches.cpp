#include "stdafx.h"
#pragma hdrstop
#include "GammaBatches.h"
#include "GammaGeometry.h"
#include "../xrRender/FVisual.h"
#include "../../xrEngine/fmesh.h"
#include <algorithm>
#include <vector>

extern float r_ssaGLOD_start, r_ssaGLOD_end;
static float calcLOD(float ssa, float R) { return _sqrt(clampr((ssa - r_ssaGLOD_end) / (r_ssaGLOD_start - r_ssaGLOD_end), 0.f, 1.f)); }

namespace GammaBatches
{
int enabled = 1;

namespace
{
struct Part
{
	u64 order; // chunk, then place in it
	u32 first, triangles, vertices;
};
std::vector<Part> parts;
std::vector<SGeometry*> chunks;
u32 list = 0;
}

bool draw(R_dsgraph::mapNormalItems& items)
{
	if (!enabled || items.size() < 2 || RCache.is_TessEnabled()) return false;
	for (const auto& i : items)
	{
		const u32 type = i.pVisual->Type;
		if (type != MT_NORMAL && type != MT_PROGRESSIVE) return false;
		const IRender_Mesh* mesh = static_cast<Fvisual*>(i.pVisual);
		if (!mesh->chunk) return false;
	}

	++list;
	parts.clear();
	chunks.clear();
	for (const auto& i : items) // the nearest first
	{
		Fvisual& v = *static_cast<Fvisual*>(i.pVisual);
		Fvisual::Piece p;
		v.piece(calcLOD(i.ssa, v.vis.sphere.R), p);
		GammaChunk& c = *p.mesh->chunk;
		if (c.list != list)
		{
			c.list = list;
			c.rank = u32(chunks.size());
			chunks.push_back(GammaGeometry::demand(c));
		}
		if (chunks[c.rank] && p.triangles) parts.push_back({u64(c.rank) << 32 | p.first, p.first, p.triangles, p.vertices});
	}
	std::sort(parts.begin(), parts.end(), [](const Part& a, const Part& b) { return a.order < b.order; });

	for (size_t i = 0; i < parts.size();)
	{
		const u32 chunk = u32(parts[i].order >> 32), first = parts[i].first;
		u32 triangles = 0, vertices = 0;
		do
		{
			triangles += parts[i].triangles;
			vertices += parts[i].vertices;
			++i;
		}
		while (i < parts.size() && parts[i].order == (u64(chunk) << 32 | (first + triangles * 3)));
		RCache.set_Geometry(chunks[chunk]);
		RCache.Render(D3DPT_TRIANGLELIST, 0, 0, vertices, first, triangles);
		RCache.stat.r.s_static.add(vertices);
	}
	return true;
}
}
