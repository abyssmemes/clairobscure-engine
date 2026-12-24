#include "stdafx.h"
#include "ISpatial.h"
#include "frustum.h"

extern Fvector c_spatial_offset[8];

// The tree of the whole world has tens of thousands of nodes scattered over the memory, and waiting for it took most of the time.
// So the work goes in rows: what the next step needs is asked for beforehand.
void ISpatial_DB::q_frustum(xr_vector<ISpatial*>& R, u32 _o, u32 _mask, const CFrustum& _frustum)
{
	struct Branch
	{
		ISpatial_NODE* node;
		Fvector centre;
		float radius;
		u32 planes;
	};
	struct Thing
	{
		ISpatial* it;
		u32 planes;
	};
	static xr_vector<Branch> branches, filled; // guarded by cs
	static xr_vector<Thing> things;
	auto soon = [](const void* place) { _mm_prefetch(static_cast<const char*>(place), _MM_HINT_T0); };

	cs.Enter();
	CFrustum& frustum = const_cast<CFrustum&>(_frustum);
	q_result = &R;
	R.clear_not_free();
	branches.clear();
	filled.clear();
	things.clear();
	if (m_root) branches.push_back({m_root, m_center, m_bounds, _frustum.getMask()});
	for (u32 i = 0; i < branches.size(); ++i)
	{
		Branch b = branches[i];
		const float reach = 2 * b.radius;
		Fbox box;
		box.set(b.centre.x - reach, b.centre.y - reach, b.centre.z - reach, b.centre.x + reach, b.centre.y + reach, b.centre.z + reach);
		if (fcvNone == frustum.testAABB(box.data(), b.planes)) continue;
		if (!b.node->items.empty())
		{
			soon(&b.node->items.front());
			filled.push_back(b);
		}
		const float half = b.radius / 2;
		for (u32 octant = 0; octant < 8; ++octant)
		{
			ISpatial_NODE* child = b.node->children[octant];
			if (!child) continue;
			soon(child);
			soon(reinterpret_cast<const u8*>(child) + 64);
			Fvector centre;
			centre.mad(b.centre, c_spatial_offset[octant], half);
			branches.push_back({child, centre, half, b.planes});
		}
	}
	for (const Branch& b : filled)
		for (ISpatial* it : b.node->items)
		{
			soon(&it->spatial.type);
			things.push_back({it, b.planes});
		}
	for (Thing& thing : things)
	{
		const auto& spatial = thing.it->spatial;
		if (0 == (spatial.type & _mask)) continue;
		Fvector place = spatial.sphere.P;
		if (fcvNone != frustum.testSphere(place, spatial.sphere.R, thing.planes)) R.push_back(thing.it);
	}
	cs.Leave();
}
