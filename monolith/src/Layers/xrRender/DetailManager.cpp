// DetailManager.cpp: implementation of the CDetailManager class.
//
//////////////////////////////////////////////////////////////////////

#include "stdafx.h"
#pragma hdrstop
#include "../../xrCore/GammaSampler.h"

#include "DetailManager.h"
#include "cl_intersect.h"
#if RENDER==R_R4
#include "../xrRenderPC_R4/GammaOcclusion.h"
#include "../xrRenderPC_R4/GammaMeadow.h"
#endif

#ifdef _EDITOR
#	include "ESceneClassList.h"
#	include "Scene.h"
#	include "SceneObject.h"
#	include "igame_persistent.h"
#	include "environment.h"
#else
#	include "../../xrEngine/igame_persistent.h"
#	include "../../xrEngine/environment.h"
#   include <xmmintrin.h>
#endif


const float dbgOffset = 0.f;
const int dbgItems = 128;

//--------------------------------------------------- Decompression
static int magic4x4[4][4] =
{
	{0, 14, 3, 13},
	{11, 5, 8, 6},
	{12, 2, 15, 1},
	{7, 9, 4, 10}
};

void bwdithermap(int levels, int magic[16][16])
{
	/* Get size of each step */
	float N = 255.0f / (levels - 1);

	/*
	* Expand 4x4 dither pattern to 16x16.  4x4 leaves obvious patterning,
	* and doesn't give us full intensity range (only 17 sublevels).
	*
	* magicfact is (N - 1)/16 so that we get numbers in the matrix from 0 to
	* N - 1: mod N gives numbers in 0 to N - 1, don't ever want all
	* pixels incremented to the next level (this is reserved for the
	* pixel value with mod N == 0 at the next level).
	*/

	float magicfact = (N - 1) / 16;
	for (int i = 0; i < 4; i++)
		for (int j = 0; j < 4; j++)
			for (int k = 0; k < 4; k++)
				for (int l = 0; l < 4; l++)
					magic[4 * k + i][4 * l + j] =
						(int)(0.5 + magic4x4[i][j] * magicfact +
							(magic4x4[k][l] / 16.) * magicfact);
}

//--------------------------------------------------- Decompression

void CDetailManager::SSwingValue::lerp(const SSwingValue& A, const SSwingValue& B, float f)
{
	float fi = 1.f - f;
	amp1 = fi * A.amp1 + f * B.amp1;
	amp2 = fi * A.amp2 + f * B.amp2;
	rot1 = fi * A.rot1 + f * B.rot1;
	rot2 = fi * A.rot2 + f * B.rot2;
	speed = fi * A.speed + f * B.speed;
}

//---------------------------------------------------

//////////////////////////////////////////////////////////////////////
// Construction/Destruction
//////////////////////////////////////////////////////////////////////

CDetailManager::CDetailManager()
{
	dtFS = 0;
	dtSlots = 0;
	m_location = -1;
	m_shift.set(0, 0, 0);
	soft_Geom = 0;
	hw_Geom = 0;
	hw_BatchSize = 0;
	hw_VB = 0;
	hw_IB = 0;
	m_time_rot_1 = 0;
	m_time_rot_2 = 0;
	m_time_pos = 0;
	m_global_time_old = 0;

#ifdef DETAIL_RADIUS
	// KD: variable detail radius
	dm_size = dm_current_size;
	dm_cache_line = dm_current_cache_line;
	dm_cache1_line = dm_current_cache1_line;
	dm_cache_size = dm_current_cache_size;
	dm_fade = dm_current_fade;
	ps_r__Detail_density = ps_current_detail_density;
	ps_r__Detail_height = ps_current_detail_height;
	cache_level1 = (CacheSlot1**)Memory.mem_alloc(dm_cache1_line * sizeof(CacheSlot1*)
#ifdef USE_MEMORY_MONITOR
        , "CDetailManager::cache_level1"
#endif
	);
	for (u32 i = 0; i < dm_cache1_line; ++i)
	{
		cache_level1[i] = (CacheSlot1*)Memory.mem_alloc(dm_cache1_line * sizeof(CacheSlot1)
#ifdef USE_MEMORY_MONITOR
            , "CDetailManager::cache_level1 " + i
#endif
		);
		for (u32 j = 0; j < dm_cache1_line; ++j)
			new(&(cache_level1[i][j])) CacheSlot1();
	}

	cache = (Slot***)Memory.mem_alloc(dm_cache_line * sizeof(Slot**)
#ifdef USE_MEMORY_MONITOR
        , "CDetailManager::cache"
#endif
	);
	for (u32 i = 0; i < dm_cache_line; ++i)
		cache[i] = (Slot**)Memory.mem_alloc(dm_cache_line * sizeof(Slot*)
#ifdef USE_MEMORY_MONITOR
        , "CDetailManager::cache " + i
#endif
		);

	cache_pool = (Slot *)Memory.mem_alloc(dm_cache_size * sizeof(Slot)
#ifdef USE_MEMORY_MONITOR
        , "CDetailManager::cache_pool"
#endif
	);
	for (u32 i = 0; i < dm_cache_size; ++i)
		new(&(cache_pool[i])) Slot();
	/*
	CacheSlot1 						cache_level1[dm_cache1_line][dm_cache1_line];
	Slot*							cache		[dm_cache_line][dm_cache_line];	// grid-cache itself
	Slot							cache_pool	[dm_cache_size];				// just memory for slots */
#endif
}

CDetailManager::~CDetailManager()
{
	if (dtFS)
	{
		FS.r_close(dtFS);
		dtFS = 0;
	}
#ifdef DETAIL_RADIUS
	for (u32 i = 0; i < dm_cache_size; ++i)
		cache_pool[i].~Slot();
	Memory.mem_free(cache_pool);

	for (u32 i = 0; i < dm_cache_line; ++i)
		Memory.mem_free(cache[i]);
	Memory.mem_free(cache);

	for (u32 i = 0; i < dm_cache1_line; ++i)
	{
		for (u32 j = 0; j < dm_cache1_line; ++j)
			cache_level1[i][j].~CacheSlot1();
		Memory.mem_free(cache_level1[i]);
	}
	Memory.mem_free(cache_level1);
#endif
}

/*
*/
#ifndef _EDITOR

/*
void dump	(CDetailManager::vis_list& lst)
{
	for (int i=0; i<lst.size(); i++)
	{
		Msg("%8x / %8x / %8x",	lst[i]._M_start, lst[i]._M_finish, lst[i]._M_end_of_storage._M_data);
	}
}
*/
void CDetailManager::Load()
{
	if (!begin()) return;
	while (plant());
	finish();
}

bool CDetailManager::begin()
{
	reading = this;
	// Open file stream
	if (GammaWorld::active())
	{
		if (m_location < 0) m_location = nearest(GammaWorld::start);
		const auto& l = GammaWorld::locations[m_location];
		m_shift = l.offset;
		dtFS = GammaWorld::read(l, "level.details");
		if (!dtFS) return false;
	}
	else
	{
		if (!FS.exist("$level$", "level.details"))
		{
			dtFS = NULL;
			return false;
		}

		string_path fn;
		FS.update_path(fn, "$level$", "level.details");
		dtFS = FS.r_open(fn);
	}

	// Header
	dtFS->r_chunk_safe(0, &dtH, sizeof(dtH));
	R_ASSERT(dtH.version == DETAIL_VERSION);
	// Places of locations are multiples of a slot.
	dtH.offs_x -= iFloor(m_shift.x / dm_slot_size + .5f);
	dtH.offs_z -= iFloor(m_shift.z / dm_slot_size + .5f);

	// Models
	m_plants_file = dtFS->open_chunk(1);
	m_plants_read = 0;
	return true;
}

bool CDetailManager::plant()
{
	if (m_plants_read >= dtH.object_count) return false;
	reading = this;
	CDetail* dt = xr_new<CDetail>();
	IReader* S = m_plants_file->open_chunk(m_plants_read++);
	dt->Load(S);
	objects.push_back(dt);
	S->close();
	return true;
}

void CDetailManager::finish()
{
	m_plants_file->close();
	m_plants_file = nullptr;

	// Get pointer to database (slots)
	IReader* m_slots = dtFS->open_chunk(2);
	dtSlots = (DetailSlot*)m_slots->pointer();
	m_slots->close();

	// Initialize 'vis' and 'cache'
	for (u32 i = 0; i < 3; ++i) m_visibles[i].resize(objects.size());
	cache_Initialize();

	// Make dither matrix
	bwdithermap(2, dither);

	// Hardware specific optimizations
	if (UseVS()) hw_Load();
	else soft_Load();

	// swing desc
	// normal
	swing_desc[0].amp1 = pSettings->r_float("details", "swing_normal_amp1");
	swing_desc[0].amp2 = pSettings->r_float("details", "swing_normal_amp2");
	swing_desc[0].rot1 = pSettings->r_float("details", "swing_normal_rot1");
	swing_desc[0].rot2 = pSettings->r_float("details", "swing_normal_rot2");
	swing_desc[0].speed = pSettings->r_float("details", "swing_normal_speed");
	// fast
	swing_desc[1].amp1 = pSettings->r_float("details", "swing_fast_amp1");
	swing_desc[1].amp2 = pSettings->r_float("details", "swing_fast_amp2");
	swing_desc[1].rot1 = pSettings->r_float("details", "swing_fast_rot1");
	swing_desc[1].rot2 = pSettings->r_float("details", "swing_fast_rot2");
	swing_desc[1].speed = pSettings->r_float("details", "swing_fast_speed");
#if RENDER==R_R4
	GammaMeadow::load(*this, this == coming);
#endif
}
#endif
int CDetailManager::nearest(const Fvector& eye) const
{
	int best = 0;
	float away = flt_max;
	for (u32 i = 0; i < GammaWorld::locations.size(); ++i)
	{
		const auto& l = GammaWorld::locations[i];
		// The land carries the grass of the locations around too.
		if (GammaWorld::land && !l.land) continue;
		float d = l.distance(eye);
		if (d <= 0.f)
		{
			// Inside of two at once: the one with the nearer middle.
			const float x = (l.walk.min.x + l.walk.max.x) * .5f - eye.x, z = (l.walk.min.y + l.walk.max.y) * .5f - eye.z;
			d = -1.f / (1.f + _sqrt(x * x + z * z));
		}
		if (d < away) away = d, best = i;
	}
	return best;
}

CDetailManager* CDetailManager::beside = nullptr;
CDetailManager* CDetailManager::reading = nullptr;
CDetailManager* CDetailManager::coming = nullptr;

void CDetailManager::drop()
{
	if (coming)
	{
		coming->Unload();
		xr_delete(coming);
	}
	if (!beside) return;
	beside->Unload();
	xr_delete(beside);
}

void CDetailManager::take(CDetailManager*& now)
{
	CDetailManager* to = beside;
	to->m_frame_rendered = now->m_frame_rendered;
	to->m_frame_calc = 0;
	// The wind goes on and nothing grows anew.
	to->m_time_rot_1 = now->m_time_rot_1;
	to->m_time_rot_2 = now->m_time_rot_2;
	to->m_time_pos = now->m_time_pos;
	to->m_global_time_old = now->m_global_time_old;
	to->swing_current = now->swing_current;
	to->fade_distance = now->fade_distance;
	to->light_position = now->light_position;
	for (u32 i = 0; i < dm_cache_size; ++i)
	{
		to->cache_pool[i].hidden = false;
		to->cache_pool[i].frame = 0;
		for (auto& part : to->cache_pool[i].G)
			for (auto* item : part.items) item->alpha = item->alpha_target = 1.f;
	}
	beside = now;
	now = to;
}

void CDetailManager::follow(CDetailManager*& now, const Fvector& eye)
{
	if (!GammaWorld::active()) return;
	constexpr float Near = 60.f, Far = 90.f;
	const auto away = [&](int i) { return GammaWorld::locations[i].distance(eye); };
	const int here = now->m_location, to = now->nearest(eye);
	CDetailManager* used = now;
	used->MT.Enter();
	if (to != here && (!now->dtFS || away(here) > Near))
	{
		// A jump.
		drop();
		now->Unload();
		now->m_location = to;
		now->Load();
		now->m_frame_calc = 0;
		Msg("* GRE world: grass of %s", GammaWorld::locations[to].name.c_str());
	}
	else
	{
		int want = to;
		if (to == here)
		{
			want = -1;
			if (beside && away(beside->m_location) < Far) want = beside->m_location;
			else if (coming && away(coming->m_location) < Far) want = coming->m_location;
			else
			{
				float best = Near;
				for (u32 i = 0; i < GammaWorld::locations.size(); ++i)
				{
					if (int(i) == here || (GammaWorld::land && !GammaWorld::locations[i].land)) continue;
					const float d = away(i);
					if (d < best) best = d, want = i;
				}
			}
		}
		if (beside && beside->m_location != want || coming && coming->m_location != want) drop();
		if (want >= 0 && !beside)
		{
			GammaSampler::Part part("grass of a neighbour");
			static int bare = -1; // has no grass at all
			if (coming)
			{
				if (!coming->plant())
				{
					coming->finish();
					beside = coming;
					coming = nullptr;
				}
			}
			else if (want != bare)
			{
				coming = xr_new<CDetailManager>();
				coming->m_location = want;
				if (!coming->begin())
				{
					xr_delete(coming);
					bare = want;
				}
			}
		}
		if (beside && to == beside->m_location && beside->cache_cx == iFloor(eye.x / dm_slot_size + .5f) &&
			beside->cache_task.empty())
		{
			take(now);
			Msg("* GRE world: grass of %s, ready beforehand", GammaWorld::locations[to].name.c_str());
		}
	}
	used->MT.Leave();
}

void CDetailManager::Unload()
{
	if (!dtFS) return;
	if (m_plants_file) m_plants_file->close();
	m_plants_file = nullptr;
#if RENDER==R_R4
	GammaMeadow::unload(*this);
#endif
	cache_task.clear();
	for (u32 i = 0; i < dm_cache_size; ++i)
	{
		auto& slot = cache_pool[i];
		slot.type = stReady;
		slot.frame = 0;
		for (auto& part : slot.G)
			for (auto& list : part.r_items) list.clear();
	}
	if (UseVS()) hw_Unload();
	else soft_Unload();

	for (DetailIt it = objects.begin(); it != objects.end(); it++)
	{
		(*it)->Unload();
		xr_delete(*it);
	}
	objects.clear();
	m_visibles[0].clear();
	m_visibles[1].clear();
	m_visibles[2].clear();
	FS.r_close(dtFS);
	dtFS = 0;
}

extern ECORE_API float r_ssaDISCARD;

void CDetailManager::UpdateVisibleM()
{
	Fvector EYE = RDEVICE.vCameraPosition_saved;

	CFrustum View;
	View.CreateFromMatrix(RDEVICE.mFullTransform_saved, FRUSTUM_P_LRTB + FRUSTUM_P_FAR);

	CFrustum View_old;
	Fmatrix Viewm_old = RDEVICE.mFullTransform;
	View_old.CreateFromMatrix(Viewm_old, FRUSTUM_P_LRTB + FRUSTUM_P_FAR);

	float fade_limit = dm_fade;
	fade_limit = fade_limit * fade_limit;
	float fade_start = 1.f;
	fade_start = fade_start * fade_start;
	float fade_range = fade_limit - fade_start;
	float r_ssaCHEAP = 16 * r_ssaDISCARD;

	// Initialize 'vis' and 'cache'
	// Collect objects for rendering
	RDEVICE.Statistic->RenderDUMP_DT_VIS.Begin();
	for (u32 _mz = 0; _mz < dm_cache1_line; _mz++)
	{
		for (u32 _mx = 0; _mx < dm_cache1_line; _mx++)
		{
			CacheSlot1& MS = cache_level1[_mz][_mx];
			if (MS.empty)
			{
				continue;
			}
			u32 mask = 0xff;
			u32 res = View.testSphere(MS.vis.sphere.P, MS.vis.sphere.R, mask);
			if (fcvNone == res)
			{
				continue; // invisible-view frustum
			}
			// test slots

			u32 dwCC = dm_cache1_count * dm_cache1_count;

			for (u32 _i = 0; _i < dwCC; _i++)
			{
				Slot* PS = *MS.slots[_i];
				Slot& S = *PS;

				//				if ( ( _i + 1 ) < dwCC );
				//					_mm_prefetch( (char *) *MS.slots[ _i + 1 ]  , _MM_HINT_T1 );

				// if slot empty - continue
				if (S.empty)
				{
					continue;
				}

				// if upper test = fcvPartial - test inner slots
				if (fcvPartial == res)
				{
					u32 _mask = mask;
					u32 _res = View.testSphere(S.vis.sphere.P, S.vis.sphere.R, _mask);
					if (fcvNone == _res)
					{
						continue; // invisible-view frustum
					}
				}
#ifndef _EDITOR
				if (!RImplementation.HOM.visible(S.vis))
				{
					continue; // invisible-occlusion
				}
#if RENDER==R_R4
				if (GammaOcclusion::hidden(S.vis.box)) continue;
#endif
#endif
				// Add to visibility structures
				if (RDEVICE.dwFrame > S.frame)
				{
					// Calc fade factor	(per slot)
					float dist_sq = EYE.distance_to_sqr(S.vis.sphere.P);
					if (dist_sq > fade_limit)
					{
						S.hidden = true;
						continue;
					}
					if (dist_sq > fade_limit) continue;
					float alpha = (dist_sq < fade_start) ? 0.f : (dist_sq - fade_start) / fade_range;
					float alpha_i = 1.f - alpha;
					float dist_sq_rcp = 1.f / dist_sq;

					S.frame = RDEVICE.dwFrame + Random.randI(15, 30);
					for (int sp_id = 0; sp_id < dm_obj_in_slot; sp_id++)
					{
						SlotPart& sp = S.G[sp_id];
						if (sp.id == DetailSlot::ID_Empty) continue;

						sp.r_items[0].clear_not_free();
						sp.r_items[1].clear_not_free();
						sp.r_items[2].clear_not_free();
#if RENDER==R_R4
						for (auto& plants : sp.plants) plants.clear_not_free();
						sp.settled[0] = sp.settled[1] = sp.settled[2] = true;
						sp.distance = dist_sq;
#endif

						float R = objects[sp.id]->bv_sphere.R;
						float Rq_drcp = R * R * dist_sq_rcp; // reordered expression for 'ssa' calc

						SlotItem **siIT = &(*sp.items.begin()), **siEND = &(*sp.items.end());
						for (; siIT != siEND; siIT++)
						{
							SlotItem& Item = *(*siIT);
							float scale = psDeviceFlags2.test(rsNoScale)
								              ? (Item.scale_calculated = Item.scale)
								              : (Item.scale_calculated = Item.scale * alpha_i);
							float ssa = psDeviceFlags2.test(rsNoScale) ? scale : scale * scale * Rq_drcp;
							if (ssa < r_ssaDISCARD)
							{
								Item.alpha_target = 0;
								continue;
							}
							u32 vis_id = 0;
							if (ssa > r_ssaCHEAP) vis_id = Item.vis_ID;

							sp.r_items[vis_id].push_back(*siIT);
							
							if (S.hidden)
							{
								Item.alpha = 0;
								S.hidden = false;
							}
							Item.alpha_target = 1;
							Item.distance = dist_sq;
							Item.position = S.vis.sphere.P;
#if RENDER==R_R4
							const Fmatrix& M = Item.mRotY;
							Plant plant;
							plant.x.set(M._11 * scale, M._21 * scale, M._31 * scale, M._41);
							plant.y.set(M._12 * scale, M._22 * scale, M._32 * scale, M._42);
							plant.z.set(M._13 * scale, M._23 * scale, M._33 * scale, M._43);
							plant.light.set(Item.c_sun, Item.c_sun, Item.c_sun, Item.c_hemi);
							plant.ground.set(Item.normal.x, Item.normal.y, Item.normal.z, Item.alpha);
							sp.plants[vis_id].push_back(plant);
							if (Item.alpha != 1) sp.settled[vis_id] = false;
#endif
							//2							visible[vis_id][sp.id].push_back(&Item);
						}
					}
				}
				for (int sp_id = 0; sp_id < dm_obj_in_slot; sp_id++)
				{
					SlotPart& sp = S.G[sp_id];
					if (sp.id == DetailSlot::ID_Empty) continue;
					if (!sp.r_items[0].empty())
					{
						m_visibles[0][sp.id].push_back(&sp.r_items[0]);
					}
					if (!sp.r_items[1].empty())
					{
						m_visibles[1][sp.id].push_back(&sp.r_items[1]);
					}
					if (!sp.r_items[2].empty())
					{
						m_visibles[2][sp.id].push_back(&sp.r_items[2]);
					}
				}
			}
		}
	}
	RDEVICE.Statistic->RenderDUMP_DT_VIS.End();
}

void CDetailManager::Render()
{
#ifndef _EDITOR
	if (0 == dtFS) return;
	if (!psDeviceFlags.is(rsDetails)) return;
#endif

	// MT
	MT_SYNC();

	RDEVICE.Statistic->RenderDUMP_DT_Render.Begin();
	g_pGamePersistent->m_pGShaderConstants->m_blender_mode.w = 1.0f; //--#SM+#-- Ôëaa ía÷aëa ?aíäa?a o?aâu [begin of grass render]

#ifndef _EDITOR
	float factor = g_pGamePersistent->Environment().wind_strength_factor;
#else
	float factor			= 0.3f;
#endif
	swing_current.lerp(swing_desc[0], swing_desc[1], factor);

	RCache.set_CullMode(CULL_NONE);
	RCache.set_xform_world(Fidentity);
	if (UseVS()) hw_Render();
	else soft_Render();
#if RENDER==R_R4
	GammaMeadow::draw(*this);
#endif
	RCache.set_CullMode(CULL_CCW);

	g_pGamePersistent->m_pGShaderConstants->m_blender_mode.w = 0.0f; //--#SM+#-- Ôëaa eîíöa ?aíäa?a o?aâu [end of grass render]	
	
	RDEVICE.Statistic->RenderDUMP_DT_Render.End();
	m_frame_rendered = RDEVICE.dwFrame;
}

void __stdcall CDetailManager::MT_CALC()
{
	if (!this || !MT.IsValid()) return; // DIIIRTY HACK !!!

#ifndef _EDITOR
	if (0 == RImplementation.Details) return; // possibly deleted
	if (0 == dtFS) return;
	if (!psDeviceFlags.is(rsDetails)) return;
#endif

	GammaSampler::Part part("grass places");
	{
		GammaSampler::Part waiting("grass waits for the picture");
		MT.Enter();
	}
	if (m_frame_calc != RDEVICE.dwFrame)
		if ((m_frame_rendered + 1) == RDEVICE.dwFrame) //already rendered
		{
			Fvector EYE = RDEVICE.vCameraPosition_saved;

			int s_x = iFloor(EYE.x / dm_slot_size + .5f);
			int s_z = iFloor(EYE.z / dm_slot_size + .5f);

			RDEVICE.Statistic->RenderDUMP_DT_Cache.Begin();
			{
				GammaSampler::Part unpack("grass unpacking");
				cache_Update(s_x, s_z, EYE, dm_max_decompress);
			}
			RDEVICE.Statistic->RenderDUMP_DT_Cache.End();

			if (beside && beside != this && beside->dtFS)
			{
				GammaSampler::Part unpack("grass of the next square");
				beside->cache_Update(s_x, s_z, EYE, 1);
			}

			UpdateVisibleM();
#if RENDER==R_R4
			gather();
#endif
			m_frame_calc = RDEVICE.dwFrame;
		}
	MT.Leave();
}

void CDetailManager::details_clear()
{
	// Disable fade, next render will be scene
	fade_distance = 99999;

	if (ps_ssfx_grass_shadows.x <= 0)
		return;

	for (u32 x = 0; x < 3; x++)
	{
		vis_list& list = m_visibles[x];

		for (u32 O = 0; O < objects.size(); O++)
		{
			CDetail& Object = *objects[O];
			xr_vector<SlotItemVec*>& vis = list[O];
			if (!vis.empty())
			{
				vis.clear_not_free();
			}
		}
	}
}
