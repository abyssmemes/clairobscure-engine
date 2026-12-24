#include "stdafx.h"
#include "flod.h"
#include "../../xrCore/GammaWork.h"

#ifdef _EDITOR
#include "igame_persistent.h"
#include "environment.h"
#else
#include "../../xrEngine/igame_persistent.h"
#include "../../xrEngine/environment.h"
#endif

extern float r_ssaLOD_A;
extern float r_ssaLOD_B;

ICF bool pred_dot(const std::pair<float, u32>& _1, const std::pair<float, u32>& _2) { return _1.first < _2.first; }

void R_dsgraph_structure::r_dsgraph_render_lods(bool _setup_zb, bool _clear)
{
	if (_setup_zb) mapLOD.getLR(lstLODs); // front-to-back
	else mapLOD.getRL(lstLODs); // back-to-front
	if (lstLODs.empty()) return;

	// *** Fill VB and generate groups
	u32 shid = _setup_zb ? SE_R1_LMODELS : SE_R1_NORMAL_LQ;
	// Forests of several locations use several pictures. They write depth, so one draw per picture is enough.
	if (_setup_zb)
	{
		// The pictures are few: gather the trees of each one and keep their order.
		static xr_vector<std::pair<ShaderElement*, xr_vector<R_dsgraph::_LodItem>>> groups;
		u32 last = 0;
		for (auto& g : groups) g.second.clear_not_free();
		for (const auto& item : lstLODs)
		{
			ShaderElement* e = item.pVisual->shader->E[shid]._get();
			if (last >= groups.size() || groups[last].first != e)
			{
				for (last = 0; last < groups.size() && groups[last].first != e; ++last);
				if (last == groups.size())
				{
					groups.push_back(std::make_pair(e, xr_vector<R_dsgraph::_LodItem>()));
				}
			}
			groups[last].second.push_back(item);
		}
		lstLODs.clear();
		for (const auto& g : groups) lstLODs.insert(lstLODs.end(), g.second.begin(), g.second.end());
		if (groups.size() > 256) groups.clear();
	}
	FLOD* firstV = (FLOD*)lstLODs[0].pVisual;
	ref_selement cur_S = firstV->shader->E[shid];
	float ssaRange = r_ssaLOD_A - r_ssaLOD_B;
	if (ssaRange < EPS_S) ssaRange = EPS_S;

	const u32 uiVertexPerImposter = 4;
	const u32 uiImpostersFit = RCache.Vertex.GetSize()
		/ (firstV->geom->vb_stride * uiVertexPerImposter);

	//Msg						("dbg_lods: shid[%d],firstV[%X]",shid,u32((void*)firstV));
	//Msg						("dbg_lods: shader[%X]",u32((void*)firstV->shader._get()));
	//Msg						("dbg_lods: shader_E[%X]",u32((void*)cur_S._get()));

	for (u32 i = 0; i < lstLODs.size();)
	{
		const u32 first = i;
		cur_S = lstLODs[first].pVisual->shader->E[shid];
		const u32 iBatchSize = _min(lstLODs.size() - i, uiImpostersFit);
		int cur_count = 0;
		u32 vOffset;
		FLOD::_hw* V = (FLOD::_hw*)RCache.Vertex.Lock(iBatchSize * uiVertexPerImposter, firstV->geom->vb_stride,
		                                              vOffset);

		for (u32 j = 0; j < iBatchSize; ++j, ++i)
		{
			// sort out redundancy
			R_dsgraph::_LodItem& P = lstLODs[i];
#if RENDER==R_R4
			if (j && P.pVisual->shader == lstLODs[i - 1].pVisual->shader)
			{
				cur_count++;
				continue;
			}
#endif
			if (P.pVisual->shader->E[shid] == cur_S) cur_count++;
			else
			{
				lstLODgroups.push_back(cur_count);
				cur_S = P.pVisual->shader->E[shid];
				cur_count = 1;
			}
#if RENDER==R_R4
		}
		constexpr u32 Piece = 256;
		FLOD::_hw* const all = V;
		GammaWork::parallel((iBatchSize + Piece - 1) / Piece, [&](u32 piece)
		{
		for (u32 j = piece * Piece; j < _min(iBatchSize, (piece + 1) * Piece); ++j)
		{
			R_dsgraph::_LodItem& P = lstLODs[first + j];
			FLOD::_hw* V = all + j * uiVertexPerImposter;
#endif

			// calculate alpha
			float ssaDiff = P.ssa - r_ssaLOD_B;
			float scale = ssaDiff / ssaRange;
			int iA = iFloor((1 - scale) * 255.f);
			u32 uA = u32(clampr(iA, 0, 255));

			// calculate direction and shift
			FLOD* lodV = (FLOD*)P.pVisual;
			Fvector Ldir, shift;
			Ldir.sub(lodV->vis.sphere.P, Device.vCameraPosition).normalize();
			shift.mul(Ldir, -.5f * lodV->vis.sphere.R);

			// gen geometry
			FLOD::_face* facets = lodV->facets;
			svector<std::pair<float, u32>, 8> selector;
			for (u32 s = 0; s < 8; s++) selector.push_back(mk_pair(Ldir.dotproduct(facets[s].N), s));
			std::sort(selector.begin(), selector.end(), pred_dot);

			float dot_best = selector[selector.size() - 1].first;
			float dot_next = selector[selector.size() - 2].first;
			float dot_next_2 = selector[selector.size() - 3].first;
			u32 id_best = selector[selector.size() - 1].second;
			u32 id_next = selector[selector.size() - 2].second;

			// Now we have two "best" planes, calculate factor, and approx normal
			float fA = dot_best, fB = dot_next, fC = dot_next_2;
			float alpha = 0.5f + 0.5f * (1 - (fB - fC) / (fA - fC));
			int iF = iFloor(alpha * 255.5f);
			u32 uF = u32(clampr(iF, 0, 255));

			// Fill VB
			FLOD::_face& FA = facets[id_best];
			FLOD::_face& FB = facets[id_next];
			static int vid [4] = {3, 0, 2, 1};
			for (u32 vit = 0; vit < 4; vit++)
			{
				int id = vid[vit];
				V->p0.add(FB.v[id].v, shift);
				V->p1.add(FA.v[id].v, shift);
				V->n0 = FB.N;
				V->n1 = FA.N;
				V->sun_af = color_rgba(FB.v[id].c_sun, FA.v[id].c_sun, uA, uF);
				V->t0 = FB.v[id].t;
				V->t1 = FA.v[id].t;
				V->rgbh0 = FB.v[id].c_rgb_hemi;
				V->rgbh1 = FA.v[id].c_rgb_hemi;
				V++;
			}
		}
#if RENDER==R_R4
		});
#endif
		lstLODgroups.push_back(cur_count);
		RCache.Vertex.Unlock(iBatchSize * uiVertexPerImposter, firstV->geom->vb_stride);

		// *** Render
		RCache.set_xform_world(Fidentity);
		for (u32 uiPass = 0; uiPass < SHADER_PASSES_MAX; ++uiPass)
		{
			int current = first;
			u32 vCurOffset = vOffset;

			for (u32 g = 0; g < lstLODgroups.size(); g++)
			{
				int p_count = lstLODgroups[g];
				u32 uiNumPasses = lstLODs[current].pVisual->shader->E[shid]->passes.size();
				if (uiPass < uiNumPasses)
				{
					RCache.set_Element(lstLODs[current].pVisual->shader->E[shid], uiPass);
					RCache.set_Geometry(firstV->geom);
					RCache.Render(D3DPT_TRIANGLELIST, vCurOffset, 0, 4 * p_count, 0, 2 * p_count);
				}
				RCache.stat.r.s_flora_lods.add(4 * p_count);
				current += p_count;
				vCurOffset += 4 * p_count;
			}
		}

		lstLODgroups.clear();
	}

	lstLODs.clear();

	if (_clear) mapLOD.clear();
}
