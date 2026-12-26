#include "stdafx.h"
#include "GammaBounce.h"
#include "GammaRays.h"
#include "GammaLamps.h"
#include "r4.h"
#include "../xrRender/ResourceManager.h"
#include "../xrRender/fbasicvisual.h"
#include "../../xrEngine/fmesh.h"
#include "../../xrEngine/xrLevel.h"
#include "../../xrEngine/x_ray.h"
#include "../../xrEngine/IGame_Persistent.h"
#include "../../xrCore/stream_reader.h"

#include "../xrRender/dxRenderDeviceRender.h"

#include "../xrRenderDX10/dx10BufferUtils.h"
#include "../xrRenderDX10/3DFluid/dx103DFluidVolume.h"

#include "../xrRender/FHierrarhyVisual.h"

#pragma warning(push)
#pragma warning(disable:4995)
#include <malloc.h>
#pragma warning(pop)

#include "GammaGeometry.h"
#include "GammaTrees.h"

void CRender::level_Load(IReader* fs)
{
	R_ASSERT(0!=g_pGameLevel);
	R_ASSERT(!b_loaded);

	// Begin
	pApp->LoadBegin();
	dxRenderDeviceRender::Instance().Resources->DeferredLoad(TRUE);
	IReader* chunk;
	const bool world = GammaWorld::active();
	if (world) GammaGeometry::enabled = 1; // the whole world does not fit any other way

	// Calls f(reader, location) for the level itself or for every location of the world.
	auto each = [&](auto f)
	{
		if (!world) return f(*fs, (const GammaWorld::Location*)nullptr);
		for (const auto& l : GammaWorld::locations)
		{
			IReader* r = GammaWorld::read(l, "level");
			R_ASSERT2(r, l.name.c_str());
			GammaWorld::shift = l.offset;
			GammaWorld::loading = &l;
			f(*r, &l);
			GammaWorld::loading = nullptr;
			FS.r_close(r);
		}
		GammaWorld::shift.set(0, 0, 0);
	};
	struct Bases
	{
		Base base;
		u32 root;
	};
	xr_vector<Bases> bases;
	auto where = [](const GammaWorld::Location* l, LPCSTR file, string_path& name)
	{
		if (l) return GammaWorld::path(name, *l, file);
		xr_strcpy(name, file);
		return LPCSTR(name);
	};
	base = Base{};
	CTimer clock;
	clock.Start();

	// Components
	Wallmarks = xr_new<CWallmarksEngine>();
	Details = xr_new<CDetailManager>();

	u32 step = 0;
	each([&](IReader& level, const GammaWorld::Location* location)
	{
	base.shaders = Shaders.size();
	base.visuals = Visuals.size();
	base.swis = SWIs.size();
	base.buffers[0][1] = nDC.size();
	base.buffers[0][0] = nIB.size();
	base.buffers[1][1] = xDC.size();
	base.buffers[1][0] = xIB.size();
	IReader* const fs = &level;

	// Shaders
	//	g_pGamePersistent->LoadTitle		("st_loading_shaders");
	if (!step) g_pGamePersistent->LoadTitle();
	{
		chunk = fs->open_chunk(fsL_SHADERS);
		R_ASSERT2(chunk, "Level doesn't builded correctly.");
		u32 count = chunk->r_u32();
		Shaders.resize(base.shaders + count);
		for (u32 i = 0; i < count; i++) // skip first shader as "reserved" one
		{
			string512 n_sh, n_tlist;
			LPCSTR n = LPCSTR(chunk->pointer());
			chunk->skip_stringZ();
			if (0 == n[0]) continue;
			xr_strcpy(n_sh, n);
			LPSTR delim = strchr(n_sh, '/');
			*delim = 0;
			xr_strcpy(n_tlist, delim + 1);
			if (location) GammaWorld::rename(n_tlist, sizeof(n_tlist), *location);
			Shaders[base.shaders + i] = dxRenderDeviceRender::Instance().Resources->Create(n_sh, n_tlist);
		}
		chunk->close();
	}

	if (!g_dedicated_server)
	{
		// VB,IB,SWI
		//		g_pGamePersistent->LoadTitle("st_loading_geometry");
		if (!step) g_pGamePersistent->LoadTitle();
		LPCSTR folder = location ? "$game_levels$" : "$level$";
		string_path name;
		{
			CStreamReader* geom = FS.rs_open(folder, where(location, "level.geom", name));
			R_ASSERT2(geom, "level.geom");
			if (GammaGeometry::enabled) GammaGeometry::open(folder, name, false);
			LoadBuffers(geom,FALSE);
			LoadSWIs(geom);
			FS.r_close(geom);
		}

		//...and alternate/fast geometry
		{
			CStreamReader* geom = FS.rs_open(folder, where(location, "level.geomx", name));
			R_ASSERT2(geom, "level.geomX");
			if (GammaGeometry::enabled) GammaGeometry::open(folder, name, true);
			LoadBuffers(geom,TRUE);
			FS.r_close(geom);
		}

		// Visuals
		//		g_pGamePersistent->LoadTitle("st_loading_spatial_db");
		if (!step) g_pGamePersistent->LoadTitle();
		chunk = fs->open_chunk(fsL_VISUALS);
		LoadVisuals(chunk);
		chunk->close();
	}
	bases.push_back({base, 0});
	if (location) Msg("* GRE world: %s, %.1f s", location->name.c_str(), clock.GetElapsed_sec());
	++step;
	});

	if (!g_dedicated_server)
	{
		if (GammaGeometry::active()) GammaGeometry::finish();

		// Details
		//		g_pGamePersistent->LoadTitle("st_loading_details");
		g_pGamePersistent->LoadTitle();
		Details->Load();
	}

	// Sectors
	//	g_pGamePersistent->LoadTitle("st_loading_sectors_portals");
	g_pGamePersistent->LoadTitle();
	{
		CDB::Collector portals;
		u32 i = 0;
		each([&](IReader& level, const GammaWorld::Location* location)
		{
			base = bases[i++].base;
			base.portals = Portals.size();
			LoadSectors(&level, location, portals);
		});
		base = Base{};
		FinishSectors(portals);
	}

	// 3D Fluid
	Load3DFluid();

	// HOM
	HOM.Load();

	// Lights
	// pApp->LoadTitle			("Loading lights...");
	each([&](IReader& level, const GammaWorld::Location*) { Lights.Load(&level); });
	Lights.LoadHemi();

	// End
	pApp->LoadEnd();

	// sanity-clear
	lstLODs.clear();
	lstLODgroups.clear();
	mapLOD.clear();
	mapWater.clear();

	// signal loaded
	b_loaded = TRUE;
}

void CRender::level_Unload()
{
	if (0 == g_pGameLevel) return;
	if (!b_loaded) return;
	GammaBounce::stop();
	GammaRays::forget();
	GammaLamps::clear();

	u32 I;

	// HOM
	HOM.Unload();

	//*** Details
	CDetailManager::drop();
	Details->Unload();

	//*** Sectors
	// 1.
	xr_delete(rmPortals);
	pLastSector = 0;
	vLastCameraPos.set(0, 0, 0);
	// 2.
	for (I = 0; I < Sectors.size(); I++) xr_delete(Sectors[I]);
	Sectors.clear();
	// 3.
	for (I = 0; I < Portals.size(); I++) xr_delete(Portals[I]);
	Portals.clear();

	//*** Lights
	// Glows.Unload			();
	Lights.Unload();

	//*** Visuals
	for (I = 0; I < Visuals.size(); I++)
	{
		Visuals[I]->Release();
		xr_delete(Visuals[I]);
	}
	Visuals.clear();
	GammaGeometry::close();
	GammaTrees::clear();

	//*** SWI
	for (I = 0; I < SWIs.size(); I++)xr_free(SWIs[I].sw);
	SWIs.clear();

	//*** VB/IB
	for (I = 0; I < nVB.size(); I++) _RELEASE(nVB[I]);
	for (I = 0; I < xVB.size(); I++) _RELEASE(xVB[I]);
	nVB.clear();
	xVB.clear();
	for (I = 0; I < nIB.size(); I++) _RELEASE(nIB[I]);
	for (I = 0; I < xIB.size(); I++) _RELEASE(xIB[I]);
	nIB.clear();
	xIB.clear();
	nDC.clear();
	xDC.clear();

	//*** Components
	xr_delete(Details);
	xr_delete(Wallmarks);

	//*** Shaders
	Shaders.clear_and_free();

	if (psDeviceFlags2.test(rsClearModels))
	{
		Models->ClearPool(true);
		Visuals.clear_and_free();
		dxRenderDeviceRender::Instance().Resources->Dump(false);
		//static int unload_counter = 0;
		//Msg("The Level Unloaded.======================== %d", ++unload_counter);
	}

	b_loaded = FALSE;
}

void CRender::LoadBuffers(CStreamReader* base_fs, BOOL _alternative)
{
	R_ASSERT2(base_fs, "Could not load geometry. File not found.");
	dxRenderDeviceRender::Instance().Resources->Evict();
	//	u32	dwUsage					= D3DUSAGE_WRITEONLY;

	xr_vector<VertexDeclarator>& _DC = _alternative ? xDC : nDC;
	xr_vector<ID3DVertexBuffer*>& _VB = _alternative ? xVB : nVB;
	xr_vector<ID3DIndexBuffer*>& _IB = _alternative ? xIB : nIB;

	// Vertex buffers
	{
		// Use DX9-style declarators
		CStreamReader* fs = base_fs->open_chunk(fsL_VB);
		R_ASSERT2(fs, "Could not load geometry. File 'level.geom?' corrupted.");
		u32 count = fs->r_u32();
		const u32 first = _DC.size();
		_DC.resize(first + count);
		_VB.resize(first + count);
		u32 bufferSize = (MAXD3DDECLLENGTH + 1) * sizeof(D3DVERTEXELEMENT9);
		D3DVERTEXELEMENT9* dcl = (D3DVERTEXELEMENT9*)_alloca(bufferSize);
		for (u32 i = 0; i < count; i++)
		{
			// decl
			//			D3DVERTEXELEMENT9*	dcl		= (D3DVERTEXELEMENT9*) fs().pointer();
			fs->r(dcl, bufferSize);
			fs->advance(-(int)bufferSize);

			u32 dcl_len = D3DXGetDeclLength(dcl) + 1;
			_DC[first + i].resize(dcl_len);
			fs->r(_DC[first + i].begin(), dcl_len * sizeof(D3DVERTEXELEMENT9));

			// count, size
			u32 vCount = fs->r_u32();
			u32 vSize = D3DXGetDeclVertexSize(dcl, 0);
			Msg("* [Loading VB] %d verts, %d Kb", vCount, (vCount * vSize) / 1024);

			// Create and fill
			//BYTE*	pData		= 0;
			//R_CHK				(HW.pDevice->CreateVertexBuffer(vCount*vSize,dwUsage,0,D3DPOOL_MANAGED,&_VB[i],0));
			//R_CHK				(_VB[i]->Lock(0,0,(void**)&pData,0));
			//			CopyMemory			(pData,fs().pointer(),vCount*vSize);
			//fs->r				(pData,vCount*vSize);
			//_VB[i]->Unlock		();
			//	TODO: DX10: Check fragmentation.
			//	Check if buffer is less then 2048 kb
			if (GammaGeometry::active())
			{
				GammaGeometry::buffer(!!_alternative, true, fs->tell(), vCount, vSize);
				fs->advance(vCount * vSize);
				continue;
			}
			BYTE* pData = xr_alloc<BYTE>(vCount * vSize);
			fs->r(pData, vCount * vSize);
			dx10BufferUtils::CreateVertexBuffer(&_VB[first + i], pData, vCount * vSize);
			xr_free(pData);

			//			fs->advance			(vCount*vSize);
		}
		fs->close();
	}

	// Index buffers
	{
		CStreamReader* fs = base_fs->open_chunk(fsL_IB);
		u32 count = fs->r_u32();
		const u32 first = _IB.size();
		_IB.resize(first + count);
		for (u32 i = 0; i < count; i++)
		{
			u32 iCount = fs->r_u32();
			Msg("* [Loading IB] %d indices, %d Kb", iCount, (iCount * 2) / 1024);

			// Create and fill
			//BYTE*	pData		= 0;
			//R_CHK				(HW.pDevice->CreateIndexBuffer(iCount*2,dwUsage,D3DFMT_INDEX16,D3DPOOL_MANAGED,&_IB[i],0));
			//R_CHK				(_IB[i]->Lock(0,0,(void**)&pData,0));
			//			CopyMemory			(pData,fs().pointer(),iCount*2);
			//fs->r				(pData,iCount*2);
			//_IB[i]->Unlock		();

			//	TODO: DX10: Check fragmentation.
			//	Check if buffer is less then 2048 kb
			if (GammaGeometry::active())
			{
				GammaGeometry::buffer(!!_alternative, false, fs->tell(), iCount, 2);
				fs->advance(iCount * 2);
				continue;
			}
			BYTE* pData = xr_alloc<BYTE>(iCount * 2);
			fs->r(pData, iCount * 2);
			dx10BufferUtils::CreateIndexBuffer(&_IB[first + i], pData, iCount * 2);
			xr_free(pData);

			//			fs().advance		(iCount*2);
		}
		fs->close();
	}
}

void CRender::LoadVisuals(IReader* fs)
{
	IReader* chunk = 0;
	u32 index = 0;
	dxRender_Visual* V = 0;
	ogf_header H;

	while ((chunk = fs->open_chunk(index)) != 0)
	{
		chunk->r_chunk_safe(OGF_HEADER, &H, sizeof(H));
		V = Models->Instance_Create(H.type);
		V->Load(0, chunk, 0);
		Visuals.push_back(V);

		chunk->close();
		index++;
	}
}

struct b_portal
{
	u16 sector_front;
	u16 sector_back;
	svector<Fvector, 6> vertices;
};

void CRender::LoadSectors(IReader* fs, const GammaWorld::Location* location, CDB::Collector& CL)
{
	// allocate memory for portals
	u32 size = fs->find_chunk(fsL_PORTALS);
	R_ASSERT(0==size%sizeof(b_portal));
	u32 count = size / sizeof(b_portal);
	Portals.resize(base.portals + count);
	for (u32 c = 0; c < count; c++)
		Portals[base.portals + c] = xr_new<CPortal>();
	auto global = [&](u32 own) { return location ? location->sector(own) : own; };
	if (location && Sectors.empty()) Sectors.push_back(xr_new<CSector>()); // the open air

	// load sectors
	IReader* S = fs->open_chunk(fsL_SECTORS);
	for (u32 i = 0; ; i++)
	{
		IReader* P = S->open_chunk(i);
		if (0 == P) break;

		if (location && i == location->outdoor)
		{
			// The open air of the world consists of the open air of all locations.
			CSector part;
			part.load(*P);
			((CSector*)Sectors[0])->join(part);
			P->close();
			continue;
		}
		CSector* __S = xr_new<CSector>();
		__S->load(*P);
		R_ASSERT2(Sectors.size() == global(i), "The list of the world does not match the location");
		Sectors.push_back(__S);

		P->close();
	}
	S->close();

	// load portals
	if (count)
	{
		CDB::Collector own;
		fs->find_chunk(fsL_PORTALS);
		for (u32 i = 0; i < count; i++)
		{
			b_portal P;
			fs->r(&P, sizeof(P));
			for (auto& v : P.vertices) v.add(GammaWorld::shift);
			CPortal* __P = (CPortal*)Portals[base.portals + i];
			__P->Setup(P.vertices.begin(), P.vertices.size(),
			           (CSector*)getSector(global(P.sector_front)),
			           (CSector*)getSector(global(P.sector_back)));
			for (u32 j = 2; j < P.vertices.size(); j++)
				own.add_face_packed_D(
					P.vertices[0], P.vertices[j - 1], P.vertices[j],
					base.portals + i
				);
		}
		CL.append(own);
	}
}

void CRender::FinishSectors(CDB::Collector& CL)
{
	if (GammaWorld::active())
	{
		// Everything outside hangs on one node.
		auto* root = (FHierrarhyVisual*)Models->Instance_Create(MT_HIERRARHY);
		((CSector*)Sectors[0])->finish(*root);
		Visuals.push_back(root);
	}
	if (Portals.size())
	{
		if (CL.getTS() < 2)
		{
			Fvector v1, v2, v3;
			v1.set(-20000.f, -20000.f, -20000.f);
			v2.set(-20001.f, -20001.f, -20001.f);
			v3.set(-20002.f, -20002.f, -20002.f);
			CL.add_face_packed_D(v1, v2, v3, 0);
		}

		// build portal model
		rmPortals = xr_new<CDB::MODEL>();
		rmPortals->build(CL.getV(), int(CL.getVS()), CL.getT(), int(CL.getTS()));
	}
	else
	{
		rmPortals = 0;
	}

	// debug
	//	for (int d=0; d<Sectors.size(); d++)
	//		Sectors[d]->DebugDump	();

	pLastSector = 0;
}

void CRender::LoadSWIs(CStreamReader* base_fs)
{
	// allocate memory for portals
	if (base_fs->find_chunk(fsL_SWIS))
	{
		CStreamReader* fs = base_fs->open_chunk(fsL_SWIS);
		u32 item_count = fs->r_u32();

		const u32 first = SWIs.size();
		SWIs.resize(first + item_count);
		for (u32 c = 0; c < item_count; c++)
		{
			FSlideWindowItem& swi = SWIs[first + c];
			swi.reserved[0] = fs->r_u32();
			swi.reserved[1] = fs->r_u32();
			swi.reserved[2] = fs->r_u32();
			swi.reserved[3] = fs->r_u32();
			swi.count = fs->r_u32();
			VERIFY(NULL==swi.sw);
			swi.sw = xr_alloc<FSlideWindow>(swi.count);
			fs->r(swi.sw, sizeof(FSlideWindow) * swi.count);
		}
		fs->close();
	}
}

void CRender::Load3DFluid()
{
	//if (strstr(Core.Params,"-no_volumetric_fog"))
	if (!RImplementation.o.volumetricfog)
		return;

	string_path fn_game;
	if (FS.exist(fn_game, "$level$", "level.fog_vol"))
	{
		IReader* F = FS.r_open(fn_game);
		u16 version = F->r_u16();

		if (version == 3)
		{
			u32 cnt = F->r_u32();
			for (u32 i = 0; i < cnt; ++i)
			{
				dx103DFluidVolume* pVolume = xr_new<dx103DFluidVolume>();
				pVolume->Load("", F, 0);

				//	Attach to sector's static geometry
				CSector* pSector = (CSector*)detectSector(pVolume->getVisData().sphere.P);
				//	3DFluid volume must be in render sector
				VERIFY(pSector);

				dxRender_Visual* pRoot = pSector->root();
				//	Sector must have root
				VERIFY(pRoot);
				VERIFY(pRoot->getType() == MT_HIERRARHY);

				((FHierrarhyVisual*)pRoot)->children.push_back(pVolume);
			}
		}

		FS.r_close(F);
	}
}
