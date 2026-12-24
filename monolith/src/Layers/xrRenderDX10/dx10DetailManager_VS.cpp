#include "stdafx.h"
#include "../xrRender/DetailManager.h"

#include "../../xrEngine/igame_persistent.h"
#include "../../xrEngine/environment.h"

#include "../xrRenderDX10/dx10BufferUtils.h"
#if RENDER==R_R4
#include "../xrRenderPC_R4/GammaTrees.h"
#include "../../xrCore/GammaWork.h"
#endif

// Vars to store wind prev frame data ( Motion vectors )
static u32 prev_frame = -1;
static float prev_time = 0;
static Fvector4	prev_dir1 = { 0, 0, 0 }, prev_dir2 = { 0, 0, 0 };

const int quant = 16384;
const int c_hdr = 10;
const int c_size = 4;

static D3DVERTEXELEMENT9 dwDecl[] =
{
	{0, 0, D3DDECLTYPE_FLOAT3, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_POSITION, 0}, // pos
	{0, 12, D3DDECLTYPE_SHORT4, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_TEXCOORD, 0}, // uv
	D3DDECL_END()
};

#pragma pack(push,1)
struct vertHW
{
	float x, y, z;
	short u, v, t, mid;
};
#pragma pack(pop)

short QC(float v);
//{
//	int t=iFloor(v*float(quant)); clamp(t,-32768,32767);
//	return short(t&0xffff);
//}

float GoToValue(float& current, float go_to)
{
	float diff = abs(current - go_to);

	float r_value = Device.fTimeDelta;

	if (diff - r_value <= 0)
	{
		current = go_to;
		return 0;
	}

	return current < go_to ? r_value : -r_value;
}

void CDetailManager::hw_Load_Shaders()
{
	// Create shader to access constant storage
	ref_shader S;
	S.create("details\\set");
	R_constant_table& T0 = *(S->E[0]->passes[0]->constants);
	R_constant_table& T1 = *(S->E[1]->passes[0]->constants);
	hwc_consts = T0.get("consts");
	hwc_wave = T0.get("wave");
	hwc_wind = T0.get("dir2D");
	hwc_array = T0.get("array");
	hwc_s_consts = T1.get("consts");
	hwc_s_xform = T1.get("xform");
	hwc_s_array = T1.get("array");
}

void CDetailManager::hw_Render()
{
	// Render-prepare
	//	Update timer
	//	Can't use Device.fTimeDelta since it is smoothed! Don't know why, but smoothed value looks more choppy!
	float fDelta = Device.fTimeGlobal - m_global_time_old;
	if ((fDelta < 0) || (fDelta > 1)) fDelta = 0.03;
	m_global_time_old = Device.fTimeGlobal;

	m_time_rot_1 += (PI_MUL_2 * fDelta / swing_current.rot1);
	m_time_rot_2 += (PI_MUL_2 * fDelta / swing_current.rot2);
	m_time_pos += fDelta * swing_current.speed;

	//float		tm_rot1		= (PI_MUL_2*Device.fTimeGlobal/swing_current.rot1);
	//float		tm_rot2		= (PI_MUL_2*Device.fTimeGlobal/swing_current.rot2);
	float tm_rot1 = m_time_rot_1;
	float tm_rot2 = m_time_rot_2;

	Fvector4 dir1, dir2;
	dir1.set(_sin(tm_rot1), 0, _cos(tm_rot1), 0).normalize().mul(swing_current.amp1);
	dir2.set(_sin(tm_rot2), 0, _cos(tm_rot2), 0).normalize().mul(swing_current.amp2);

	// Setup geometry and DMA
	RCache.set_Geometry(hw_Geom);

	// Wave0
	float scale = 1.f / float(quant);
	Fvector4 wave, prev_wave;
	Fvector4 consts;
	consts.set(scale, scale, ps_r__Detail_l_aniso, ps_r__Detail_l_ambient);
	//wave.set				(1.f/5.f,		1.f/7.f,	1.f/3.f,	Device.fTimeGlobal*swing_current.speed);
	wave.set(1.f / 5.f, 1.f / 7.f, 1.f / 3.f, m_time_pos);
	prev_wave.set(1.f / 5.f, 1.f / 7.f, 1.f / 3.f, prev_time);
	//RCache.set_c			(&*hwc_consts,	scale,		scale,		ps_r__Detail_l_aniso,	ps_r__Detail_l_ambient);				// consts
	//RCache.set_c			(&*hwc_wave,	wave.div(PI_MUL_2));	// wave
	//RCache.set_c			(&*hwc_wind,	dir1);																					// wind-dir
	//hw_Render_dump			(&*hwc_array,	1, 0, c_hdr );
	hw_Render_dump(consts, wave.div(PI_MUL_2), dir1, prev_wave.div(PI_MUL_2), prev_dir1, 1, 0);

	// Wave1
	//wave.set				(1.f/3.f,		1.f/7.f,	1.f/5.f,	Device.fTimeGlobal*swing_current.speed);
	wave.set(1.f / 3.f, 1.f / 7.f, 1.f / 5.f, m_time_pos);
	prev_wave.set(1.f / 3.f, 1.f / 7.f, 1.f / 5.f, prev_time);
	//RCache.set_c			(&*hwc_wave,	wave.div(PI_MUL_2));	// wave
	//RCache.set_c			(&*hwc_wind,	dir2);																					// wind-dir
	//hw_Render_dump			(&*hwc_array,	2, 0, c_hdr );
	hw_Render_dump(consts, wave.div(PI_MUL_2), dir2, prev_wave.div(PI_MUL_2), prev_dir2, 2, 0);

	// Still
	consts.set(scale, scale, scale, 1.f);
	//RCache.set_c			(&*hwc_s_consts,scale,		scale,		scale,				1.f);
	//RCache.set_c			(&*hwc_s_xform,	Device.mFullTransform);
	//hw_Render_dump			(&*hwc_s_array,	0, 1, c_hdr );
	hw_Render_dump(consts, wave.div(PI_MUL_2), dir2, prev_wave.div(PI_MUL_2), prev_dir2, 0, 1);

	if (prev_frame != Device.dwFrame) 
	{
		prev_frame = Device.dwFrame;
		
		// Prev Frame swing time
		prev_time = m_time_pos;

		// Prev frame dir
		prev_dir1.set(dir1);
		prev_dir2.set(dir2);
	}
}

#if RENDER==R_R4
namespace
{
struct Bend
{
	float x, z, radius;
};
Bend bends[32];
u32 bendCount = 0;

// Those who bend the grass now.
void findBends(const Fvector4& player, int count)
{
	bendCount = 0;
	if (ps_ssfx_grass_interactive.y <= 0) return;
	const auto& data = g_pGamePersistent->grass_shader_data;
	auto bend = [](float x, float z, float radius)
	{
		// Half of a slot, the plant itself and its lean in the wind.
		bends[bendCount++] = {x, z, (radius > 0 ? radius : ps_ssfx_int_grass_params_1.x) + 5.f};
	};
	bend(player.x, player.z, 0);
	for (int i = 1; i < count; ++i) bend(data.pos[i].x, data.pos[i].z, data.radius_curr[i]);
	for (int i = 0; i < count; ++i) bend(data.prev_pos[i].x, data.prev_pos[i].z, data.prev_pos[i].w);
}

bool isBent(const Fvector& place)
{
	for (u32 b = 0; b < bendCount; ++b)
		if (_sqr(place.x - bends[b].x) + _sqr(place.z - bends[b].z) < _sqr(bends[b].radius)) return true;
	return false;
}
}

// Puts the seen grass together. Works in the second thread while the main one makes the world move.
void CDetailManager::gather()
{
	static_assert(sizeof(Plant) == sizeof(GammaTrees::Grass), "one and the same");
	Fvector4 player = {0, 0, 0, 0};
	if (ps_ssfx_grass_interactive.x > 0) player.set(Device.vCameraPosition.x, Device.vCameraPosition.y, Device.vCameraPosition.z, -1);
	findBends(player, _min(16, ps_ssfx_grass_interactive.y + 1));
	m_heaps.clear();
	u32 plants = 0, from = 0;
	auto close = [&](u32 to)
	{
		if (from == to) return;
		m_heaps.back().from = from;
		m_heaps.back().to = to;
		from = to;
	};
	static xr_vector<SlotPart*> parts;
	parts.clear();
	for (u32 v = 0; v < 3; ++v)
		for (u32 O = 0; O < objects.size(); ++O)
		{
			bool fresh = true;
			for (SlotItemVec* items : m_visibles[v][O])
			{
				// r_items lies inside of its part
				SlotPart* part = reinterpret_cast<SlotPart*>(reinterpret_cast<u8*>(items - v) - offsetof(SlotPart, r_items));
				if (fresh || plants - m_heaps.back().first >= 2048)
				{
					close(u32(parts.size()));
					m_heaps.push_back({v, O, 0, 0, plants, 0, 0});
					fresh = false;
				}
				parts.push_back(part);
				plants += u32(part->plants[v].size());
			}
			close(u32(parts.size()));
		}
	if (m_plants.size() < plants) m_plants.resize(plants + plants / 4);
	// The shadow stops where it used to be half as high.
	const float limit = dm_fade * dm_fade * ps_ssfx_grass_shadows.y + 100.f;
	for (Heap& h : m_heaps)
	{
		Plant* to = m_plants.data() + h.first;
		for (u32 round = 0; round < 2; ++round)
		{
			for (u32 i = h.from; i < h.to; ++i)
			{
				SlotPart& part = *parts[i];
				if ((part.distance < limit) != (round == 0)) continue;
				xr_vector<Plant>& ready = part.plants[h.variant];
				const SlotItemVec& items = part.r_items[h.variant];
				const u32 count = u32(ready.size());
				if (!part.settled[h.variant])
				{
					bool settled = true;
					for (u32 k = 0; k < count; ++k)
					{
						SlotItem& item = *items[k];
						item.alpha += GoToValue(item.alpha, item.alpha_target);
						ready[k].ground.w = item.alpha;
						settled = settled && item.alpha == item.alpha_target;
					}
					part.settled[h.variant] = settled;
				}
				CopyMemory(to, ready.data(), count * sizeof(Plant));
				if (isBent(items.front()->position))
					for (u32 k = 0; k < count; ++k) to[k].ground.w = ready[k].ground.w + 2.f;
				to += count;
				h.count += count;
			}
			if (!round) h.shade = h.count;
		}
	}
	m_plants_count = plants;
}

// Puts it into the buffer, once for all passes.
bool CDetailManager::lay()
{
	if (m_plants_ready == m_frame_calc && m_plants_round == GammaTrees::grassRound()) return true;
	GammaTrees::Grass* memory = GammaTrees::grassMap(m_plants_count, m_plants_first);
	if (!memory) return false;
	CopyMemory(memory, m_plants.data(), m_plants_count * sizeof(Plant));
	GammaTrees::grassUnmap();
	m_plants_ready = m_frame_calc;
	m_plants_round = GammaTrees::grassRound();
	return true;
}
#endif

void CDetailManager::hw_Render_dump(const Fvector4& consts, const Fvector4& wave, const Fvector4& wind, 
									const Fvector4& prev_wave, const Fvector4& prev_wind, u32 var_id, u32 lod_id)
{
	static shared_str strConsts("consts");
	static shared_str strWave("wave");
	static shared_str strDir2D("dir2D");
	static shared_str strArray("array");
	static shared_str strXForm("xform");

	// Vanilla grass/trees wind
	static shared_str strWavePrev("wave_prev");
	static shared_str strDir2DPrev("dir2D_prev");

	// Grass Benders
	static shared_str strPrevPos("benders_prevpos");
	static shared_str strPos("benders_pos");
	static shared_str strGrassSetup("benders_setup");

	static shared_str strExData("exdata");
	static shared_str strGrassAlign("grass_align");

	// Grass benders data
	IGame_Persistent::grass_data& GData = g_pGamePersistent->grass_shader_data;
	Fvector4 player_pos = { 0, 0, 0, 0 };
	int BendersQty = _min(16, ps_ssfx_grass_interactive.y + 1);

	// Add Player?
	if (ps_ssfx_grass_interactive.x > 0)
		player_pos.set(Device.vCameraPosition.x, Device.vCameraPosition.y, Device.vCameraPosition.z, -1);

	Device.Statistic->RenderDUMP_DT_Count = 0;

	// Matrices and offsets
	u32 vOffset = 0;
	u32 iOffset = 0;

	vis_list& list = m_visibles[var_id];

	CEnvDescriptor& desc = *g_pGamePersistent->Environment().CurrentEnv;
	Fvector c_sun, c_ambient, c_hemi;
	c_sun.set(desc.sun_color.x, desc.sun_color.y, desc.sun_color.z);
	c_sun.mul(.5f);
	c_ambient.set(desc.ambient.x, desc.ambient.y, desc.ambient.z);
	c_hemi.set(desc.hemi_color.x, desc.hemi_color.y, desc.hemi_color.z);

#if RENDER==R_R4
	// The plants of a kind are cut into jobs; every job fills its own part of the buffer and is one call.
	struct Job
	{
		GammaTrees::GrassDraw draw;
		u32 from, to;
	};
	static xr_vector<Job> jobs;
	jobs.clear();
	const bool sun = fade_distance < 90000, laid = fade_distance > -1 && lay();
	if (!laid) findBends(player_pos, BendersQty);
	if (laid)
		for (const Heap& h : m_heaps)
			if (h.variant == var_id && (sun ? h.shade : h.count)) jobs.push_back({{h.kind, m_plants_first + h.first, sun ? h.shade : h.count}, 0, 0});
	u32 plants = 0;
	// Lamps have fading of their own.
	for (u32 O = 0; O < objects.size() && !laid; O++)
	{
		const xr_vector<SlotItemVec*>& vis = list[O];
		for (u32 i = 0; i < vis.size();)
		{
			Job job = {{O, plants, 0}, i, i};
			while (job.to < vis.size() && plants - job.draw.first < 2048) plants += u32(vis[job.to++]->size());
			i = job.to;
			if (plants != job.draw.first) jobs.push_back(job);
		}
	}
	u32 firstPlant = 0;
	GammaTrees::Grass* memory = plants ? GammaTrees::grassMap(plants, firstPlant) : nullptr;
	if (memory)
	{
		GammaWork::parallel(jobs.size(), [&](u32 index)
		{
			Job& job = jobs[index];
			GammaTrees::Grass* to = memory + job.draw.first;
			u32 count = 0;
			for (u32 i = job.from; i < job.to; ++i)
			{
				const Fvector& place = list[job.draw.kind][i]->front()->position;
				const bool beside = isBent(place);
				for (SlotItem* item : *list[job.draw.kind][i])
				{
					SlotItem& Instance = *item;
					Instance.alpha += GoToValue(Instance.alpha, Instance.alpha_target);
					float scale = Instance.scale_calculated;
					if (fade_distance <= -1)
						scale *= 1.0f - Instance.position.distance_to_xz_sqr(light_position) * 0.005f;
					else if (Instance.distance > fade_distance)
						scale *= 1.0f - abs(Instance.distance - fade_distance) * 0.005f;
					if (scale <= 0 || Instance.alpha <= 0) break;
					const Fmatrix& M = Instance.mRotY;
					GammaTrees::Grass& g = to[count++];
					g.x.set(M._11 * scale, M._21 * scale, M._31 * scale, M._41);
					g.y.set(M._12 * scale, M._22 * scale, M._32 * scale, M._42);
					g.z.set(M._13 * scale, M._23 * scale, M._33 * scale, M._43);
					g.light.set(Instance.c_sun, Instance.c_sun, Instance.c_sun, Instance.c_hemi);
					g.ground.set(Instance.normal.x, Instance.normal.y, Instance.normal.z, Instance.alpha + (beside ? 2.f : 0.f));
				}
			}
			job.draw.first += firstPlant;
			job.draw.count = count;
		});
		GammaTrees::grassUnmap();
	}
	u32 job = 0;
#endif

	// Iterate
	for (u32 O = 0; O < objects.size(); O++)
	{
		CDetail& Object = *objects[O];
		xr_vector<SlotItemVec*>& vis = list[O];
		if (!vis.empty())
		{
			for (u32 iPass = 0; iPass < Object.shader->E[lod_id]->passes.size(); ++iPass)
			{
				// Setup matrices + colors (and flush it as necessary)
				//RCache.set_Element				(Object.shader->E[lod_id]);
				RCache.set_Element(Object.shader->E[lod_id], iPass);
#if RENDER==R_R4
				const SPass& pass = *Object.shader->E[lod_id]->passes[iPass];
				const bool many = (laid || memory) && GammaTrees::grassPass(&*pass.vs, &*pass.constants);
#endif
				RImplementation.apply_lmaterial();

				//	This could be cached in the corresponding consatant buffer
				//	as it is done for DX9
				RCache.set_c(strConsts, consts);
				RCache.set_c(strWave, wave);
				RCache.set_c(strDir2D, wind);
				RCache.set_c(strXForm, Device.mFullTransform);
				RCache.set_c(strGrassAlign, ps_ssfx_terrain_grass_align);

				RCache.set_c(strWavePrev, prev_wave);
				RCache.set_c(strDir2DPrev, prev_wind);

				if (ps_ssfx_grass_interactive.y > 0)
				{
					RCache.set_c(strGrassSetup, ps_ssfx_int_grass_params_1);

					Fvector4* c_grass;
					{
						void* GrassData;
						RCache.get_ConstantDirect(strPos, BendersQty * sizeof(Fvector4) * 2, &GrassData, 0, 0);
						c_grass = (Fvector4*)GrassData;
					}
					VERIFY(c_grass);

					if (c_grass)
					{
						c_grass[0].set(player_pos);
						c_grass[16].set(0.0f, -99.0f, 0.0f, 1.0f);

						for (int Bend = 1; Bend < BendersQty; Bend++)
						{
							c_grass[Bend].set(GData.pos[Bend].x, GData.pos[Bend].y, GData.pos[Bend].z, GData.radius_curr[Bend]);
							c_grass[Bend + 16].set(GData.dir[Bend].x, GData.dir[Bend].y, GData.dir[Bend].z, GData.str[Bend]);
						}
					}

					Fvector4* c_prev_grass;
					{
						void* prev_GrassData;
						RCache.get_ConstantDirect(strPrevPos, BendersQty * sizeof(Fvector4) * 2, &prev_GrassData, 0, 0);
						c_prev_grass = (Fvector4*)prev_GrassData;
					}
					VERIFY(c_prev_grass);

					if (c_prev_grass)
					{
						for (int Bend = 0; Bend < BendersQty; Bend++)
						{
							c_prev_grass[Bend].set(GData.prev_pos[Bend]);
							c_prev_grass[Bend + 16].set(GData.prev_dir[Bend]);
						}
					}
				}

#if RENDER==R_R4
				if (many)
				{
					while (job < jobs.size() && jobs[job].draw.kind < O) ++job;
					for (u32 i = job; i < jobs.size() && jobs[i].draw.kind == O; ++i)
					{
						const auto& draw = jobs[i].draw;
						if (!draw.count) continue;
						GammaTrees::grassDraw(draw, vOffset, Object.number_vertices, iOffset, Object.number_indices / 3);
						Device.Statistic->RenderDUMP_DT_Count += draw.count;
						RCache.stat.r.s_details.add(draw.count * Object.number_vertices);
					}
					continue;
				}
#endif

				Fvector4* c_ExData = 0;
				{
					void* pExtraData;
					RCache.get_ConstantDirect(strExData, hw_BatchSize * sizeof(Fvector4), &pExtraData, 0, 0);
					c_ExData = (Fvector4*)pExtraData;
				}
				VERIFY(c_ExData);

				//ref_constant constArray = RCache.get_c(strArray);
				//VERIFY(constArray);

				//u32			c_base				= x_array->vs.index;
				//Fvector4*	c_storage			= RCache.get_ConstantCache_Vertex().get_array_f().access(c_base);
				Fvector4* c_storage = 0;
				//	Map constants to memory directly
				{
					void* pVData;
					RCache.get_ConstantDirect(strArray,
					                          hw_BatchSize * sizeof(Fvector4) * 4,
					                          &pVData, 0, 0);
					c_storage = (Fvector4*)pVData;
				}
				VERIFY(c_storage);

				u32 dwBatch = 0;

				xr_vector<SlotItemVec*>::iterator _vI = vis.begin();
				xr_vector<SlotItemVec*>::iterator _vE = vis.end();
				for (; _vI != _vE; _vI++)
				{
					SlotItemVec* items = *_vI;
					SlotItemVecIt _iI = items->begin();
					SlotItemVecIt _iE = items->end();
					for (; _iI != _iE; _iI++)
					{
						SlotItem& Instance = **_iI;
						u32 base = dwBatch * 4;

						Instance.alpha += GoToValue(Instance.alpha, Instance.alpha_target);

						float scale = Instance.scale_calculated;

						// Sort of fade using the scale
						// fade_distance == -1 use light_position to define "fade", anything else uses fade_distance
						if (fade_distance <= -1)
							scale *= 1.0f - Instance.position.distance_to_xz_sqr(light_position) * 0.005f;
						else if (Instance.distance > fade_distance)
							scale *= 1.0f - abs(Instance.distance - fade_distance) * 0.005f;

						if (scale <= 0 || Instance.alpha <= 0)
							break;

						// Build matrix ( 3x4 matrix, last row - color )
						//float scale = Instance.scale_calculated;
						Fmatrix& M = Instance.mRotY;
						c_storage[base + 0].set(M._11 * scale, M._21 * scale, M._31 * scale, M._41);
						c_storage[base + 1].set(M._12 * scale, M._22 * scale, M._32 * scale, M._42);
						c_storage[base + 2].set(M._13 * scale, M._23 * scale, M._33 * scale, M._43);
						//RCache.set_ca(&*constArray, base+0, M._11*scale,	M._21*scale,	M._31*scale,	M._41	);
						//RCache.set_ca(&*constArray, base+1, M._12*scale,	M._22*scale,	M._32*scale,	M._42	);
						//RCache.set_ca(&*constArray, base+2, M._13*scale,	M._23*scale,	M._33*scale,	M._43	);

						// Build color
						// R2 only needs hemisphere
						float h = Instance.c_hemi;
						float s = Instance.c_sun;
						c_storage[base + 3].set(s, s, s, h);

						if (c_ExData)
							c_ExData[dwBatch].set(Instance.normal.x, Instance.normal.y, Instance.normal.z, Instance.alpha);

						//RCache.set_ca(&*constArray, base+3, s,				s,				s,				h		);
						dwBatch ++;
						if (dwBatch == hw_BatchSize)
						{
							// flush
							Device.Statistic->RenderDUMP_DT_Count += dwBatch;
							u32 dwCNT_verts = dwBatch * Object.number_vertices;
							u32 dwCNT_prims = (dwBatch * Object.number_indices) / 3;
							//RCache.get_ConstantCache_Vertex().b_dirty				=	TRUE;
							//RCache.get_ConstantCache_Vertex().get_array_f().dirty	(c_base,c_base+dwBatch*4);
							RCache.Render(D3DPT_TRIANGLELIST, vOffset, 0, dwCNT_verts, iOffset, dwCNT_prims);
							RCache.stat.r.s_details.add(dwCNT_verts);

							// restart
							dwBatch = 0;

							//	Remap constants to memory directly (just in case anything goes wrong)
							{
								void* pVData;
								RCache.get_ConstantDirect(strArray,
								                          hw_BatchSize * sizeof(Fvector4) * 4,
								                          &pVData, 0, 0);
								c_storage = (Fvector4*)pVData;
							}
							VERIFY(c_storage);
						}
					}
				}
				// flush if nessecary
				if (dwBatch)
				{
					Device.Statistic->RenderDUMP_DT_Count += dwBatch;
					u32 dwCNT_verts = dwBatch * Object.number_vertices;
					u32 dwCNT_prims = (dwBatch * Object.number_indices) / 3;
					//RCache.get_ConstantCache_Vertex().b_dirty				=	TRUE;
					//RCache.get_ConstantCache_Vertex().get_array_f().dirty	(c_base,c_base+dwBatch*4);
					RCache.Render(D3DPT_TRIANGLELIST, vOffset, 0, dwCNT_verts, iOffset, dwCNT_prims);
					RCache.stat.r.s_details.add(dwCNT_verts);
				}
			}
			// Clean up
			// KD: we must not clear vis on r2 since we want details shadows
			if (ps_ssfx_grass_shadows.x <= 0)
			{
				if (!psDeviceFlags2.test(rsGrassShadow) || ((ps_r2_ls_flags.test(R2FLAG_SUN_DETAILS) && (RImplementation.PHASE_SMAP ==
					RImplementation.phase)) // phase smap with shadows
					|| (ps_r2_ls_flags.test(R2FLAG_SUN_DETAILS) && (RImplementation.PHASE_NORMAL == RImplementation.phase)
						&& (!RImplementation.is_sun())) // phase normal with shadows without sun
					|| (!ps_r2_ls_flags.test(R2FLAG_SUN_DETAILS) && (RImplementation.PHASE_NORMAL == RImplementation.phase))
					)) // phase normal without shadows
					vis.clear_not_free();
			}
		}
		vOffset += hw_BatchSize * Object.number_vertices;
		iOffset += hw_BatchSize * Object.number_indices;
	}
}
