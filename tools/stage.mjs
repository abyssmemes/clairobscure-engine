// Prepare only the generated AXR tree. Keep legacy source encodings byte-for-byte.
import {execFileSync} from 'node:child_process';
import {existsSync, mkdirSync, readFileSync, writeFileSync, unlinkSync} from 'node:fs';
import {fileURLToPath} from 'node:url';
import {join} from 'node:path';
import {horizonShaders,bridgeShaders,scatterR4Shaders,volumeR4Shaders,waterR4Shaders,surfaceR4Shaders,cloudsR4Shaders} from './horizon-shaders.mjs';
import {patchEvents,ownerEvents,hudEvents,eventHeader} from './patch-events.mjs';
import {stageGammaLua} from './stage-gamma-lua.mjs';
import {patchDataTolerance,hudData,scopeData,particleDefinition} from './patch-data-tolerance.mjs';
import {patchLuaExports,weatherBoost,objectExports,levelExports,mapSpots,hudHands} from './patch-lua-exports.mjs';
import {patchAir,airHeader,airWorld,saveAir,loadAir} from './patch-air.mjs';
import {patchPhysics} from './patch-physics.mjs';

process.chdir(fileURLToPath(new URL('..',import.meta.url)));
const revision='823d7af77653d6ecd817d848ca5492dcab061558';
const git=(...args)=>execFileSync('git',['-C','Advanced-X-Ray',...args],{maxBuffer:8*1024*1024});
if(git('rev-parse','HEAD').toString().trim()!==revision)
  throw Error('Expected Advanced-X-Ray '+revision+'. Run git submodule update --init.');
const base='.build/axr', stamp=join(base,'.source');
const dir='SourcesAXR/xrEngine';
mkdirSync(base,{recursive:true});
if(!existsSync(stamp)) {
  const archive='.build/axr.tar';
  git('archive','-o','../'+archive,revision,'SourcesAXR','SDK');
  execFileSync('tar',['-xf',archive,'-C',base]);
  unlinkSync(archive);
  writeFileSync(stamp,revision);
}
if(readFileSync(stamp,'utf8')!==revision) throw Error('Different AXR revision in '+base);
const staged=new Set();
function put(name,buf) {
  staged.add(join(dir,name).replaceAll('\\','/'));
  const dest=join(base,dir,name);
  if(!existsSync(dest)||!readFileSync(dest).equals(buf)) writeFileSync(dest,buf);
}
// Profile the routine that actually executes. Its position in seqParallel
// changes with visibility, A-Life updates and AI requests.
const jobNames=new Map([
  ['../xrGame/Level.cpp',{'CLevel::script_gc':'lua_gc'}],
  ['../xrGame/alife_update_manager.cpp',{'CALifeUpdateManager::update':'alife'}],
  ['../xrGame/CustomMonster.cpp',{'CCustomMonster::Exec_Visibility':'visibility','CCustomMonster::update_sound_player':'sound_player'}],
  ['../xrGame/ai/stalker/ai_stalker.cpp',{'CAI_Stalker::update_object_handler':'object_handler'}],
  ['../xrGame/map_manager.cpp',{'CMapManager::Update':'map'}],
  ['../xrGame/GametaskManager.cpp',{'CGameTaskManager::UpdateTasks':'tasks'}],
  ['../xrGame/level_sounds.cpp',{'CLevelSoundManager::Update':'level_sound'}],
  ['../xrGame/detail_path_builder.h',{process_impl:'detail_path'}],
  ['../xrGame/level_path_builder.h',{process_impl:'level_path'}],
  ['../Layers/xrRender/HOM.cpp',{'CHOM::MT_RENDER':'occlusion'}]
]);
const namedFiles=new Set();
function frameSection(label,pattern){
  return [pattern,s=>'{const auto gammaStart=GammaThreadTrace::beginSection();\n        '+s+
    '\n        GammaThreadTrace::section("'+label+'",gammaStart);}'];
}
function partScope(name){
  return 'GammaThreadTrace::PartScope gammaPart(GammaThreadTrace::Part::'+name+');';
}
function measureBlock(name,pattern){
  return [pattern,s=>'{ '+partScope(name)+'\n        '+s+'\n    }'];
}
function measureValue(name,pattern){
  return [pattern,s=>'[&](){ '+partScope(name)+' return '+s+'; }()'];
}
function patch(name,edits) {
  const source=join(dir,name).replaceAll('\\','/');
  let src=git('show',revision+':'+source).toString('latin1');
  if(name==='../xrGame/Level.cpp'){
    edits=[...edits,
      // Both jobs read the game-thread A-Life identity index. Run in order in GRE.
      [/if \(g_mt_config.test\(mtMap\)\)\s*Device.seqParallel.push_back\s*\(fastdelegate::FastDelegate0<>\(m_map_manager,/,s=>s.replace('if (','if (!GammaPlayActive && ')],
      [/if \(g_mt_config.test\(mtMap\)\)\s*Device.seqParallel.push_back\s*\(fastdelegate::FastDelegate0<>\(m_game_task_manager,/,s=>s.replace('if (','if (!GammaPlayActive && ')],
      [/debug_renderer\(\)\.render\(\);/,s=>'extern void GammaDrawDebugObjects(CDebugRenderer&);GammaDrawDebugObjects(debug_renderer());\n\t'+s],
      [/CLevel::~CLevel\(\)\s*\{/,s=>s+'\n    extern void GammaClearDebugObjects();GammaClearDebugObjects();\n    extern void GammaReleaseCustomCamera();GammaReleaseCustomCamera();\n    GammaHands::clear();\n    extern ENGINE_API void GammaResetSurface();GammaResetSurface();\n    extern void GammaPlayReleaseLights();GammaPlayReleaseLights();\n    extern void GammaPlayReleaseLadders();GammaPlayReleaseLadders();\n    extern void GammaPlayResetTrigger();GammaPlayResetTrigger();\n    extern void GammaReportRelease();GammaReportRelease();'+
        '\n    extern void GammaReportSounds();GammaReportSounds();'],
      [/#include "pch_script.h"/,s=>s+'\n#include "../xrEngine/GammaFrameProfile.h"\n#include "GammaHands.h"'],
      [/void CLevel::ProcessGameEvents\s*\(\s*\)\s*\{/,s=>'#include "GammaSpawnStacks.inl"\n#include "../xrScripts/GammaBindTrace.h"\n'+s+
        '\n    GammaSpawnStacks::Batch gammaStacks;\n    GammaBindTrace::Batch gammaCalls(Device.dwFrame);'],
      [/cl_Process_Spawn\(P\);/,s=>'gammaStacks.packet();\n                    '+partScope('Spawn')+'\n                    '+s],
      [/cl_Process_Event\(dest, type, P\);/,s=>partScope('Event')+'\n                    '+s],
      frameSection('network',/ClientReceive\s*\(\s*\);/),
      frameSection('events',/ProcessGameEvents\s*\(\s*\);/),
      frameSection('scripts',/ai\(\)\.script_engine\(\)\.script_process\s*\(ScriptEngine::eScriptProcessorLevel\)->update\(\);/),
      [/void CLevel::OnFrame\s*\(\)/,s=>'#include "../xrEngine/GammaPlayGame.inl"\n'+s],
      [/GammaAtlasRefresh\(\*this\);/,s=>s+'\n        if(GammaPlayActive)GammaPlayPublish(*this);'],
      frameSection('atlas',/GammaAtlasRefresh\(\*this\);/),
      [/lua_gc\s*\(ai\(\)\.script_engine\(\)\.lua\(\), LUA_GCSTEP, psLUA_GCSTEP\);/,()=> '#include "GammaLuaStep.inl"']
    ];
  }
  if(jobNames.has(name)){
    namedFiles.add(name);
    const relative='../'.repeat(name.split('/').length-2)+'xrEngine/GammaWorkTag.h';
    edits=[...edits,[name.endsWith('.h')?/#pragma once/:/#include "(?:stdafx|pch_script)\.h"/i,
      s=>s+'\n#include "'+relative+'"']];
    for(const [fn,label] of Object.entries(jobNames.get(name))){
      edits.push([new RegExp('\\b'+fn+'\\s*\\([^()]*\\)\\s*\\{'),s=>s+'\n    GammaThreadTrace::mark("'+label+'");']);
    }
  }
  for(const [anchor,value] of edits) {
    const matches=src.match(new RegExp(anchor.source,'g'));
    if(matches?.length!==1) throw Error('Expected exactly one anchor in '+name+' for '+anchor);
    src=src.replace(anchor,()=>value(matches[0]));
  }
  put(name,Buffer.from(src,'latin1'));
}
for(const file of ['GammaPlay.h','GammaRigGroups.h','GammaPlayEngine.inl','GammaPlayStep.inl','GammaPlayDynamics.inl','GammaPlayProps.inl','GammaPlayAssemblies.inl','GammaPlayJoltSave.inl','GammaPlayCharacter.inl','GammaPlayLadders.inl','GammaPlayWater.inl','GammaPlayNavigation.inl','GammaPlaySkeleton.inl','GammaPlayAction.h','GammaPlayAction.inl','GammaTravel.inl','GammaPlayEntity.inl','GammaPlayGeometry.inl','GammaPlayGame.inl','GammaPlayLights.inl','GammaPlayInput.inl','GammaPlayR4.inl','GammaDeviceR4.inl'])put(file,readFileSync('engine/'+file));
const r4Only=code=>'\n#if defined(R_R4) && RENDER == R_R4\n'+code+'\n#endif\n';
for(const file of ['GammaRasterResources.inl','GammaRasterStreams.h'])
  put('../Layers/xrRender/'+file,readFileSync('engine/'+file));
put('../Layers/xrRender/GammaWetBinding.inl',readFileSync('engine/GammaWetBinding.inl'));
function streamBindings(count){
  return [
    [/#include "stdafx.h"/i,s=>s+r4Only('#include "GammaRasterStreams.h"')],
    [/[\s\S]+/,source=>{
      let n=0;
      const result=source.replace(/(\w+)\.create\s*\(([^,\n]+),\s*RCache\.Vertex\.Buffer\(\),\s*(RCache\.QuadIB|RCache\.Index\.Buffer\(\)|0|NULL)\s*\);/g,
        (s,name,decl,index)=>{
          ++n;
          const mode=index==='RCache.QuadIB'?'Quad':index==='RCache.Index.Buffer()'?'Dynamic':'None';
          return '\n#if defined(R_R4) && RENDER == R_R4\n    GammaRaster::bind('+name+','+decl.trim()+',GammaRaster::Indices::'+mode+');\n#else\n    '+s+'\n#endif\n';
        });
      if(n!==count)throw Error('Unexpected R4 dynamic stream binding count '+n+' vs '+count);
      return result;
    }]
  ];
}
for(const [name,count] of Object.entries({dxConsoleRender:1,dxFontRender:1,dxLensFlareRender:1,
    dxStatGraphRender:2,dxThunderboltRender:2,FLOD:1,ParticleEffect:1,r__sector_traversal:1,WallmarksEngine:1}))
  patch('../Layers/xrRender/'+name+'.cpp',streamBindings(count));
// Terrain LQ shares HQ's level mask. No detail, height or ripple textures.
patch('../Layers/xrRender/Blender_BmmD.cpp',[
  [/uber_deffer\s*\(C,\s*false,\s*"base",\s*"impl",\s*false,[^\n]+\);\s*(?=C\.r_dx10Texture\s*\("s_lmap")/,s=>s+
    'if (strstr(Core.Params,"-gamma_gre") || strstr(Core.Params,"-gamma_weather"))\n'+
    '            C.r_dx10Texture("s_puddles_mask", strconcat(sizeof(mask), mask, C.L_textures[0].c_str(), "_puddles_mask"));\n        ']
]);
patch('../Layers/xrRender/ResourceManager.cpp',[
  [/Shader\*\s*CResourceManager::Create\s*\(LPCSTR s_shader,[^)]*\)\s*\{/,s=>
    r4Only('#include "GammaRasterResources.inl"')+s+r4Only('    if(!HW.pDevice)return GammaRaster::describe(s_shader,s_textures,s_constants,s_matrices);')],
  [/void CResourceManager::Delete\(const Shader\* S\)\s*\{/,s=>s+r4Only('    if(!HW.pDevice)GammaRaster::forget(S);')],
  [/void CResourceManager::DeferredUpload\(\)\s*\{\s*if \(!RDEVICE.b_is_Ready\) return;/,s=>
    '#if defined(R_R4) && RENDER == R_R4\nnamespace GammaLevelResidency { bool deferTextureBatch(); }\n#endif\n'+s+
    '\n#if defined(R_R4) && RENDER == R_R4\n'+
    '    if(GammaLevelResidency::deferTextureBatch()){\n'+
    '        unsigned files=0;\n'+
    '        for(const auto& item:m_textures){\n'+
    '            if(!item.second->flags.bLoaded&&!item.second->pSurface&&item.first[0]!=\'$\')++files;\n'+
    '        }\n'+
    '        Msg("* GRE textures: native registered=%u deferred=%u",unsigned(m_textures.size()),files);\n'+
    '        return;\n    }\n#endif']
]);
// The normal shader binding already calls apply_load. Support direct surface
// reads during the native interval without allocating unrelated resources.
patch('../Layers/xrRenderDX10/dx10SH_Texture.cpp',[
  [/ID3DBaseTexture\*\s*CTexture::surface_get\s*\(\)\s*\{\s*if \(!this\)\s*return nullptr;/,s=>
    '#if defined(R_R4) && RENDER == R_R4\nnamespace GammaLevelResidency { bool deferred(); }\n#endif\n'+s+
    '\n#if defined(R_R4) && RENDER == R_R4\n'+
    '    if(HW.pDevice&&!flags.bLoaded&&!pSurface&&cName.size()&&cName.c_str()[0]!=\'$\'&&GammaLevelResidency::deferred())Load();\n#endif']
]);
patch('../Layers/xrRender/dxRenderDeviceRender.cpp',[
  [/RCache.OnDeviceCreate\s*\(\);/,s=>r4Only('    if(HW.pDevice)')+s],
  [/RCache.OnDeviceDestroy\s*\(\);/,s=>r4Only('    if(HW.pDevice)')+s],
  [/DUImpl.OnDeviceCreate\s*\(\);/,s=>r4Only('        if(HW.pDevice)')+s],
  [/void dxRenderDeviceRender::OnDeviceCreate\(LPCSTR shName\)/,s=>r4Only(
    'namespace GammaRaster { void activate(); }\n'+
    'void GammaCreateRasterResources(){\n    RCache.OnDeviceCreate();\n    GammaRaster::activate();\n    DUImpl.OnDeviceCreate();\n}')+s],
  ...['Begin','End'].map(name=>[new RegExp('void dxRenderDeviceRender::'+name+'\\(\\)\\s*\\{'),s=>s+r4Only('    if(!HW.pDevice)return;')]),
  [/void dxRenderDeviceRender::Clear\(\)\s*\{\s*#ifdef USE_DX11/,s=>s+'\n    if(!RCache.get_ZB())return;'],
  [/void dxRenderDeviceRender::ClearTarget\(\)\s*\{\s*#ifdef USE_DX11/,s=>s+'\n    if(!RCache.get_RT())return;'],
  [/if \(psDeviceFlags.test\(rsClearBB\)\)/,s=>s.replace('if (','if (RCache.get_RT() && ')],
  [/#include "dxRenderDeviceRender.h"/,s=>s+'\n#ifdef USE_DX11\n#include "../../xrEngine/GammaPlayR4.inl"\nnamespace GammaFrame12 {bool submitted(unsigned);}\n#endif'],
  [/HW\.m_pSwapChain->Present\(bUseVSync \? 1 : 0, 0\);/,s=>'if(!GammaPlayActive||!GammaFrame12::submitted(Device.dwFrame)){\n        if(GammaPlayActive){GammaPlayPresent();HW.pContext->Flush();}\n        else '+s+'\n        }']
]);
patch('EngineAPI.cpp',[
  // The host selects the embedded R4 module. Hardware validation happens on
  // the actual GRE queue, never via TestDX11Present and its throwaway window.
  [/xr_vector<xr_token> modes;/,s=>s+'\n    if(GammaPlayActive){\n'+
    '        vid_quality_token.emplace_back(xr_token("renderer_r4",5));\n'+
    '        vid_quality_token.emplace_back(xr_token(nullptr,-1));\n'+
    '        Msg("* GRE raster: host selected R4 without hardware probe");\n'+
    '        return;\n    }'],
  [/#include "EngineAPI.h"/,s=>s+'\n#include "GammaPlay.h"\nstatic HMODULE GammaPlayLoad(const char* file){\n    if(!GammaPlayActive)return LoadLibraryA(file);\n    wchar_t path[MAX_PATH];\n    DWORD n=GetModuleFileNameW(GetModuleHandleW(L"GammaXR.dll"),path,MAX_PATH);\n    if(!n||n>=MAX_PATH)return nullptr;\n    auto* leaf=wcsrchr(path,L\'\\\\\');\n    if(!leaf)return nullptr;\n    leaf[1]=0;\n    for(;*file&&n<MAX_PATH-1;++file,++n){*++leaf=wchar_t(*file);leaf[1]=0;}\n    return *file?nullptr:LoadLibraryExW(path,nullptr,LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR|LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);\n}\n#undef LoadLibrary\n#define LoadLibrary GammaPlayLoad']
]);
put('GammaDiagnostics.cpp',readFileSync('engine/GammaDiagnostics.cpp'));
for(const name of ['GammaWeatherProfile.inl','GammaWeatherR4.inl','GammaWetFields.inc'])put(name,readFileSync('engine/'+name));
put('GammaSunPositions.inl',readFileSync('engine/GammaSunPositions.inl'));
patch('Environment_misc.cpp',[...weatherBoost,
  [/if \(environment\.m_iSunDirMode < 2 \|\| isWFX\)[\s\S]*?pAdvancedSettings->r_float\(m_identifier\.c_str\(\), "sun_longitude"\)\)\);/,s=>
    'extern bool GammaApplySunPosition(float, Fvector&);\n\tif (!GammaApplySunPosition(exec_time, sun_dir)) {\n\t\t'+s.replaceAll('\n','\n\t')+'\n\t}']
]);
patch('Environment.cpp',[
  [/CEnvironment::CEnvironment\s*\(\)/,s=>'#include "GammaSunPositions.inl"\n'+s],
  [/m_iSunDirMode\s*=\s*READ_IF_EXISTS/,s=>'GammaSunPositions::load();\n\t'+s],
  [/if \(!::Render->is_sun_static\(\) && !m_iSunDirMode\)/,()=> 'if (!GammaApplySunPosition(fGameTime, CurrentEnv->sun_dir) && !::Render->is_sun_static() && !m_iSunDirMode)'],
  [/wetness_accum \+= 0\.000775f \* rain_density;/,()=> 'wetness_accum += 0.000775f * rain_density * GammaWeatherR4::wetnessStep();'],
  [/wetness_accum -= 0\.000425f;/,()=> 'wetness_accum -= 0.000425f * GammaWeatherR4::wetnessStep();'],
  [/#include "stdafx.h"/,s=>s+'\n#include "GammaPlay.h"'],
  [/void CEnvironment::OnFrame\s*\(\)/,s=>'#include "GammaWeatherR4.inl"\n'+s],
  // A dry open sky must not inherit lightning from the underlying AXR
  // descriptor. A bolt already in flight still finishes in OnFrame.
  [/eff_Thunderbolt->OnFrame\s*\(t_id,/,s=>
    'if(gammaWeatherActive && CurrentEnv->rain_density<=0.f && CurrentEnv->clouds_color.w<.5f)t_id=shared_str();\n    '+s],
  [/calculate_dynamic_sun_dir\s*\(\s*\);/,s=>s+'\n    const bool gammaWeatherActive=GammaWeatherR4::update(CurrentEnv,wetness_accum,fGameTime);\n    if(GammaPlayActive&&CurrentEnv){\n        const float prior=CurrentEnv->fog_density;\n        GammaPlayActive->lighting(GammaPlayActive->self,&CurrentEnv->sun_color.x,&CurrentEnv->fog_density,&CurrentEnv->ambient.x,&CurrentEnv->fog_color.x);\n        if(CurrentEnv->fog_density!=prior){\n            if(prior>0.f)CurrentEnv->lowland_fog_density*=CurrentEnv->fog_density/prior;\n            CurrentEnv->fog_near=(1.f-CurrentEnv->fog_density)*.85f*CurrentEnv->fog_distance;\n        }\n    }']
]);
for(const file of ['GammaHorizon.cpp','GammaHorizon.h','GammaTerrainPaint.inl','GammaHeightFile.h','GammaGroundPages.h','GammaFramePacer.h','GammaVideo.h','GammaHeadroom.h','GammaRegionPlan.h','GammaMemoryMonitor.inl','GammaLanding.inl','GammaDetail.h','GammaPageFeedback.h','GammaBackend12.h','GammaDevelop12.h','GammaUpscale12.h','GammaWaterTrail.h','GammaLightGrid.h','GammaScattering.h'])put(file,readFileSync('engine/'+file));
put('GammaForest.inl',readFileSync('engine/GammaForest.inl'));
put('GammaScene.inl',readFileSync('engine/GammaScene.inl'));
put('GammaTextures.inl',readFileSync('engine/GammaTextures.inl'));
put('GammaNature.inl',readFileSync('engine/GammaNature.inl'));
for(const name of ['GammaWeather.inc','GammaRayShadows.inl','GammaWeather.inl','GammaClouds.inl','GammaScatterVolume.inl','GammaLocalAir.inl','GammaAirProfile.inl','GammaAirEvents.inl','GammaMarsh.inl','GammaWalk.inl','GammaHud.inl','GammaGpuBudget.inl','GammaProbes.inl','GammaLampShadows.inl'])put(name,readFileSync('engine/'+name));
for(const name of ['GammaGroups.inl','GammaInstanceDraw.inl'])put(name,readFileSync('engine/'+name));
put('GammaHorizon.inc',horizonShaders());
put('GammaThreadTrace.inl',readFileSync('engine/GammaThreadTrace.inl'));
put('GammaWorkTag.h',readFileSync('engine/GammaWorkTag.h'));
put('GammaFrameProfile.h',readFileSync('engine/GammaFrameProfile.h'));
put('../xrGame/GammaSpawnStacks.inl',readFileSync('engine/GammaSpawnStacks.inl'));
stageGammaLua(base,put,patch);
put('../xrScripts/GammaBindTrace.h',readFileSync('engine/GammaBindTrace.h'));
put('../xrScripts/GammaBindTrace.inl',readFileSync('engine/GammaBindTrace.inl'));
patch('../xrScripts/luabind/src/class_rep.cpp',[
  [/#include "stdafx.h"/,s=>s+'\n#include "../../GammaBindTrace.inl"'],
  [/int luabind::detail::class_rep::gettable\(lua_State\* L\)\s*\{/,s=>s+
    '\n    static char property;\n    GammaBindTrace::Call gammaCall(&property,"luabind","gettable");'],
  [/int force_static_call = lua_toboolean\(L, lua_upvalueindex\(2\)\);/,s=>s+
    '\n    GammaBindTrace::Call gammaCall(rep,GammaBindTrace::active&&rep->crep?rep->crep->name():"method",rep->name);'],
  [/return o\.call\(L, force_static_call != 0\);/,s=>'gammaCall.invoke();\n            '+s]
]);
patch('../xrScripts/luabind/src/function.cpp',[
  [/#include "stdafx.h"/,s=>s+'\n#include "../../GammaBindTrace.h"'],
  [/bool ambiguous = false;/,s=>'GammaBindTrace::Call gammaCall(rep,"global",rep->name());\n        '+s],
  [/return ov_rep\.call\(L, ov_rep\.fun\);/,s=>'gammaCall.invoke();\n            '+s]
]);
put('../xrGame/GammaSoundIndex.inl',readFileSync('engine/GammaSoundIndex.inl'));
put('../xrGame/GammaSoundLookup.inl',readFileSync('engine/GammaSoundLookup.inl'));
patch('../xrGame/sound_player.cpp',[
  [/#include "stdafx.h"/,s=>s+'\n#include "../xrEngine/GammaFrameProfile.h"'],
  measureBlock('SoundParams',/sound_params\.m_priority\s*=\s*priority;[\s\S]*?sound_params\.m_data\s*=\s*data;/),
  measureBlock('SoundInsert',/m_sounds.insert\s*\(std::make_pair\(internal_type,std::make_pair\(sound_params,pair.second\)\)\);/)
]);
patch('../xrGame/script_game_object_inventory_owner.cpp',[
  [/#include "pch_script.h"/,s=>s+'\n#include "../xrEngine/GammaFrameProfile.h"'],
  [/LPCSTR CScriptGameObject::CharacterCommunity\s*\(\)\s*\{/,s=>s+'\n    '+partScope('Community')]
]);
patch('../xrGame/sound_collection_storage.h',[
  [/OBJECTS\s+m_objects;/,s=>s+'\n#include "GammaSoundIndex.inl"']
]);
patch('../xrGame/sound_collection_storage.cpp',[
  [/#include "object_broker.h"/,s=>s+'\n#include "../xrEngine/GammaFrameProfile.h"'],
  [/CSoundCollectionStorage\s*\*g_sound_collection_storage = 0;/,s=>s+
    '\nvoid GammaReportSounds(){if(g_sound_collection_storage&&strstr(Core.Params,"-gamma_threads"))g_sound_collection_storage->gammaReport();}'],
  [/CSoundCollectionStorage::object\s*\(const CSoundCollectionParams &params\)\s*\{/,s=>s+
    '\n    '+partScope('Collection')+'\n#include "GammaSoundLookup.inl"']
]);
put('../xrGame/GammaLuaStep.inl',readFileSync('engine/GammaLuaStep.inl'));
put('GammaWorld.inl',readFileSync('engine/GammaWorld.inl'));
put('GammaAtlasWalk.inl',readFileSync('engine/GammaAtlasWalk.inl'));
put('GammaPassWalk.inl',readFileSync('engine/GammaPassWalk.inl'));
put('GammaContactCheck.inl',readFileSync('engine/GammaContactCheck.inl'));
for(const name of ['GammaAccess.h','GammaAccess.inl','GammaGateCheck.inl'])put(name,readFileSync('engine/'+name));
put('../xrGame/GammaAccessLua.inl',readFileSync('engine/GammaAccessLua.inl'));
put('GammaNavigation.inl',readFileSync('engine/GammaNavigation.inl'));
put('GammaBatch.h',readFileSync('engine/GammaBatch.h'));
put('GammaBudget.h',readFileSync('engine/GammaBudget.h'));
put('GammaResourceProbe.inl',readFileSync('engine/GammaResourceProbe.inl'));
put('GammaNavSession.inl',readFileSync('engine/GammaNavSession.inl'));
put('GammaJourney.inl',readFileSync('engine/GammaJourney.inl'));
put('GammaCourier.inl',readFileSync('engine/GammaCourier.inl'));
put('GammaPatrolRules.h',readFileSync('engine/GammaPatrolRules.h'));
put('GammaDistrict.h',readFileSync('engine/GammaDistrict.h'));
put('GammaResidents.h',readFileSync('engine/GammaResidents.h'));
put('GammaResidents.inl',readFileSync('engine/GammaResidents.inl'));
put('GammaSave.h',readFileSync('engine/GammaSave.h'));
put('GammaSave.inl',readFileSync('engine/GammaSave.inl'));
for(const name of ['GammaRegistry.h','GammaRegistry.inl','GammaRegistryLua.inl','GammaReplay.inl'])put('../xrGame/'+name,readFileSync('engine/'+name));
// Map and task IDs index the same GRI1 table as the native save.
put('../xrGame/GammaTaskTarget.inl',readFileSync('engine/GammaTaskTarget.inl'));
patch('../xrGame/GameTask.h',[
  [/u16\s+m_map_object_id;/,()=> 'u16 m_map_object_id = u16(-1);'],
  [/void\s+CreateMapLocation\(bool on_load\);/,s=>s+'\n    u64 m_gamma_target = 0;\n    u16 SavedTarget();\n    void RestoreTarget();\n    void RefreshTarget();'],
  [/void\s+SetMapObjectID_script\s*\(int _id\)\s*\{[^}]*\}/,()=> 'void SetMapObjectID_script(int id);'],
  [/u16\s+GetMapObjectID\s*\(\)\s*\{[^}]*\}/,()=> 'u16 GetMapObjectID();']
]);
patch('../xrGame/GameTask.cpp',[
  [/#include "ui\/uitexturemaster.h"/,s=>s+'\n#include "GammaTaskTarget.inl"'],
  [/m_map_object_id\s*=\s*new_map_object_id;/,()=> 'SetMapObjectID_script(new_map_object_id);'],
  [/m_map_object_id\s*=\s*u16\(-1\);/,s=>s+'\n    m_gamma_target = 0;'],
  [/void CGameTask::CreateMapLocation\s*\( bool on_load \)\s*\{/,s=>s+'\n    m_map_object_id=GetMapObjectID();'],
  [/VERIFY\( m_linked_map_location \);/,s=>'if(gammaTaskWorld()&&!m_linked_map_location){RemoveMapLocations(true);return;}\n    '+s],
  [/ETaskState CGameTask::UpdateState\(\)\s*\{/,s=>s+'\n    RefreshTarget();'],
  [/save_data\s*\(m_map_object_id,\s*stream\);/,()=> 'const u16 target=SavedTarget();\n    save_data(target,stream);'],
  [/load_data\s*\(m_map_object_id,\s*stream\);/,s=>s+'\n    RestoreTarget();']
]);
patch('../xrGame/GameTask_script.cpp',[
  [/\.def\("set_map_object_id",\s*&CGameTask::SetMapObjectID_script\s*\)/,s=>s+'\n                .def("get_map_object_id",&CGameTask::GetMapObjectID)']
]);
patch('../xrGame/map_location.h',[mapSpots,
  [/u16\s+m_objectID;/,s=>s+'\n    u64 m_gamma_identity = 0;'],
  [/bool\s+Serializable\s*\(\) const \{[^}]*\}/,()=> 'bool Serializable() const;']
]);
patch('../xrGame/map_location.cpp',[
  [/#include "map_location.h"/,s=>s+'\n#include "GammaRegistry.h"'],
  [/m_objectID\s*=\s*object_id;/,s=>s+'\n    if(strstr(Core.Params,"-gamma_gre"))m_gamma_identity=GammaRegistry::identity(object_id);'],
  [/bool CMapLocation::Update\(\)[^\n]*\n\{/,s=>
    'bool CMapLocation::Serializable() const {\n'+
    '    if(!m_flags.test(eSerailizable))return false;\n'+
    '    if(!strstr(Core.Params,"-gamma_gre"))return true;\n'+
    '    return m_gamma_identity&&GammaRegistry::checkpointIdentity(m_objectID)==m_gamma_identity;\n'+
    '}\n\n'+s+'\n    if(m_gamma_identity&&GammaRegistry::identity(m_objectID)!=m_gamma_identity){m_owner_se_object=nullptr;return false;}']
]);
patchEvents(patch,put,readFileSync);
patchLuaExports(patch,put,readFileSync);
patchDataTolerance(patch);
put('../Layers/xrRenderPC_R4/GammaTargetProbe.inl',readFileSync('engine/GammaTargetProbe.inl'));
put('../Layers/xrRender/GammaParticleActions.inl',readFileSync('engine/GammaParticleActions.inl'));
put('../xrGame/GammaLevelLua.inl',readFileSync('engine/GammaLevelLua.inl'));
for(const file of ['GammaDetectorLua.inl','GammaNightVision.inl','GammaHands.h','GammaHands.inl'])put('../xrGame/'+file,readFileSync('engine/'+file));
patch('../xrGame/player_hud.cpp',[...hudData,
  // Monolith extends the six AXR slots with two optional idle layers.
  [/player_hud\* g_player_hud = NULL;/,s=>'enum : int { gammaAimIdle = move_anms_end, gammaIdle, gammaLayerCount };\n'+s],
  [/if \(pAdvancedSettings->section_exist\("hud_movement_layers"\)\)[\s\S]*?m_movement_layers\.push_back\(anm\);/,s=>
    'const bool gammaLayers = FS.path_exist("$gre_gamma$");\n\t'+
    'const auto* layerConfig = gammaLayers ? pSettings : pAdvancedSettings;\n\t'+
    'const int layerCount = gammaLayers ? int(gammaLayerCount) : int(move_anms_end);\n\t'+
    s.replaceAll('pAdvancedSettings->','layerConfig->').replaceAll('move_anms_end','layerCount')
      .replace('R_ASSERT2(layerConfig->line_exist', 'if (gammaLayers && !layerConfig->line_exist("hud_movement_layers", temp)) {\n'+
        '\t\t\t\tm_movement_layers.push_back(anm);\n\t\t\t\tcontinue;\n\t\t\t}\n\t\t\tR_ASSERT2(layerConfig->line_exist')
      .replace('anm->Load(tmp);','anm->Load(tmp);\n\t\t\tif (gammaLayers) Msg("* GRE GAMMA HUD layer %d: %s", i, layer_def);')],
  [/if \(pActor->AnyMove\(\) && need_blend\)[\s\S]*?if \(wep && wep->IsZoomed\(\)\)/,s=>
    s.replace('if (pActor->AnyMove() && need_blend)','if (need_blend && (pActor->AnyMove() || m_movement_layers.size() == gammaLayerCount))')
     .replace('if (wep && wep->IsZoomed())','if (m_movement_layers.size() == gammaLayerCount) {\n'+
       '\t\t\tm_movement_layers[wep && wep->IsZoomed() ? gammaAimIdle : gammaIdle]->Play();\n'+
       '\t\t\tif (!pActor->AnyMove()) return;\n\t\t}\n\t\tif (wep && wep->IsZoomed())')],
  [/player_hud\* g_player_hud = NULL;/,s=>s+'\n#include "GammaHands.inl"'],
  [/player_hud::~player_hud\(\)\s*\{/,s=>s+'\n    GammaHands::clear();'],
  [/::Render->add_Visual\s*\(m_model_2->dcast_RenderVisual\(\), true\);/,s=>s+
    '\n    GammaHands::render(m_model->dcast_PKinematics(),m_model_2->dcast_PKinematics(),m_transform,m_transform_2);'],
  [/m_attached_items\[0\]->m_parent_hud_item->UpdateHudAdditional\(trans\);/,s=>s+
    '\n    GammaHands::pose(trans,m_attached_items[0]?m_attached_items[0]->m_parent_hud_item:nullptr);']
]);
patch('../xrGame/Weapon.cpp',[...scopeData,
  [/!m_bAltZoomActive \? m_bAltZoomActive = true : m_bAltZoomActive = false;/,
    s=>s+'\n    GammaEvents::zoomType(this,m_bAltZoomActive);'],
  [/bool CWeapon::Action\(u16 cmd, u32 flags\)\s*\{/,s=>'#include "GammaHands.h"\n#include "GammaEvents.h"\n'+s+
    '\n    if((flags&CMD_START)&&(cmd==kWPN_FIRE||cmd==kWPN_ZOOM)&&GammaHands::raiseForInput(this))return true;\n    if((flags&CMD_START)&&cmd==kWPN_FIRE&&!GammaEvents::beforeFire(this))return true;']
]);
patch('../xrGame/CustomDetector.h',[
  [/void\s+HideDetector\s*\([^\n]+/,s=>s+'\n    void FinishHide(bool interrupt);']
]);
patch('../xrGame/CustomDetector.cpp',[
  [/ITEM_INFO::ITEM_INFO\(\)/,s=>'#include "GammaDevices.inl"\n\n'+s],
  [/SwitchState\s*\(eHidden\);\s*TurnDetectorInternal\s*\(false\);\s*g_player_hud->detach_item\s*\(this\);\s*if \(m_hideCallback\)\s*\{[^}]+\}/,()=>'FinishHide(false);'],
  [/void CCustomDetector::OnAnimationEnd/,s=>
    'void CCustomDetector::FinishHide(bool interrupt)\n{\n'+
    '    if (interrupt) {\n        m_bNeedActivation=false;\n'+
    '        if (IsHidden()) return;\n        StopCurrentAnimWithoutCallback();\n        SetPending(FALSE);\n    }\n'+
    '    SwitchState(eHidden);\n    TurnDetectorInternal(false);\n    g_player_hud->detach_item(this);\n'+
    '    auto notify=std::move(m_hideCallback);\n    ClearHideCallback();\n    if (notify) notify();\n}\n\n'+s]
]);
patch('../xrGame/script_game_object_script2.cpp',[
  [/#include "script_game_object.h"/,s=>s+'\n#include "GammaDetectorLua.inl"\n#include "GammaHands.h"'],
  [/\.def\("active_detector",[^\n]+/,s=>s+
    '\n        .def("add_attachment", &GammaHands::add)'+
    '\n        .def("remove_attachment", &GammaHands::remove)'+
    '\n        .def("show_detector", &GammaDetectorLua::show)'+
    '\n        .def("hide_detector", &GammaDetectorLua::hide)'+
    '\n        .def("force_hide_detector", &GammaDetectorLua::forceHide)']
]);
patch('../xrGame/CameraFirstEye.h',[
  [/void\s+LookAtPoint\s*\([^\n]+/,s=>s+'\n    void StopLookAtPoint() { lookat_active = false; }']
]);
patch('../xrGame/script_game_object_script3.cpp',[...objectExports,
  [/#include "script_game_object.h"/,s=>s+'\n#include "Actor.h"\n#include "CameraFirstEye.h"\n'+
    'static void GammaStopLook(CScriptGameObject* object) {\n'+
    '    auto* actor = smart_cast<CActor*>(&object->object());\n'+
    '    if (actor) if (auto* eye = smart_cast<CCameraFirstEye*>(actor->cam_FirstEye())) eye->StopLookAtPoint();\n}'],
  [/\.def\("actor_look_at_point",[^\n]+/,s=>s+'\n        .def("actor_stop_look_at_point", &GammaStopLook)']
]);
patch('../xrGame/key_binding_registrator_script.cpp',[
  [/int dik_to_bind\(int dik\)/,s=>
    'static int GammaBinding(int action, int index) {\n'+
    '    if (action<0 || action>=bindings_count || index< -1 || index>1) return 0;\n'+
    '    return get_action_dik(static_cast<EGameActions>(action),index);\n}\n'+
    'static int GammaPrimaryBinding(int action) { return GammaBinding(action,-1); }\n'+s],
  [/def\("dik_to_bind",\s*&dik_to_bind\),/,s=>s+
    '\n        def("bind_to_dik", &GammaBinding),\n        def("bind_to_dik", &GammaPrimaryBinding),'],
  // Actions AXR implements but does not name for scripts. An absent name is
  // nil in Lua, which breaks tables keyed by key_bindings values.
  [/value\("kNIGHT_VISION",\s*int\(kNIGHT_VISION\)\),/,s=>s+[
    'ACTIVE_JOBS','ARTEFACT','CHAT_TEAM','DETECTOR','FREELOOK','NEXT_SLOT','PAUSE','PREV_SLOT','QUICK_LOAD','QUICK_SAVE',
    'QUICK_USE_1','QUICK_USE_2','QUICK_USE_3','QUICK_USE_4','SHOW_ADMIN_MENU','SPEECH_MENU_0','SPEECH_MENU_1','SPRINT_TOGGLE',
    'VOTE','VOTENO','VOTEYES','VOTE_BEGIN','WPN_FIREMODE_NEXT','WPN_FIREMODE_PREV','WPN_ZOOM_DEC','WPN_ZOOM_INC',
    ...Array.from({length:25},(_,i)=>'CUSTOM'+(i+1)),'SAFEMODE'
  ].map(name=>'\n\t\t\t\tvalue("k'+name+'", int(k'+name+')),').join('')]
]);
patch('../xrGame/level_script.cpp',[...levelExports,
  [/float get_time_factor\(\)\s*\{/,s=>s+
    '\n    // GAMMA callbacks run on the server before the client game state exists.\n'+
    '    if (g_pGameLevel && !Level().game && Level().Server && Level().Server->game && FS.path_exist("$gre_gamma$"))\n'+
    '        return Level().Server->game->GetGameTimeFactor();'],
  // Upstream constructs both class bindings but discards their scope. Returning
  // an unregistered CEnvironment* through level.environment then aborts Lua.
  [/class_<CEnvDescriptor>\("CEnvDescriptor"\)[\s\S]*?\.def\("current",\s*current_environment\);/,s=>
    'module(L)[\n    '+s.slice(0,-1).replace('.def_readonly("fog_density",',
      '.def_readonly("rain_density", &CEnvDescriptor::rain_density)\n'+
      '        .def_readonly("fog_distance", &CEnvDescriptor::fog_distance)\n'+
      '        .def_readonly("wind_velocity", &CEnvDescriptor::wind_velocity)\n'+
      '        .def_readonly("wind_direction", &CEnvDescriptor::wind_direction)\n'+
      '        .def_readonly("sun_shafts_intensity", &CEnvDescriptor::m_fSunShaftsIntensity)\n'+
      '        .def_readonly("sky_color", &CEnvDescriptor::sky_color)\n'+
      '        .def_readonly("ambient", &CEnvDescriptor::ambient)\n'+
      '        .def_readonly("fog_density",')+'\n    ];'],
  [/void CLevel::script_register\(lua_State \*L\)/,s=>'#include "GammaEvents.inl"\n#include "GammaHands.h"\n#include "GammaLevelLua.inl"\nextern ENGINE_API bool GammaSetSurface(const char*,int);\nextern ENGINE_API void GammaResetSurface();\nextern void GammaSetNightFactor(float);\n'+s],
  [/def\("send_event_key_press",/,s=>
    'def("press_action", &GammaLevelLua::press),\n'+
    '        def("release_action", &GammaLevelLua::release),\n'+
    '        def("gamma_set_surface", &GammaSetSurface),\n'+
    '        def("gamma_reset_surface", &GammaResetSurface),\n'+
    '        def("actor_moving_state", &GammaLevelLua::movement),\n'+
    '        def("get_env_rads", &GammaLevelLua::radiation),\n'+
    '        def("iterate_nearest", &GammaLevelLua::nearest),\n        '+s],
  [/class_< xrTime >\("CTime"\)/,s=>
    'class_<GammaHands::Attachment>("hand_attachment")\n'+
    '        .def("valid", &GammaHands::Attachment::valid)\n'+
    '        .def("set_type", &GammaHands::Attachment::type)\n'+
    '        .def("set_parent_bone", &GammaHands::Attachment::bone)\n'+
    '        .def("set_scale", &GammaHands::Attachment::scale),\n'+
    '    def("actor_weapon_lowered", &GammaHands::lowered),\n'+
    '    def("actor_lower_weapon", &GammaHands::lower),\n    '+s],
  [/def\("play_hud_motion",/,s=>'def("set_nv_lumfactor", &GammaSetNightFactor),\n        def("play_hud_motion", &GammaLevelLua::motion),\n        '+s],
  [/void CLevel::script_register\(lua_State \*L\)/,s=>'#include "GammaRegistryLua.inl"\n#include "GammaRayPick.inl"\n#include "GammaCustomCamera.inl"\n#include "GammaDebugObjects.inl"\n'+s],
  [/def\("get_saves_lock_status",\s*get_saves_lock_status\)\s*\];/,s=>s+'\n    if(FS.path_exist("$gre_gamma$")){GammaRegisterRayPick(L);GammaRegisterCustomCamera(L);GammaRegisterDebugObjects(L);}\n    if(strstr(Core.Params,"-gamma_yanov"))GammaRegistry::exportScripts(L);else if(strstr(Core.Params,"-gamma_gre"))GammaRegistry::exportIdentity(L);']
]);
// Each HUD layer owns exactly one animator. Keep AXR's allocator and make
// the nested motion/envelope teardown run even on constructor failure.
patch('../xrGame/player_hud.h',[hudHands,
  // CObjectAnimator initializes its name to "", including absent GAMMA slots.
  [/if \(!anm->Name\(\)\)/,()=> 'if (!anm->Name() || !*anm->Name())'],
  [/#include "\.\.\/xrEngine\/ObjectAnimator.h"/,s=>s+'\n#include <memory>'],
  [/struct movement_layer\s*\{/,s=>
    'struct GammaAnimatorDelete {\n'+
    '    void operator()(CObjectAnimator* p) const noexcept { xr_delete(p); }\n'+
    '};\n'+s],
  ...['movement_layer','script_layer'].map(name=>[
    new RegExp('struct '+name+'\\s*\\{[^{}]*CObjectAnimator\\* anm;[^{}]*\\{[^{}]*anm = xr_new<CObjectAnimator>\\(\\);'),
    s=>s.replace('CObjectAnimator* anm;', 'std::unique_ptr<CObjectAnimator,GammaAnimatorDelete> anm;')
        .replace('anm = xr_new<CObjectAnimator>();','anm.reset(xr_new<CObjectAnimator>());')
  ])
]);
// These rows are detached and reattached when the selected item changes.
// SetAutoDelete(false) leaves the panel responsible for deleting them.
patch('../xrGame/ui/UIInventoryItemParams.cpp',[
  [/m_textArtefacts\.clear\(\);\s*m_stArtefacts\.clear\(\);/,()=>
    'for(auto*& text : m_textArtefacts) xr_delete(text);\n'+
    '    for(auto*& icon : m_stArtefacts) xr_delete(icon);']
]);
patch('../xrGame/ActorCondition.cpp',[
  [/#include "pch_script.h"/,s=>s+'\n#include "CharacterPhysicsSupport.h"'],
  [/float radiation_influence\s*=\s*GetInjuriousMaterialDamage\(\);/,s=>
    s+'\n    extern void GammaMotionExposure(const CPHMovementControl*,float&,float&,float&,float&);\n'+
    '    GammaMotionExposure(m_object->character_physics_support()->get_movement(), radiation_influence, psy_influence, fire_influence, acid_influence);']
]);
patch('../xrGame/ActorInput.cpp',[
  [/if \(!GameConstants::GetMultiItemPickup\(\)\)\s*m_bPickupMode = true;/,s=>
    'if(Level().IR_GetKeyState(DIK_LSHIFT)){\n'+
    '        extern bool GammaActorGrabRig(CPHMovementControl*,CPhysicsShellHolder*,u16);\n'+
    '        auto& hit=HUD().GetCurrentRayQuery();\n'+
    '        if(GammaActorGrabRig(character_physics_support()->get_movement(),smart_cast<CPhysicsShellHolder*>(hit.O),u16(hit.element)))return;\n'+
    '    }\n    '+s],
  [/#include "stdafx.h"/,s=>s+'\n#include "GammaRegistry.h"'],
  [/if \(!GameConstants::GetMultiItemPickup\(\)\)\s*m_bPickupMode = true;/,s=>
    'if(strstr(Core.Params,"-gamma_yanov")&&!m_pUsableObject&&!m_pPersonWeLookingAt&&!m_pInvBoxWeLookingAt&&\n'+
    '       !m_pObjectWeLookingAt&&!character_physics_support()->get_movement()->PHCapture()&&GammaRegistry::use())return;\n    '+s]
]);
// Monolith does not index CoP info_portion definitions on startup.
// Keep the known-info registry, network messages and script callbacks.
patch('../xrGame/xrgame_dll_detach.cpp',[
  [/CInfoPortion::InitInternal\s*\(\);/,s=>'if(!FS.path_exist("$gre_gamma$")) '+s],
  [/CInfoPortion::DeleteSharedData\s*\(\);\s*CInfoPortion::DeleteIdToIndexData\s*\(\);/,s=>'if(!FS.path_exist("$gre_gamma$")){\n        '+s+'\n    }']
]);
patch('../xrGame/inventory_owner_info.cpp',[
  [/CInfoPortion info_portion;\s*info_portion.Load\(info_id\);/,s=>'if(!FS.path_exist("$gre_gamma$")){\n        '+s+'\n    }']
]);
patch('../xrGame/console_commands.cpp',[
  // cfg_save may query language before Execute ever populated the token cache.
  [/CCC_GameLanguage\(pcstr N\)[^\n]+/,s=>s+
    '\n\tvoid Status(TStatus& out) override {\n\t\tout[0] = 0;\n\t\tif (GetToken()) CCC_Token::Status(out);\n\t}'+
    '\n\tvoid Info(TInfo& out) override {\n\t\tout[0] = 0;\n\t\tif (GetToken()) CCC_Token::Info(out);\n\t}'],
  ...['Giveinfo','Disinfo'].map(cmd=>[
    new RegExp('class CCC_'+cmd+' :[\\s\\S]*?virtual void fill_tips\\(vecTips& tips, u32 mode\\)\\s*\\{'),
    s=>s+'\n        if(FS.path_exist("$gre_gamma$"))return;'
  ]),
  [/#include "pch_script.h"/,s=>s+'\n#include "../xrEngine/GammaSave.h"'],
  [/if \(g_saves_locked\)/,s=>'if(strstr(Core.Params,"-gamma_yanov")&&!GammaSave::canSave())return;\n        '+s]
]);
// Fixed streams for checkpoint replay only. Live play keeps the AXR seeds.
for(const [file,seed] of [['alife_simulator_base.cpp',45402],['alife_spawn_registry.cpp',45403]]){
  patch('../xrGame/'+file,[
    [/u32\(CPU::QPC\(\) & 0xffffffff\)/,s=>
      '(strstr(Core.Params,"-gamma_replay_world")&&strstr(Core.Params,"-gamma_smoke")&&strstr(Core.Params,"-gamma_gate_resume")?'+seed+'u:'+s+')']
  ]);
}
patch('../xrGame/alife_simulator_base2.cpp',[eventHeader,
  [/object->on_unregister\s*\(\);/,s=>'GammaEvents::removed(object);\n    '+s],
  [/#include "stdafx.h"/,s=>s+'\n#include "GammaRegistry.h"'],
  [/\bobjects\(\)\.add\s*\(object\);/,s=>s+'\n    if(strstr(Core.Params,"-gamma_yanov")||strstr(Core.Params,"-gamma_gre"))GammaRegistry::bind(object->ID);'],
  [/\bobjects\(\)\.remove\s*\(object->ID\);/,s=>s+'\n    if(strstr(Core.Params,"-gamma_yanov")||strstr(Core.Params,"-gamma_gre"))GammaRegistry::release(object->ID);']
]);
patch('../xrGame/alife_object_registry.cpp',[
  [/#include "stdafx.h"/,s=>s+'\n#include "GammaRegistry.h"'],
  [/\+\+object_count;/,s=>s+'\n    GammaRegistry::capture(object->ID,object->ID_Parent,*object->s_name);']
]);
// Embedded Play already reports loading through the host. Do not instantiate
// the standalone CoP screen on a new game or a simulator restart.
const standaloneLoadingScreen=[/pApp->SetLoadingScreen\(xr_new<UILoadingScreen>\(\)\);/,s=>'if (!GammaPlayActive) '+s];
patch('../xrGame/game_sv_single.cpp',[
  [/#include "stdafx.h"/,s=>s+'\n#include "../xrEngine/GammaPlay.h"'],
  standaloneLoadingScreen
]);
patch('../xrGame/GamePersistent.cpp',[
  // Stock code indexes past the material list when a model names an unknown one.
  [/bd\.game_mtl_idx\s*= GMLib\.GetMaterialIdx\(\*bd\.game_mtl_name\);/,s=>`if (GMLib.GetMaterialIt(*bd.game_mtl_name) == GMLib.LastMaterial()) {
					Msg("! GRE model material [%s] is not in gamemtl.xr, default_object is used", *bd.game_mtl_name);
					bd.game_mtl_idx = def_idx;
					continue;
				}
				`+s],
  standaloneLoadingScreen,
  [/#include "gamepersistent.h"/,s=>s+'\n#include "../xrEngine/GammaPlay.h"\n#include "saved_game_wrapper.h"'],
  [/CGamePersistent::CGamePersistent\(void\)\s*\{/,s=>s+[
    '',
    '    if(GammaPlayActive)GammaPlayActive->checkSave=[](const char* name,wchar_t* out,unsigned capacity)->bool{',
    '        if(!CSavedGameWrapper::saved_game_exist(name)||!CSavedGameWrapper::valid_saved_game(name))return false;',
    '        string_path path;',
    '        CSavedGameWrapper::saved_game_full_name(name,path);',
    '        return MultiByteToWideChar(CP_ACP,0,path,-1,out,int(capacity))>0;',
    '    };'
  ].join('\n')]
]);
patch('../xrGame/alife_storage_manager.cpp',[airHeader,eventHeader,
  // Correlate start-of-game saves with frame outliers during an editor probe.
  [/void CALifeStorageManager::save\s*\(LPCSTR save_name_no_check,\s*bool update_name\)\s*\{/,s=>s+
    '\n    const bool gammaMeasureSave = strstr(Core.Params,"-gamma_godot_check")!=nullptr;\n'+
    '    LARGE_INTEGER gammaStart{},gammaPacked{},gammaCompressed{},gammaEnd{};\n'+
    '    if(gammaMeasureSave)QueryPerformanceCounter(&gammaStart);'],
  [/source_count\s*=\s*stream.tell\(\);/,s=>'if(gammaMeasureSave)QueryPerformanceCounter(&gammaPacked);\n        '+s],
  [/dest_count\s*=\s*rtc_compress\([^;]+\);/,s=>s+'\n        if(gammaMeasureSave)QueryPerformanceCounter(&gammaCompressed);'],
  [/FS.w_close\s*\(writer\);/,s=>s+
    '\n    if(GammaPlayActive&&xr_strlen(save_name)==25&&!strncmp(save_name,"gre_",4))\n'+
    '        xr_strcpy(GammaPlayActive->savedCheckpoint,save_name);\n'+
    '\n    if(gammaMeasureSave){\n'+
    '        QueryPerformanceCounter(&gammaEnd);\n'+
    '        Msg("* Gamma save timing: %u %lld %lld %lld",Device.dwFrame,gammaPacked.QuadPart-gammaStart.QuadPart,\n'+
    '            gammaCompressed.QuadPart-gammaPacked.QuadPart,gammaEnd.QuadPart-gammaCompressed.QuadPart);\n    }'],
  [/#include "script_vars_storage.h"/,s=>s+'\n#include "../xrEngine/GammaSave.h"\n#include "../xrEngine/GammaPlay.h"\n#include "GammaRegistry.inl"'],
  [/objects\(\)\.save\s*\(stream\);/,s=>'if(strstr(Core.Params,"-gamma_yanov")||strstr(Core.Params,"-gamma_gre"))GammaRegistry::begin();\n        '+s],
  [/objects\(\)\.load\s*\(source\);/,s=>
    'if(strstr(Core.Params,"-gamma_replay_world")&&strstr(Core.Params,"-gamma_smoke")&&strstr(Core.Params,"-gamma_gate_resume")){\n'+
    '        ::Random.seed(45401); Msg("* Gamma replay: xr seed 45401");\n    }\n    '+s+
    '\n    const bool gammaGRE=strstr(Core.Params,"-gamma_gre")!=nullptr;\n    if(gammaGRE)GammaRegistry::newGame();\n    const bool gammaValid=(!gammaGRE&&!strstr(Core.Params,"-gamma_yanov"))||GammaRegistry::read(source,objects().objects(),time_manager().game_time());'],
  [/xr_strcpy\s*\(g_last_saved_game,\s*save_name\);\s*string_path\s+save;/,()=> 'string_path save;'],
  [/g_ScriptVars\.save\s*\(stream\);/,s=>'GammaEvents::signal("save_state");\n        '+s+saveAir+'\n        if(((strstr(Core.Params,"-gamma_yanov")||strstr(Core.Params,"-gamma_gre"))&&!GammaRegistry::write(stream,time_manager().game_time()))||(strstr(Core.Params,"-gamma_yanov")&&!GammaSave::write(stream))){\n'+
    '            xr_strcpy(m_save_name,save);\n            return;\n        }\n        xr_strcpy(g_last_saved_game,save_name);'],
  [/registry\(\)\.load\s*\(source\);/,s=>s+'\n    if(gammaGRE)GammaRegistry::finishReferences();'],
  [/g_ScriptVars\.load\s*\(source\);/,s=>s+'\n    GammaEvents::signal("load_state");'+loadAir+'\n    if(strstr(Core.Params,"-gamma_yanov"))GammaSave::read(source,gammaValid);']
]);
// Keep the original return value, short circuit and order of all callbacks.
patch('IGame_ObjectPool.cpp',[
  [/#include "stdafx.h"/,s=>s+'\n#include "GammaFrameProfile.h"'],
  measureBlock('Load',/O->cNameSect_set\s*\(name\);\s*O->Load\s*\(name\);/)
]);
patch('../xrGame/GameObject.cpp',[
  [/#include "pch_script.h"/,s=>s+'\n#include "../xrEngine/GammaFrameProfile.h"\n#include "../xrScripts/GammaBindTrace.h"'],
  measureBlock('Reload',/reload\s*\(\*cNameSect\(\)\);\s*CScriptBinder::reload\s*\(\*cNameSect\(\)\);\s*reinit\s*\(\);\s*CScriptBinder::reinit\s*\(\);/),
  measureBlock('Restore',/net_Load\s*\(ireader\);/),
  [/return\s*\(CScriptBinder::net_Spawn\(DC\)\);/,s=>'{ '+partScope('Binder')+' GammaBindTrace::Binder gammaBinder;\n        '+s+'\n    }']
]);
const spawnEdits=[eventHeader,
  [/#include "pch_script.h"/,s=>s+'\n#include "../xrEngine/GammaFrameProfile.h"'],
  measureValue('Entity',/F_entity_Create\s*\(\*s_name\)/),
  measureBlock('Decode',/E->Spawn_Read\s*\(P\);\s*if \(E->s_flags.is\(M_SPAWN_UPDATE\)\)\s*E->UPDATE_Read\s*\(P\);/),
  measureValue('Create',/Objects.Create\s*\(\*E->s_name\)/),
  measureValue('Init',/O->net_Spawn\s*\(E\)/),
  measureBlock('Callback',/client_spawn_manager\(\).callback\(O\);/),
  [/client_spawn_manager\(\).callback\(O\);/,s=>s+'\n        GammaEvents::spawn(O);'],
  measureBlock('Ownership',/cl_Process_Event\(E->ID_Parent, GE_OWNERSHIP_TAKE, GEN\);/)
];
// Replayed client construction and flock direction use independent streams.
// Nested scopes restore their caller's sequence, including early returns.
for(const [path,method,key,stream] of [
  ['Level_network_spawn.cpp',/void CLevel::g_sv_Spawn\s*\(CSE_Abstract\* E\)\s*\{/,'E->ID',4],
  ['ai/crow/ai_crow.cpp',/void CAI_Crow::shedule_Update\s*\(u32 DT\)\s*\{/,'ID()',5]
]){
  const up=path.startsWith('ai/')?'../../':'';
  patch('../xrGame/'+path,[
    ...(path==='Level_network_spawn.cpp'?spawnEdits:[]),
    [/#include "pch_script.h"/,s=>s+'\n#include "'+up+'GammaRegistry.h"\n#include "'+up+'../xrEngine/GammaReplayClock.h"'],
    [method,s=>s+'\n    GammaReplayClock::Scope gammaStream(Device.dwFrame,'+stream+
      ',GammaReplayClock::active()?GammaRegistry::identity('+key+'):0);']
  ]);
}
// Psy-dog illusions are network children. Keep all actual spawn and
// destruction requests on the original monster's Think path.
put('../xrGame/ai/monsters/pseudodog/GammaPsyDog.inl',readFileSync('engine/GammaPsyDog.inl'));
patch('../xrGame/ai/monsters/pseudodog/psy_dog.h',[
  [/u8\s+get_phantoms_count\s*\(\);/,s=>s+'\n    int GammaPhantoms(int command,int value);\nprivate:\n    int m_gamma_requested=-1;\n    bool GammaThinkPhantoms();\npublic:']
]);
patch('../xrGame/ai/monsters/pseudodog/psy_dog.cpp',[
  [/#include "psy_dog.h"/,s=>s+'\n#include "../../../GammaRegistry.h"\n#include "../../../../xrEngine/GammaPlay.h"'],
  [/BOOL CPsyDog::net_Spawn\(CSE_Abstract \*dc\)\s*\{\s*if \(!inherited::net_Spawn\(dc\)\) return FALSE;/,s=>s+
    '\n    const u64 order=GammaRegistry::monsterRule(ID(),GammaRegistry::MonsterRule::Pack);'+
    '\n    if(order&&g_Alive())m_gamma_requested=int(order)-2;'],
  [/m_parent_id\s*=\s*se_monster->m_spec_object_id;/,s=>s+
    '\n    const u64 parentKey=GammaRegistry::monsterRule(ID(),GammaRegistry::MonsterRule::PhantomOwner);'+
    '\n    if(parentKey)m_parent_id=GammaRegistry::resolve(parentKey);'],
  [/VERIFY\s*\(m_parent_id != 0xffff\);\s*try_to_register_to_parent\(\);/,()=> 'if(m_parent_id!=0xffff)try_to_register_to_parent();'],
  [/m_storage\.push_back\(phantom\);/,s=>s+'\n    if(GammaPlayActive){\n'+
    '        GammaRegistry::setMonsterRule(phantom->ID(),GammaRegistry::MonsterRule::PhantomOwner,GammaRegistry::identity(ID()));\n'+
    '        // A restored child did not go through spawn_phantom on this client.\n'+
    '        unsigned occupied=0;\n'+
    '        for(unsigned i=0;i<m_max_phantoms_count;++i)if(m_phantoms_die_time[i]==s_phantom_alive_flag)++occupied;\n'+
    '        if(occupied<m_storage.size())for(unsigned i=0;i<m_max_phantoms_count;++i){\n'+
    '            if(m_phantoms_die_time[i]==s_phantom_alive_flag)continue;\n'+
    '            m_phantoms_die_time[i]=s_phantom_alive_flag;break;\n'+
    '        }\n    }'],
  [/void CPsyDog::Think\(\)/,s=>'#include "GammaPsyDog.inl"\n'+s],
  [/m_aura->update_schedule\(\);/,s=>s+'\n    if(GammaThinkPhantoms())return;'],
  [/void CPsyDog::reinit\(\)\s*\{/,s=>s+'\n    m_gamma_requested=-1;'],
  [/void CPsyDog::delete_all_phantoms\(\)\s*\{/,s=>s+'\n    for(unsigned i=0;i<m_max_phantoms_count;++i)\n        if(m_phantoms_die_time[i]==s_phantom_alive_flag)m_phantoms_die_time[i]=time();'],
  // A child can arrive after death or after the parent's network slot changed.
  [/VERIFY\(dog\);\s*if \(!dog\) return;/,()=>'if(!dog||dog->getDestroy()||!dog->g_Alive()){m_parent_id=0xffff;return;}'],
  [/if \(m_time_spawned \+ pmt_time_wait_parent > time\(\)\)/,()=>'if(time()-m_time_spawned>=pmt_time_wait_parent)'],
  [/if \(is_wait_to_destroy_object\(\)\) return;\s*inherited::Think\(\);\s*try_to_register_to_parent\(\);/,s=>s+'\n    if(is_wait_to_destroy_object()){destroy_from_parent();return;}'],
  [/m_time_spawned\s*=\s*time\(\);/,s=>s+'\n    if(is_wait_to_destroy_object())destroy_from_parent();'],
  [/void CPsyDogPhantom::destroy_from_parent\(\)\s*\{/,s=>s+'\n    m_parent=nullptr;']
]);
// A hovering monster chooses a new deadline and altitude together. Those
// draws must not depend on how much randomness earlier AI updates consumed.
patch('../xrGame/ai/monsters/poltergeist/poltergeist.h',[
  [/bool\s+is_hidden\s*\(\)\s*\{return state_invisible;\}/,s=>s+'\n    int GammaForm(int command);\n    bool gammaRestoreSolid=false;\n    bool GammaDissolves() const {return !m_bPolterVisibleDie;}']
]);
patch('../xrGame/ai/monsters/poltergeist/poltergeist.cpp',[
  [/#include "poltergeist.h"/,s=>s+'\n#include "../../../../xrEngine/GammaPlay.h"'],
  [/BOOL CPoltergeist::net_Spawn\s*\(CSE_Abstract\* DC\)[\s\S]*?ability\(\)->on_hide\(\);/,s=>s+
    '\n    gammaRestoreSolid=GammaRegistry::monsterRule(ID(),GammaRegistry::MonsterRule::Form)==2;'],
  [/void CPoltergeist::shedule_Update\(u32 dt\)\s*\{/,s=>s+
    '\n    if(gammaRestoreSolid&&g_Alive()&&!getDestroy()){\n        Show();\n        gammaRestoreSolid=is_hidden();\n    }'],
  [/void CPoltergeist::Show\(\)/,s=>[
    'int CPoltergeist::GammaForm(int command){',
    '    if(!g_Alive()||getDestroy()||H_Parent())return -1;',
    '    if(command==-1)return is_hidden()?0:1;',
    '    if(command<0||command>3||!GammaRegistry::identity(ID()))return -1;',
    '    const bool initial=command>=2;',
    '    if(initial)command-=2;',
    '    if(initial&&GammaRegistry::monsterRule(ID(),GammaRegistry::MonsterRule::Form))return command;',
    '    if(command==0)Hide();else Show();',
    '    if(int(!is_hidden())!=command)return -1;',
    '    gammaRestoreSolid=false;',
    '    if(!initial)GammaRegistry::setMonsterRule(ID(),GammaRegistry::MonsterRule::Form,command+1);',
    '    return command;',
    '}',
    'bool GammaDissolvingPoltergeist(CEntityAlive* npc){',
    '    auto* ghost=smart_cast<CPoltergeist*>(npc);',
    '    return ghost&&ghost->GammaDissolves();',
    '}',
    'int GammaPoltergeistCommand(unsigned id,int command){',
    '    if(!g_pGameLevel||!id||id>=65535)return -1;',
    '    auto* ghost=smart_cast<CPoltergeist*>(Level().Objects.net_Find(u16(id)));',
    '    return ghost?ghost->GammaForm(command):-1;',
    '}',s].join('\n')],
  // Reserve the ground pose before changing visibility. A failed reservation
  // must leave the flying controller and its particle state intact.
  [/if \(!state_invisible\) return;\s*state_invisible = false;/,s=>s.replace('state_invisible = false;',[
    'if(GammaPlayActive){',
    '        extern bool GammaSpawnNPC(CEntityAlive*,CPHMovementControl*);',
    '        const auto airborne=Position();',
    '        Position()=m_current_position;',
    '        if(!GammaSpawnNPC(this,character_physics_support()->get_movement())){',
    '            Position()=airborne;',
    '            return;',
    '        }',
    '    }',
    '    state_invisible = false;'].join('\n'))],
  [/character_physics_support\(\)->get_movement\(\)->SetPosition\(Position\(\)\);\s*character_physics_support\(\)->get_movement\(\)->CreateCharacter\(\);/,s=>'if(!GammaPlayActive){\n        '+s+'\n    }'],
  [/#include "stdafx.h"/,s=>s+'\n#include "../../../GammaRegistry.h"\n#include "../../../../xrEngine/GammaReplayClock.h"'],
  [/time_height_updated\s*=\s*cur_time\s*\+\s*Random\.randI\([^;]+;\s*target_height\s*=\s*Random\.randF\([^;]+;/,s=>
    'const u64 gammaActor=GammaReplayClock::active()?GammaRegistry::identity(ID()):0;\n'+
    '        GammaReplayClock::Scope gammaHover(Device.dwFrame,6,gammaActor);\n        '+s+
    '\n        if(GammaReplayClock::active())Msg("* Gamma replay: hover %016llx frame %u next %u height_um %d",'+
    'gammaActor,Device.dwFrame,time_height_updated,int(target_height*1000000.f));']
]);
for(const [unit,include,anchor] of [
  ['cover_manager','GammaCoverRelease.inl',/void\s+clear\s*\(\);/],
  ['moving_objects','GammaMovingRelease.inl',/void\s+on_level_load\s*\(\);/]
]){
  put('../xrGame/'+include,readFileSync('engine/'+include));
  patch('../xrGame/'+unit+'.h',[[anchor,s=>s+'\n    void releaseLevelIndex();']]);
  patch('../xrGame/'+unit+'.cpp',[[/^[\s\S]*$/,s=>s+'\n#include "'+include+'"\n']]);
}
patch('../xrGame/ai_space.cpp',[
  [/script_engine\(\)\.unload\s*\(\);/,s=>s+
    '\n    if(!reload&&m_level_graph){\n        m_cover_manager->releaseLevelIndex();\n'+
    '        m_moving_objects->releaseLevelIndex();\n    }']
]);
// With return_item=true the caller owns the temporary server descriptor.
// This branch never sends a spawn packet or transfers it to a registry.
patch('../xrGame/InventoryOwner.cpp',[...ownerEvents,
  [/bolt->m_can_save\s*=\s*false;/,s=>s+'\n        F_entity_Destroy(abstract);']
]);
put('../xrGame/GammaReleaseDispatch.inl',readFileSync('engine/GammaReleaseDispatch.inl'));
patch('../xrGame/script_binder_object_script.cpp',[
  [/\];\s*\}/,()=>'];\n    extern void GammaRememberRelease(lua_State*);\n    GammaRememberRelease(L);\n}']
]);
patch('../xrGame/script_binder_object_wrapper.cpp',[
  [/#include "script_binder_object_wrapper.h"/,s=>s+'\n#include "GammaEvents.h"'],
  [/luabind::call_member<void>\s*\(this,"update",time_delta\);/,s=>s+'\n    GammaEvents::update(*this,time_delta,gammaFirstUpdate);\n    gammaFirstUpdate=false;'],
  [/void CScriptBinderObjectWrapper::net_Relcase\s*\(CScriptGameObject \*object\)\s*\{\s*luabind::call_member<void>\s*\(this,"net_Relcase",object\);\s*\}/,
    ()=>'#include "GammaReleaseDispatch.inl"']
]);
patch('../xrGame/script_binder.cpp',[
  [/void CScriptBinder::net_Relcase\s*\(CObject \*object\)\s*\{/,s=>s+'\n    if(!m_object)return;']
]);
patch('../xrGame/alife_update_manager.cpp',[airHeader,
  [/#include "stdafx.h"/,s=>s+'\n#include "../xrEngine/GammaSave.h"\n#include "GammaRegistry.h"'],
  [/new_game\s*\(game_name\);/,s=>'GammaAirApi::loading(nullptr,0);\n        if(strstr(Core.Params,"-gamma_yanov"))GammaSave::newGame();if(strstr(Core.Params,"-gamma_yanov")||strstr(Core.Params,"-gamma_gre"))GammaRegistry::newGame();\n        '+s]
]);
// GAMMA uses Monolith's XML include masks. Keep AXR's regular include
// operation (including UI resolution) for each file in VFS order.
patch('../xrXMLParser/xrXMLParser.cpp',[
  [/#include "xrXMLParser.h"/,s=>s+'\n#include "GammaXmlRead.h"\nstatic GammaXmlReadProc gammaXmlRead = nullptr;\nvoid GammaSetXmlRead(GammaXmlReadProc callback) { gammaXmlRead = callback; }'],
  // DXML edits the expanded text once, before the only parse.
  [/m_Doc\.Parse\s*\(&m_Doc, \(LPCSTR\)W\.pointer\(\)\);/,()=>
    'LPCSTR gammaText = (LPCSTR)W.pointer();\n\txr_string gammaEdited;\n'+
    '\tif (gammaXmlRead) {\n'+
    '\t\tif ((u8)gammaText[0]==0xEF && (u8)gammaText[1]==0xBB && (u8)gammaText[2]==0xBF) gammaText += 3;\n'+
    '\t\tif (gammaXmlRead(m_xml_file_name, gammaText, gammaEdited)) gammaText = gammaEdited.c_str();\n\t}\n'+
    '\tm_Doc.Parse(&m_Doc, gammaText);'],
  [/void ParseFile\(LPCSTR path, CMemoryWriter& W, IReader \*F, CXml\* xml \)\s*\{/,s=>s.replace('xml )','xml, unsigned depth = 0 )')+'\n\tR_ASSERT2(depth < 64, "XML include depth exceeded");'],
  [/IReader\* I\s*=\s*NULL;[\s\S]*?FS\.r_close\s*\(I\);/,s=>
    '\t\t\t\tauto includeXml = [&](LPCSTR name){\n\t\t\t\t\t'+s.replaceAll('inc_name','name').replace('I, xml);','I, xml, depth+1);')+
    '\n\t\t\t\t};\n'+
    '                if (strstr(inc_name, "*.xml") && FS.path_exist("$gre_gamma$")) {\n'+
    '                    FS_FileSet matches;\n'+
    '                    FS.file_list(matches, path, FS_ListFiles, inc_name);\n'+
    '                    for (const auto& match : matches) includeXml(match.name.c_str());\n'+
    '                } else includeXml(inc_name);']
]);
for(const file of ['GammaLtx.h','GammaDltx.inl'])put('../xrCore/'+file,readFileSync('engine/'+file));
patch('../xrCore/Xr_ini.cpp',[
  [/#include "\.\.\/Layers\/xrAPI\/xrGameManager.h"/,s=>s+'\n#ifndef _EDITOR\n#include "GammaDltx.inl"\n#endif'],
  [/Load\s*\(R, path\s*#ifndef _EDITOR/,s=>
    '#ifndef _EDITOR\n            if(!ReadOnly || !GammaReadLayers(*this,*R,allow_include_func))\n#endif\n            '+s]
]);
patch('../xrCore/LocatorAPI.cpp',[
  // A project directory rescan cannot rebuild the externally mounted MO2 layers.
  [/void CLocatorAPI::rescan_path\(LPCSTR full_path, BOOL bRecurse\)\s*\{/,s=>s+'\n    const bool gammaProfile = path_exist("$gre_gamma$");'],
  [/if \(entry.vfs!=0xFFFFFFFF\)\s*continue;/,s=>s+'\n        if (gammaProfile && entry.real_file_path.size()) continue;'],
  [/void CLocatorAPI::Register\s*\(LPCSTR name/,s=>readFileSync('engine/GammaVisualFilter.inl','utf8')+'\n'+s],
  [/desc.real_file_path = temp_file_name;/,s=>'if(gammaVisualMount && !GammaVisualAsset(temp_file_name + addon_base_path.length()))return;\n        '+s],
  [/archive_file_header header\{ \*hdr \};/,s=>s+'\n        if(gammaVisualMount && !GammaVisualAsset(header.name)) continue;'],
  [/if \(!check_for_file\(path,_fname,fname,desc\)\)\s*return\s*\(0\);/,s=>s+[
    '',
    '    static const bool traceVisuals = wcsstr(GetCommandLineW(),L"--gamma-visuals") != nullptr;',
    '    if (traceVisuals && (strstr(fname,"build_details.dds") || strstr(fname,"level.details") ||',
    '        strstr(fname,"terrain_zaton") || strstr(fname,"spas") || strstr(fname,"\\\\sky\\\\") || strstr(fname,"\\\\gre_atmo_"))) {',
    '        Msg("* GRE visual read %s via %s",fname,desc->vfs!=0xffffffff ? m_archives[desc->vfs].path.c_str() :',
    '            desc->real_file_path.size()?desc->real_file_path.c_str():"project");',
    '    }',
    '    if (path && !strcmp(path,"$level$") && path_exist("$gre_base$") &&',
    '        (!strcmp(_fname,"level") || !strcmp(_fname,"level.geom") || !strcmp(_fname,"level.cform") || !strcmp(_fname,"level.ai"))) {',
    '        Msg("* GRE level input: %s source=%s bytes=%u",_fname,desc->vfs!=0xffffffff?"archive":',
    '            desc->real_file_path.size()?"overlay":"project",desc->size_real);',
    '    }'
  ].join('\n')],
  // GRE mounts AXR assets between the archives and loose project files.
  // Use the same physical path redirection as ProcessExternalAddons.
  [/Recurse\s*\(P->m_Path, bNoRecurse\);(?=\s*I\s*=\s*pathes\.insert)/,s=>[
    readFileSync('engine/GammaVisualMount.inl','utf8')+'if (!xr_strcmp(id,"$gre_base$")) {',
    '                addon_base_path=P->m_Path;',
    '                target_base_path=get_path("$fs_root$")->m_Path;',
    '                target_base_path+="gamedata\\\\";',
    '                m_Flags.set(flLoadingAddons,TRUE);',
    '                const bool loaded=Recurse(P->m_Path,false);',
    '                m_Flags.set(flLoadingAddons,FALSE);',
    '                addon_base_path=""; target_base_path="";',
    '                CHECK_OR_EXIT(loaded,"Missing Gamma Ray engine data");',
    '                Msg("* GRE base mounted through AXR VFS");',
    '            } else '+s
  ].join('\n')],
  [/while \(!hdr->eof\(\)\)\s*\{\s*archive_file_header header/,s=>"// Only mounted when the optional visual profile is selected. The two HUD\n// skeletons use different clip sets. Keep Gunslinger hand data addressable\n// without replacing AXR's native active player_hud bindings.\nconst bool gammaVisual=strstr(Core.Params,\"-gamma_guns_assets\")&&strstr(A.path.c_str(),\"guns_data_\");\nunsigned gammaShared=0,gammaPrivate=0;\n"+s],
  [/strconcat\(full, fs_entry_point, header.name\);/,()=>readFileSync('engine/GammaPackEntry.inl','utf8').trim()],
  [/hdr->close\(\);\s*\}\s*void CLocatorAPI::archive::open/,s=>'if(gammaVisual)Msg("* Gamma visual pack: %s shared %u private %u",A.path.c_str(),gammaShared,gammaPrivate);\n    '+s]
]);
// xrMemory is shared across DLLs. Preserve its exported layout and make
// updates from both navigation workers and the legacy queues atomic.
put('../xrCore/GammaHeap.inl',readFileSync('engine/GammaHeap.inl'));
put('../xrCore/GammaHeap.h',readFileSync('engine/GammaHeap.h'));
// AXR mixes the return address with stale registers on x64, so failed checks
// printed no stack.
patch('../xrCore/blackbox/BlackBoxUI.cpp',[
  [/if \(!GetThreadContext\(GetCurrentThread\(\),&context\)\)\s*return;/,()=>'#ifdef _M_X64\n\tRtlCaptureContext(&context);\n#else\n\tif (!GetThreadContext(GetCurrentThread(),&context))\n\t\treturn;\n#endif'],
  [/context\.Rip = program_counter\(\);/,()=>'// RtlCaptureContext already filled the whole context.']
]);
patch('../xrCore/xrDebugNew.cpp',[
  [/if \(\*error_message\) \{\s*if \(shared_str_initialized\)\s*Msg\s*\("\\n%s",error_message\);/,s=>'if (Debug.get_crashhandler()) Debug.get_crashhandler()();\n\n\t\t'+s]
]);
for(const file of ['GammaLogWindow.h','GammaLog.inl'])put('../xrCore/'+file,readFileSync('engine/'+file));
patch('../xrCore/log.cpp',[
  [/void FlushLog\s*\(\)\s*\{/,s=>'#include "GammaLog.inl"\n\n'+s],
  [/IWriter \*f\s*=\s*FS\.w_open\(logFName\);\s*if \(f\) \{/,s=>
    'if(LogFile->empty())gammaHistory={};\n'+
    '        if(gammaHistory.retired){\n'+
    '            GammaLog::Digest full;\n'+
    '            if(!gammaWriteLog(LogFile->size(),full))OutputDebugStringA("Gamma-Ray log flush failed\\n");\n'+
    '            logCS.Leave();\n            return;\n        }\n        '+s],
  [/void InitLog\(\)\s*\{/,s=>s+'\n    gammaHistory={};']
]);
put('../xrCore/GammaCensus.h',readFileSync('engine/GammaCensus.h'));
put('../xrCore/GammaCensus.inl',readFileSync('engine/GammaCensus.inl'));
patch('../xrCore/xrMemory.cpp',[
  [/stat_counter\s*=\s*0;/,s=>s+'\n    if(strstr(Core.Params,"-gamma_cycles ")&&strstr(Core.Params,"-gamma_smoke")){extern void GammaEnableHeap();GammaEnableHeap();}']
]);
const countCalls=[
  /stat_calls\+\+;(?=\s*return malloc\(size\);)/,
  /stat_calls\+\+;(?=\s*free\(P\);)/,
  /stat_calls\+\+;(?=\s*return realloc\(P, size\);)/
].map(anchor=>[anchor,()=> 'InterlockedIncrement(reinterpret_cast<volatile LONG*>(&stat_calls));']);
patch('../xrCore/xrMemory_subst_msvc.cpp',[
  ...countCalls,
  [/#include "xrMemory_pure.h"/,s=>s+'\n#include "GammaHeap.inl"'],
  [/return malloc\(size\);/,()=> 'return GammaHeap::allocate(size,_ReturnAddress());'],
  [/\bfree\(P\);/,()=> 'GammaHeap::drop(P);'],
  [/return realloc\(P, size\);/,()=> 'return GammaHeap::resize(P, size,_ReturnAddress());']
]);
patch('Stats.cpp',[
  [/float\s*\(Memory.stat_calls\)/,()=> 'float(u32(InterlockedExchange(reinterpret_cast<volatile LONG*>(&Memory.stat_calls),0)))'],
  [/\s*Memory\.stat_calls\s*=\s*0\s*;/,()=> '']
]);
patch('xr_object_list.cpp',[
  [/#include "stdafx.h"/,s=>s+'\n#include "GammaFrameProfile.h"'],
  [/for \(CObject\*\* i = b; i != e; \+\+i\)\s*SingleUpdate\s*\(\*i\);/,s=>'{'+partScope('Update')+'\n            '+s+'}'],
  [/ZoneScopedN\("net_Relcase"\);/,s=>s+
    '\n            if(GammaThreadTrace::beginSection())Msg("* Gamma release batch: frame %u retiring %u active %u sleeping %u",'+
    'Device.dwFrame,unsigned(destroy_queue.size()),unsigned(objects_active.size()),unsigned(objects_sleeping.size()));'+
    '\n            '+partScope('Release')],
  [/ZoneScopedN\("net_Destroy\/Destroy"\);/,s=>s+'\n            '+partScope('Dispose')]
]);
// Monolith's scripted actions. custom1-25 and safemode reach Lua as key events,
// the scripts own what they do. AXR's table also lacks its last two enum rows,
// so its bindings read past the end. The table is indexed by the enum value.
const customKeys=[...Array(25).keys()].map(i=>'CUSTOM'+(i+1));
patch('../xrGame/xr_level_controller.h',[
  [/\bkLASTACTION,/,s=>[...customKeys,'SAFEMODE'].map(k=>'k'+k+',\n\t').join('')+s]
]);
patch('../xrGame/xr_level_controller.cpp',[
  [/\{\s*NULL,\s*kLASTACTION\s*,_both\}/,s=>[['alife_command','kALIFE_CMD','_sp'],['freelook','kFREELOOK','_sp'],
    ...customKeys.map(k=>[k.toLowerCase(),'k'+k,'_sp']),['safemode','kSAFEMODE','_both']]
    .map(([name,id,group])=>'{ "'+name+'", '+id+', '+group+' },\n\t').join('')+s],
  [/_keyboard keyboards\[\] = \{/,s=>'static_assert(sizeof(actions)/sizeof(*actions)==kLASTACTION+1,"Action table must match EGameActions");\n\n'+s]
]);
patch('../xrGame/Actor.cpp',[eventHeader,
  [/void\s+CActor::OnHUDDraw\s*\(CCustomHUD\*\)\s*\{\s*R_ASSERT\s*\(IsFocused\(\)\);/,s=>'extern bool GammaCustomCameraHidesHud();\n'+s+'\n\tif(GammaCustomCameraHidesHud())return;'],
  [/void\s+CActor::Hit\(SHit\* pHDS\)\s*\{/,s=>s+'\n    if(!GammaEvents::beforeHit(this,*pHDS,false))return;'],
  [/void CActor::HitSignal\([^)]*\)\s*\{/,s=>s+'\n    GammaEvents::hit(this,perc,vLocalDir,who,element);'],
  [/CActor::~CActor\(\)\s*\{/,s=>'#include "GammaNightVision.inl"\n'+s+'\n    gammaClearNight(this);'],
  [/g_pGamePersistent->devices_shader_data.device_global_psy_influence = m_fDevicesPsyFactor;/,s=>s+
    '\n    if (gammaNightOwner==this) {\n        if (g_Alive() && IsFocused()) g_pGamePersistent->devices_shader_data.nightvision_lum_factor=gammaNightFactor;\n'+
    '        else gammaClearNight(this);\n    }'],
  [/void CActor::reinit\s*\(\)\s*\{\s*character_physics_support\(\)->get_movement\(\)->CreateCharacter\s*\(\);/,s=>
    s.replace('character_physics_support()', 'extern bool GammaSpawnPlayer(CActor*,CPHMovementControl*);\n    if(!GammaSpawnPlayer(this,character_physics_support()->get_movement()))\n        character_physics_support()')]
]);
const gammaRagdollStart=hit=>[
  '    extern bool GammaHasRagdoll(CPhysicsShellHolder*);',
  '    extern bool GammaStartRagdoll(CEntityAlive*,CPHMovementControl*,const SHit*);',
  '    if(GammaHasRagdoll(&m_EntityAlife))return;',
  '    if((m_eType==etStalker||m_eType==etBitting)&&!m_pPhysicsShell&&!m_physics_skeleton&&',
  '       GammaStartRagdoll(&m_EntityAlife,get_movement(),'+hit+')){',
  '        xr_delete(m_collision_activating_delay);',
  '        xr_delete(m_interactive_animation);',
  '        destroy_animation_collision();',
  '        DestroyIKController();',
  '        m_PhysicMovementControl->DestroyCharacter();',
  '        m_flags.set(fl_death_anim_on,FALSE);',
  '        m_eState=esDead;',
  '        return;',
  '    }'
].join('\n');
patch('../xrGame/CharacterPhysicsSupport.cpp',[
  [/void CCharacterPhysicsSupport::in_Hit\s*\(\s*SHit\s*&H,\s*bool is_killing\s*\)\s*\{/,s=>s+
    '\n    extern bool GammaRagdollHit(CPhysicsShellHolder*,const SHit&);\n    if(GammaRagdollHit(&m_EntityAlife,H))return;'],
  [/void CCharacterPhysicsSupport::ActivateShell\s*\(\s*CObject\* who\s*\)\s*\{/,s=>s+'\n'+gammaRagdollStart('nullptr')],
  [/void CCharacterPhysicsSupport::KillHit\s*\(\s*SHit\s*&H\s*\)\s*\{/,s=>s+'\n'+gammaRagdollStart('&H')],
  // Spawn and recovery after wounded(false) must choose the same owner before
  // CollisionCorrectObjPos creates a temporary ODE activation shape.
  [/void CCharacterPhysicsSupport::CreateCharacterSafe\s*\(\s*\)\s*\{\s*if\(\s*m_PhysicMovementControl->CharacterExist\(\s*\)\s*\)return;/,
    s=>s+'\n    extern bool GammaResumeCharacter(CPHMovementControl*);\n    if(GammaResumeCharacter(get_movement()))return;'],
  [/void CCharacterPhysicsSupport::in_NetDestroy\s*\(\s*\)\s*\{/,s=>s+'\n    get_movement()->gammaWalker=false;'],
  [/void CCharacterPhysicsSupport::ForceTransform\s*\([^}]+?VERIFY\(_valid\(m\)\);/,s=>s+
    '\n    extern bool GammaMotionReposition(CPHMovementControl*,const Fmatrix&);\n    if(GammaMotionReposition(get_movement(),m))return;']
]);
patch('../xrGame/ActivatingCharCollisionDelay.cpp',[
  [/if\(\s*do_position_correct\(\)\s*\)/,s=>
    'extern bool GammaResumeCharacter(CPHMovementControl*);\n    if(GammaResumeCharacter(char_support.get_movement()))return;\n    '+s]
]);
patch('../xrGame/ClimableObject.cpp',[
  [/m_pStaticShell\s*=\s*P_BuildLeaderGeomShell\([^;]+;/,s=>
    'extern bool GammaRegisterLadder(u16,const Fvector&,const Fvector&,const Fvector&,const Fvector&);\n'+
    '    Fvector up=m_axis;if(up.y<0.f)up.invert();\n'+
    '    if(ret&&!GammaRegisterLadder(ID(),XFORM().c,up,m_side,m_norm))'+s],
  [/inherited::net_Destroy\(\);\s*DestroyStaticGeomShell\([^;]+;/,()=>
    'extern void GammaForgetLadder(u16);GammaForgetLadder(ID());\n'+
    '    inherited::net_Destroy();\n    if(m_pStaticShell)DestroyStaticGeomShell(m_pStaticShell);']
]);
const gammaDrive=(movement,jump)=>[
  '    extern bool GammaMotionRequest(CPHMovementControl*,const Fvector&,float,float,float,bool);',
  '    if(GammaMotionRequest(this,'+movement+','+jump+',fMinCrashSpeed,fMaxCrashSpeed,block_damage_step_end!=u64(-1)&&physics_world()->StepsNum()<block_damage_step_end)){',
  '        fActualVelocity=vVelocity.magnitude();',
  '        gcontact_HealthLost=0;gcontact_Was=false;',
  '        return;',
  '    }',''
].join('\n');
// Preserve the upstream object layout. Split only through the existing shell
// splitter so the original spawn/copy and save logic handles the fragments.
patch('../xrPhysics/PHCharacter.h',[
  [/void\s+SetPLastMaterialIDX\s*\(u16\* p\)/,s=>
    'void GammaSetFloorMaterial(u16 material){*p_lastMaterialIDX=material;}\n'+s]
]);
patch('../xrPhysics/PHJointDestroyInfo.h',[
  [/IC\s+dJointFeedback\*\s*JointFeedback/,s=>'float GammaForce2() const {return m_sq_break_force;}\nfloat GammaTorque2() const {return m_sq_break_torque;}\n'+s]
]);
patch('../xrPhysics/PHShellSplitter.h',[
  [/IC\s+bool\s+Breaked\s*\(\)/,s=>[
    'bool GammaJoint(u16 index,bool fracture){',
    '    if(m_unbreakable||m_has_breaks)return false;',
    '    for(auto& part:m_splitters){',
    '        if(part.m_type!=CPHShellSplitter::splJoint||part.m_joint!=index)continue;',
    '        if(fracture){part.m_breaked=true;m_has_breaks=true;}',
    '        return true;',
    '    }',
    '    return false;',
    '}',s].join('\n')]
]);
patch('../xrGame/PHMovementDynamicActivate.cpp',[
  [/bool CPHMovementControl:: ActivateBoxDynamic[^\{]+\{/,s=>s+
    '\n    extern int GammaMotionResize(CPHMovementControl*,unsigned);\n    const int fit=GammaMotionResize(this,id);\n    if(fit>=0){\n        if(fit){m_dwCurBox=id;aabb.set(boxes[id]);trying_times[id]=u32(-1);}\n        return fit!=0;\n    }']
]);
patch('../xrGame/PHMovementControl.h',[
  [/void\s+AllocateCharacterObject\s*\(CharacterType type\)/,s=>
    'bool gammaWalker=false;\n    '+
    'bool GammaUsesGravity()const{return bIsAffectedByGravity!=FALSE;}\n    '+
    'void GammaPublishPose(const Fvector& p,const Fvector& v,bool grounded,float speed){\n'+
    '        vPosition=p;vVelocity=v;fActualVelocity=v.magnitude();fContactSpeed=speed;\n'+
    '        SetEnvironment(grounded?0:2,int(Environment()));\n    }\n    '+s]
]);
patch('../xrGame/movement_manager_physic.cpp',[
  [/Level\(\).ObjectSpace.GetNearest\s*\(m_nearest_objects,dest_position,DISTANCE_PHISICS_ENABLE_CHARACTERS[^;]+;/,
    s=>'extern bool GammaMotionOwns(const CPHMovementControl*);\n    if(!GammaMotionOwns(movement_control))'+s],
  [/if\s*\(!movement_control->PhysicsOnlyMode\(\)\)\s*movement_control->SetCharacterVelocity\(velocity\);[\s\S]*?movement_control->DisableCharacter\(\);\s*movement_control->b_exect_position\s*=\s*true;\s*\}/,s=>
    'extern bool GammaMotionSteer(CPHMovementControl*,const Fvector&,Fvector&);\n'+
    '    if(!GammaMotionSteer(movement_control,velocity,dest_position)){\n    '+s+'\n    }']
]);
// A Jolt-owned ground monster uses the same jump contract from AI and Lua.
// Object-space feet come from the last committed capsule, even at direct spawn.
const leapHooks=[
  'int GammaLeapState(CPHMovementControl*);',
  'float GammaLeapGravity(CPHMovementControl*);',
  'bool GammaLeapAirControl(CPHMovementControl*,float);',
  'bool GammaLeapVelocity(CPHMovementControl*,const Fvector&,bool);'
];
patch('../xrGame/ai/monsters/control_jump.cpp',[
  [/#include "\.\.\/\.\.\/\.\.\/xrPhysics\/PHCharacter\.h"/,s=>s+'\n'+leapHooks.join('\n')+
    '\nstatic void GammaSetJumpControl(CPHMovementControl* m,float factor){\n    if(!GammaLeapAirControl(m,factor))m->PHCharacter()->SetAirControlFactor(factor);\n}'],
  ...['0.f','100.f * m_auto_aim_factor'].map(factor=>[
    new RegExp('m_object->character_physics_support\\(\\)->get_movement\\(\\)->PHCharacter\\(\\)->SetAirControlFactor\\('+factor.replace('*','\\*')+'\\);'),
    ()=>'GammaSetJumpControl(m_object->character_physics_support()->get_movement(),'+factor+');']),
  [/bool CControlJump::can_jump\(Fvector const& target, bool const aggressive_jump\)\s*\{/,s=>s+
    '\n    const int launch=GammaLeapState(m_object->character_physics_support()->get_movement());\n    if(launch>=0&&launch!=1)return false;'],
  [/if \(m_time_started == 0\) return false;/,s=>s+
    '\n    auto* movement=m_object->character_physics_support()->get_movement();\n    const int flight=GammaLeapState(movement);\n    if(flight>=0)return flight!=2&&movement->Environment()==CPHMovementControl::peOnGround;'],
  [/TransferenceToThrowVel\s*\(velocity,m_jump_time,physics_world\(\)->Gravity\(\)\);/,
    ()=>'TransferenceToThrowVel(velocity,m_jump_time,GammaLeapGravity(m_object->character_physics_support()->get_movement()));']
]);
const motionHooks=[
  [/void CPHMovementControl::Jump\(const Fvector &end_point, float time\)[\s\S]*?void CPHMovementControl::SetMaterial/,s=>s
    .replaceAll('smart_cast<CGameObject*>(m_character->PhysicsRefObject())->Position()','(GammaMotionOwns(this)?vPosition:smart_cast<CGameObject*>(m_character->PhysicsRefObject())->Position())')
    .replaceAll('physics_world()->Gravity()','GammaLeapGravity(this)')
    .replace('Fvector velosity;', 'if(!_valid(time)||time<=0.f)return;\n    Fvector velosity;')
    .replace(/Fvector velosity;velosity\.sub\([^\n]+\n\s*TransferenceToThrowVel\(velosity,time,GammaLeapGravity\(this\)\);/,
      'const float gravity=GammaLeapGravity(this);\n    if(!_valid(time)||time<=0.f||!(gravity>.01f)){velocity.set(0,0,0);type=jtStrait;return;}\n    velocity.sub(end_point,GammaMotionOwns(this)?vPosition:smart_cast<CGameObject*>(m_character->PhysicsRefObject())->Position());\n    TransferenceToThrowVel(velocity,time,gravity);')
    .replace('velosity.y/GammaLeapGravity(this)','velocity.y/gravity')
    .replace('JumpV(velosity);','if(!GammaLeapVelocity(this,velosity,true))JumpV(velosity);')
    .replace('return ThrowMinVelTime','if(GammaMotionOwns(this)&&!(GammaLeapGravity(this)>.01f))return 0.f;\n    return ThrowMinVelTime')],
  ...['JumpState','PhysicsOnlyMode'].map(name=>[
    new RegExp('bool\\s+CPHMovementControl::'+name+'\\(\\s*\\)\\s*\\{'),
    s=>s+'\n    const int flight=GammaLeapState(this);\n    if(flight>=0)return flight==2;']),
  [/#include "phmovementcontrol.h"/,s=>s+'\n'+[
    ...leapHooks,
    'bool GammaMotionOwns(const CPHMovementControl*);',
    'void GammaMotionRetire(CPHMovementControl*);',
    'IPHCapture* GammaMotionGrip(CPHMovementControl*);',
    'bool GammaMotionGrab(CPHMovementControl*,CPhysicsShellHolder*,u16);',
    'bool GammaMotionHasFloor(const CPHMovementControl*);',
    'bool GammaMotionHazardMaterial(const CPHMovementControl*,u16&);',
    'CPHSynchronize* GammaMotionSync(CPHMovementControl*);',
    'bool GammaMotionFloor(CPHMovementControl*,Fvector&);',
    'bool GammaMotionVelocity(CPHMovementControl*,const Fvector&);',
    'bool GammaMotionPosition(CPHMovementControl*,const Fvector&);',
    'bool GammaMotionSweep(CPHMovementControl*,const Fvector&,Fvector&);'
  ].join('\n')],
  [/return m_character->InjuriousMaterialIDX\(\);/,s=>'u16 material;\n        if(GammaMotionHazardMaterial(this,material))return material;\n        '+s],
  [/m_character->update_last_material\s*\(\);/,s=>'if(!GammaMotionHasFloor(this))'+s],
  [/IPHCapture\*\s*CPHMovementControl::\s*PHCapture\s*\(\s*\)\s*\{/,s=>s+'\n    if(auto* grip=GammaMotionGrip(this))return grip;'],
  [/void CPHMovementControl::PHReleaseObject\(\)\s*\{/,s=>s+'\n    if(auto* grip=GammaMotionGrip(this)){grip->Release();return;}'],
  // CharacterExist describes a live gameplay controller. ODE-only methods
  // must continue to test b_exist or skip the owned character explicitly.
  [/return \( m_character && m_character->b_exist \);/,()=> 'return m_character && (m_character->b_exist || GammaMotionOwns(this));'],
  [/if\(!CharacterExist\(\)\)\s*return 0;\s*return m_character;/,()=> 'return (m_character && m_character->b_exist) ? m_character : nullptr;'],
  [/if\(!m_character->b_exist\)\s*return;/,()=> 'if(!m_character->b_exist&&!GammaMotionOwns(this))return;'],
  [/return m_character->IsEnabled\(\)\|\|/,()=> 'return GammaMotionOwns(this)||m_character->IsEnabled()||'],
  [/return m_character->FootRadius\(\);/,s=>'return GammaMotionOwns(this)?0.5f*_min(aabb.x2-aabb.x1,aabb.z2-aabb.z1):m_character->FootRadius();'],
  [/m_character->GetDesiredPosition\(dpos\);/,s=>'if(GammaMotionOwns(this))dpos=vPosition;else '+s],
  [/m_character->SetWheelContactCallback\(callback\);/,s=>'if(m_character->b_exist)'+s],
  ...['CreateCharacter','DisableCharacter','Freeze','UnFreeze','PHCaptureObject','DestroyCharacter','DeleteCharacterObject'].flatMap(name=>
    (name=='PHCaptureObject'?['CPHCaptureBoneCallback','u16']:['']).map(arg=>[
      new RegExp('void\\s+CPHMovementControl::\\s*'+name+'\\s*\\([^\\{]*'+arg+'[^\\{]*\\{'),
      s=>s+'\n    '+(['DestroyCharacter','DeleteCharacterObject'].includes(name)?'GammaMotionRetire(this);':name=='PHCaptureObject'?'if(GammaMotionGrab(this,object,'+(arg=='u16'?'element':'u16(-1)')+'))return;':'if(GammaMotionOwns(this))return;')
    ])),
  [/CPHSynchronize\*\s*CPHMovementControl::GetSyncItem\(\)\s*\{/,s=>s+'\n    if(auto* state=GammaMotionSync(this))return state;'],
  [/void\s+CPHMovementControl::GroundNormal\(Fvector & norm\)\s*\{/,s=>s+'\n    if(GammaMotionFloor(this,norm))return;'],
  ...[['GetCharacterPosition','P','vPosition'],['GetDeathPosition','pos','vPosition'],['InterpolatePosition','P','vPosition'],
      ['GetCharacterVelocity','velocity','vVelocity'],['GetSmoothedVelocity','v','vVelocity']].map(([name,out,field])=>
    [new RegExp('void\\s+CPHMovementControl::\\s*'+name+'\\s*\\([^\\{]+\\{'),s=>s+'\n        if(GammaMotionOwns(this)){'+out+'='+field+';return;}']),
  [/void\s+CPHMovementControl::SetPosition\(const Fvector &P\)\s*\{/,s=>s+'\n    if(GammaMotionPosition(this,P))return;'],
  [/void\s+CPHMovementControl::SetCharacterVelocity\s*\(const Fvector& v\)\s*\{/,s=>s+'\n        if(GammaMotionVelocity(this,v))return;'],
  [/void CPHMovementControl::JumpV\(const Fvector &jump_velocity\)\s*\{/,s=>s+'\n    if(GammaLeapVelocity(this,jump_velocity,false))return;'],
  [/void CPHMovementControl::VirtualMoveTo\([^{]+\{/,s=>s+'\n    if(GammaMotionSweep(this,in_pos,out_pos))return;'],
  [/m_character->IPosition\(new_position\);/,s=>'if(GammaMotionOwns(this))new_position=vPosition;else '+s],
  [/m_character->SetMaximumVelocity\(speed\);/,s=>'if(!GammaMotionOwns(this))'+s],
  [/bool\s+CPHMovementControl::\s*TryPosition\s*\(Fvector& pos\)\s*\{/,s=>s+'\n    Fvector reached;\n    if(GammaMotionSweep(this,pos,reached))return reached.similar(pos,.002f)&&GammaMotionPosition(this,reached);'],
  [/void\s+CPHMovementControl::ActivateBox\s*\(DWORD id, BOOL Check[^{]*\{/,s=>s+
    '\n    extern int GammaMotionResize(CPHMovementControl*,unsigned);\n    const int fit=GammaMotionResize(this,id);\n    if(fit>=0){if(fit){m_dwCurBox=id;aabb.set(boxes[id]);}return;}'],
  [/void\s+CPHMovementControl::EnableCharacter\s*\(\s*\)\s*\{/,s=>s+
    '\n        extern bool GammaMotionOwns(const CPHMovementControl*);\n        if(GammaMotionOwns(this))return;'],
  [/void\s+CPHMovementControl::CollisionEnable\s*\(BOOL enable\)\s*\{/,s=>s+
    '\n        extern bool GammaMotionOwns(const CPHMovementControl*);\n        if(enable&&GammaMotionOwns(this))return;'],
  [/void CPHMovementControl::ApplyImpulse\([^}]+?if\(fis_zero\(P\)\)\s*return;/,s=>s+
    '\n    extern bool GammaMotionImpulse(CPHMovementControl*,const Fvector&,float);\n    if(GammaMotionImpulse(this,dir,P))return;'],
  [/Fvector previous_position \{ vPosition \};/,s=>gammaDrive('Fvector().mul(vAccel,0.1f)','jump')+s],
  [/m_character->SetAcceleration\(dir\);/,s=>gammaDrive('Fvector().mul(dir,speed)','0.f')+s]
];
patch('../xrGame/alife_switch_manager.cpp',[
  [/void CALifeSwitchManager::remove_online\s*\(/,s=>'namespace GammaJoltSave {void leaving(u16);}\n'+s],
  [/server\(\)\.Perform_destroy\s*\(object,net_flags\(TRUE,TRUE\)\);/,s=>'GammaJoltSave::leaving(object->ID);\n    '+s]
]);
patch('../xrGame/PHSkeleton.cpp',[
  [/bool CPHSkeleton::Spawn\s*\(/,s=>'namespace GammaJoltSave {void remember(CPhysicsShellHolder*); bool restore(CPhysicsShellHolder*);}\n'+s],
  [/void\s+CPHSkeleton::SaveNetState\s*\(NET_Packet& P\)\s*\{/,s=>s+
    '\n    GammaJoltSave::remember(PPhysicsShellHolder());'],
  [/SpawnInitPhysics\(D\);\s*RestoreNetState\(po\);/,()=>
    'SpawnInitPhysics(D);\n        if(GammaJoltSave::restore(obj)){\n'+
    '            po->saved_bones.bones.clear();\n            po->_flags.set(CSE_PHSkeleton::flSavedData,FALSE);\n'+
    '            m_flags.set(CSE_PHSkeleton::flSavedData,FALSE);\n        }else RestoreNetState(po);']
]);
const assemblySpawn='    extern bool GammaSpawnAssembly(CPhysicsShellHolder*,CInifile*,LPCSTR,bool,int,float,bool,int);\n';
patch('../xrGame/HangingLamp.h',[
  [/void\s+TurnOn\s*\(\s*\);/,s=>s+'\n    int GammaLightState();\n    void GammaRestoreLight(bool enabled){m_bState=enabled?1:0;}']
]);
patch('../xrGame/HangingLamp.cpp',[
  // A restored off lamp must hide its bulb and balance processing_activate even though load set m_bState to zero.
  [/processing_activate\s*\(\s*\);\s*\/\/ temporal enable/,()=> 'processing_activate();\n        m_bState=1;'],
  [/void CHangingLamp::TurnOn\s*\(\s*\)/,s=>
    'int CHangingLamp::GammaLightState(){\n'+
    '    if(!light_render)return -1;\n'+
    '    const bool active=light_render->get_active();\n'+
    '    if(active!=bool(m_bState))return -1;\n'+
    '    auto* k=smart_cast<IKinematics*>(Visual());\n'+
    '    if(k&&light_bone<k->LL_BoneCount()&&bool(k->LL_GetBoneVisible(light_bone))!=active)return -1;\n'+
    '    return active?1:0;\n}\n'+s],
  [/#include "HangingLamp.h"/,s=>s+'\n#include "Level.h"'],
  [/if \(lamp->flags.is\(CSE_ALifeObjectHangingLamp::flPhysic\)\)\s*CreateBody\(lamp\);/,()=>
    assemblySpawn+'    if(lamp->flags.is(CSE_ALifeObjectHangingLamp::flPhysic)){\n'+
    '        if(!IsGameTypeSingle()||!GammaSpawnAssembly(this,&lamp->spawn_ini(),*lamp->fixed_bones,true,epotSkeleton,0.f,false,\n'+
    '            lamp->_flags.test(CSE_PHSkeleton::flSavedData)?int(lamp->saved_bones.bones.size()):-1))CreateBody(lamp);\n    }'],
  [/if\(m_pPhysicsShell\) m_pPhysicsShell->applyHit\([^;]*;/,s=>s+
    '\n    else{extern bool GammaRagdollHit(CPhysicsShellHolder*,const SHit&);GammaRagdollHit(this,*pHDS);}']
]);
patch('../xrGame/PhysicObject.cpp',[
  [/void\s+CPhysicObject::SpawnInitPhysics\s*\(CSE_Abstract\* D\)\s*\{/,s=>s+
    '\n    extern bool GammaSpawnProp(CPhysicsShellHolder*,CInifile*,bool,float,bool);\n'+
    '    auto* source=smart_cast<CSE_ALifeObjectPhysic*>(D);\n'+
    '    if(IsGameTypeSingle()&&source&&(m_type==epotBox||m_type==epotSkeleton)&&\n'+
    '       !source->fixed_bones.size()&&!CScriptBinder::object()&&\n'+
    '       (!source->_flags.test(CSE_PHSkeleton::flSavedData)||source->saved_bones.bones.size()==1)&&\n'+
    '       GammaSpawnProp(this,&source->spawn_ini(),m_type==epotBox,m_mass,source->_flags.test(CSE_PHSkeleton::flActive)))return;\n'+assemblySpawn+
    '    if(IsGameTypeSingle()&&source&&m_type!=epotBox&&!CScriptBinder::object()&&\n'+
    '       GammaSpawnAssembly(this,&source->spawn_ini(),*source->fixed_bones,false,int(m_type),m_mass,\n'+
    '          source->_flags.test(CSE_PHSkeleton::flActive),source->_flags.test(CSE_PHSkeleton::flSavedData)?int(source->saved_bones.bones.size()):-1))return;'],
  [/if \(!PPhysicsShell\(\)->isBreakable\(\)&&/,()=>'if ((!PPhysicsShell()||!PPhysicsShell()->isBreakable())&&'],
  [/if \(m_pPhysicsShell->PPhysicsShellAnimator\(\)\)\s*\{\s*m_pPhysicsShell->AnimatorOnFrame\(\);/,s=>s.replace('if (','if (m_pPhysicsShell && ')]
]);
patch('../xrGame/PhysicsShellHolder.cpp',[
  [/void CPhysicsShellHolder::PHGetLinearVell\s*\(Fvector& velocity\)\s*\{/,s=>
    'extern bool GammaPropVelocity(CPhysicsShellHolder*,Fvector&,bool);\n'+s+'\n    if(!m_pPhysicsShell&&GammaPropVelocity(this,velocity,false))return;'],
  [/void CPhysicsShellHolder::PHSetLinearVell\s*\(Fvector& velocity\)\s*\{/,s=>s+'\n    if(!m_pPhysicsShell&&GammaPropVelocity(this,velocity,true))return;'],
  [/return m_pPhysicsShell \? m_pPhysicsShell->getMass\(\) : 0;/,()=> 'extern float GammaPropMass(CPhysicsShellHolder*);\n    return m_pPhysicsShell?m_pPhysicsShell->getMass():GammaPropMass(this);'],
  [/void\s+CPhysicsShellHolder::PHHit\(\s*SHit &H\s*\)\s*\{/,s=>s+
    '\n    if(!m_pPhysicsShell){extern void GammaPropHit(CPhysicsShellHolder*,const SHit&);GammaPropHit(this,H);return;}'],
  [/u16\s+CPhysicsShellHolder::PHGetSyncItemsNumber\(\)\s*\{/,s=>
    'extern CPHSynchronize* GammaPropSync(CPhysicsShellHolder*);\n'+s+'\n    if(!m_pPhysicsShell){extern unsigned GammaAssemblyCount(CPhysicsShellHolder*);return GammaPropSync(this)?1:u16(GammaAssemblyCount(this));}'],
  [/CPHSynchronize\*\s+CPhysicsShellHolder::PHGetSyncItem\s*\(u16 item\)\s*\{/,s=>s+'\n    if(!m_pPhysicsShell){extern CPHSynchronize* GammaAssemblySync(CPhysicsShellHolder*,unsigned);\n        if(!item)if(auto* prop=GammaPropSync(this))return prop;\n        return GammaAssemblySync(this,item);\n    }'],
  [/void CPhysicsShellHolder::net_Destroy\(\)\s*\{/,s=>s+'\n    extern void GammaDetachBody(CPhysicsShellHolder*);\n    GammaDetachBody(this);\n    extern void GammaDetachMotion(CPhysicsShellHolder*);\n    GammaDetachMotion(this);']
]);
patch('XR_IOConsole_get.cpp',[
  [/vecCMD_CIT it = Commands\.find\( cmd \);/,s=>
    'if (cmd && !xr_strcmp(cmd, "fov") && FS.path_exist("$gre_gamma$")) cmd = "cam_fov";\n\t'+s]
]);
patch('XR_IOConsole.cpp',[
  // Resolve the same command as Lua. Keep a single canonical entry in cfg_save.
  ...['\t','\t\t\t'].map(indent=>[
    new RegExp('\n'+indent+'vecCMD_IT it = Commands\\.find\\( first \\);\\s*if \\( it != Commands\\.end\\(\\) \\)\\s*\\{\\s*IConsole_Command\\* cc = it->second;', 'm'),
    ()=>'\n'+indent+'if (IConsole_Command* cc = GetCommand(first))\n'+indent+'{'
  ]),
  [/#include "XR_IOConsole.h"/,s=>s+'\n#include "GammaPlay.h"'],
  [/void CConsole::OnRender\(\)\s*\{/,s=>s+'\n    if(GammaPlayActive)return;']
]);
// Keep every in-flight manager call alive across slot retirement. ParticleAction
// has no virtual destructor. The archive path retains the concrete allocation
// in make_shared so unloading a level never has to rediscover its type via RTTI.
patch('../xrParticles/particle_actions.h',[
  [/#define particle_actionsH/,s=>s+'\n#include <memory>'],
  [/DEFINE_VECTOR\(ParticleAction\*,PAVec,PAVecIt\);/,()=> 'using ActionOwner = std::shared_ptr<ParticleAction>;\n    DEFINE_VECTOR(ActionOwner,PAVec,PAVecIt);'],
  [/~ParticleActions\(\)[\s\S]*?IC bool\s+empty/,()=> 'ParticleActions(const ParticleActions&)=delete;\n'+
    '        ParticleActions& operator=(const ParticleActions&)=delete;\n'+
    '        void clear(){m_actions.clear();}\n'+
    '        void append(ActionOwner pa){m_actions.push_back(std::move(pa));}\n        IC bool empty']
]);
patch('../xrParticles/particle_manager.h',[
  [/using ParticleEffectVec[\s\S]*?GetActionListPtr\s*\(int alist_id\);/,s=>s
    .replace(/(ParticleEffect|ParticleActions)\*/g,'std::shared_ptr<$1>')]
]);
patch('../xrParticles/particle_manager.cpp',[
  [/ParticleEffect\*\s+CParticleManager::GetEffectPtr[\s\S]*?void CParticleManager::SaveActions[\s\S]*?GetActionListPtr\(alist_id\);/,s=>s
    .replace(/(ParticleEffect|ParticleActions)\*\s+CParticleManager::/g,'std::shared_ptr<$1> CParticleManager::')
    .replace(/Particle(?:Effect|Actions)\s*\*\s*(pa|pe)\s*=\s*Get/g,'auto $1 = Get')
    .replace(/xr_new<(ParticleActions|ParticleEffect)>/g,'std::make_shared<$1>')
    .replace(/xr_delete\((m_\w+_vec\[\w+\])\);/g,'$1.reset();')
    .replace(/(static_cast<PA\w+\*>\()\*it\)/g,'$1it->get())')
    .replace('ParticleAction* action = *it;', 'ParticleAction* action = it->get();')
    .replace('action->Execute(pe,','action->Execute(pe.get(),')
    .replace('ParticleAction* CParticleManager::CreateAction(PActionEnum type)',
      'template<class T> static T* allocate_action(ActionOwner* owner){\n'+
      '    if(!owner)return xr_new<T>();\n'+
      '    auto action=std::make_shared<T>();auto* ptr=action.get();*owner=std::move(action);return ptr;\n}\n'+
      'static ParticleAction* create_action(PActionEnum type,ActionOwner* owner)')
    .replace(/xr_new<(PA\w+)>\(\)/g,'allocate_action<$1>(owner)')
    .replace('u32 CParticleManager::LoadActions',
      'ParticleAction* CParticleManager::CreateAction(PActionEnum type){return create_action(type,nullptr);}\n\nu32 CParticleManager::LoadActions')
    .replace(/ParticleAction\* act\s*= CreateAction\s*\(\(PActionEnum\)R.r_u32\(\)\);/,
      'ActionOwner act;\n            create_action((PActionEnum)R.r_u32(),&act);')
    .replace(/pa->append\s*\(act\);/,'pa->append(std::move(act));')]
]);
patch('IGame_Level.cpp',[...airWorld,
  // A GRE world reload also retires persistent particle groups. Release their
  // child visuals while R4 still owns the level's sectors and shader tables.
  [/#include "igame_persistent.h"/i,s=>s+'\n#include "GammaPlay.h"'],
  [/Render->level_Unload\s*\(\);/,s=>
    'if(GammaPlayActive && g_pGamePersistent){\n'+
    '        auto& fx=*g_pGamePersistent;\n'+
    '        const auto count=fx.ps_active.size();\n'+
    '        fx.destroy_particles(true);\n'+
    '        Msg("* GRE level particles: retired=%u active=%u queued=%u",unsigned(count),unsigned(fx.ps_active.size()),unsigned(fx.ps_destroy.size()+fx.ps_needtoplay.size()));\n'+
    '    }\n    '+s],
  [/BOOL IGame_Level::Load\s*\(/,s=>'#include "GammaPlayGeometry.inl"\n'+s],
  [/ObjectSpace\.Load\(build_callback, serialize_callback, deserialize_callback\);/,s=>'if(!GammaPlayBuildLevel(ObjectSpace))'+s],
  [/#include "stdafx.h"/i,s=>s+'\n#include "GammaFrameProfile.h"'],
  frameSection('objects',/Objects\.Update\s*\(false\);(?=\s*g_hud->OnFrame)/),
  frameSection('hud',/g_hud->OnFrame\s*\(\);/),
  [/IGame_Level::~IGame_Level\s*\(\)\s*\{/,s=>s+'\n    GammaAirApi::reset();\n    extern void GammaReleaseCourier(IGame_Level*);GammaReleaseCourier(this);']
]);
put('../xrGame/GammaZoneIndex.inl',readFileSync('engine/GammaZoneIndex.inl'));
put('../xrGame/GammaAtlasObjects.inl',readFileSync('engine/GammaAtlasObjects.inl'));
patch('../xrGame/HUDManager.cpp',[
  [/void\s+CHUDManager::RenderUI\(\)\s*\{/,s=>s+'\n    static const bool cleanFrame=strstr(Core.Params,"-gamma_gre") && wcsstr(GetCommandLineW(),L"--gre-clean-frame");\n    if(cleanFrame||strstr(Core.Params,"-gamma_zone_tour"))return;']
]);
put('GammaRouteGuide.inl',readFileSync('engine/GammaRouteGuide.inl'));
put('GammaStairWalk.inl',readFileSync('engine/GammaStairWalk.inl'));
put('GammaDoorSurvey.inl',readFileSync('engine/GammaDoorSurvey.inl'));
put('GammaTransit.inl',readFileSync('engine/GammaTransit.inl'));
put('GammaZoneTour.inl',readFileSync('engine/GammaZoneTour.inl'));
put('../Layers/xrRender/GammaScreenshot.inl',readFileSync('engine/GammaScreenshot.inl'));
patch('../Layers/xrRender/r__screenshot.cpp',[
  [/#ifdef USE_DX11\s*void CRender::ScreenshotImpl[\s\S]*?(?=#else\s*\/\/\s*USE_DX11\s*void CRender::ScreenshotImpl)/,()=>
    '#ifdef USE_DX11\n#include "GammaScreenshot.inl"\n\n'],
  [/void CRender::ScreenshotAsyncBegin\(\)[\s\S]*?#else\s*\/\/\s*USE_DX11\s*(?=void CRender::ScreenshotAsyncEnd)/,s=>
    '#ifndef USE_DX11\n'+s.slice(0,s.indexOf('#ifdef USE_DX11'))]
]);
put('GammaSeam.inl',readFileSync('engine/GammaSeam.inl'));
put('GammaTerrainWalk.inl',readFileSync('engine/GammaTerrainWalk.inl'));
put('GammaRoad.h',readFileSync('engine/GammaRoad.h'));
put('../xrCDB/GammaSpatial.h',readFileSync('engine/GammaSpatial.h'));
put('../xrCDB/GammaRoom.h',readFileSync('engine/GammaRoom.h'));
put('../xrCDB/GammaCauseway.inl',readFileSync('engine/GammaCauseway.inl'));
put('../xrCDB/GammaCollisionPages.inl',readFileSync('engine/GammaCollisionPages.inl'));
put('../xrCDB/GammaSpatial.inl',readFileSync('engine/GammaSpatial.inl'));
put('../xrCDB/GammaSpatialRelease.inl',readFileSync('engine/GammaSpatialRelease.inl'));
patch('../xrCDB/ISpatial.h',[
  [/~ISpatial_DB\(\);/,s=>s+'\n    void releaseCachedItems(const char* label);']
]);
patch('../xrCDB/ISpatial.cpp',[
  [/void\s+ISpatial_DB::initialize\(/,s=>'#include "GammaSpatialRelease.inl"\n\n'+s]
]);
for(const name of ['GammaContact.h','GammaContact.inl'])put('../xrCDB/'+name,readFileSync('engine/'+name));
put('../xrPhysics/GammaActorContact.inl',readFileSync('engine/GammaActorContact.inl'));
patch('../xrPhysics/PHActorCharacter.cpp',[
  [/#include "PhysicsCommon.h"/,s=>s+'\n#include "PHWorld.h"\n#include "../xrCDB/xr_area.h"\n#include "../xrCDB/GammaContact.h"'],
  [/inherited::PhTune\(\s*step\s*\);/,s=>s+'\n#include "GammaActorContact.inl"']
]);
for(const name of ['GammaAtlas.h','GammaAtlas.inl','GammaShaft.inl','GammaBiome.h','GammaBiome.inl'])put('../xrCDB/'+name,readFileSync('engine/'+name));
for(const name of ['GammaPass.h','GammaPass.inl'])put('../xrCDB/'+name,readFileSync('engine/'+name));
put('../xrCDB/GammaLand.h',readFileSync('engine/GammaLand.h'));
put('../xrCDB/GammaLand.inl',readFileSync('engine/GammaLand.inl'));
put('../xrCDB/GammaLink.inl',readFileSync('engine/GammaLink.inl'));
for(const name of ['GammaReplace.inl','GammaCut.h'])put('../xrCDB/'+name,readFileSync('engine/'+name));
put('../xrSound/GammaOcclusion.h',readFileSync('engine/GammaOcclusion.h'));
put('../xrSound/GammaOcclusion.inl',readFileSync('engine/GammaOcclusion.inl'));
patch('../xrSound/SoundRender_Emitter.cpp',[
  [/memset\(occluder, 0, sizeof\(Fvector\)\);/,()=>'memset(occluder, 0, sizeof(occluder));']
]);
patch('../xrSound/SoundRender_Core_Processor.cpp',[
  [/#include "SoundRender_Source.h"/,s=>s+'\n#include "GammaOcclusion.inl"'],
  [/range = dir\.magnitude\s*\(\);\s*dir\.div\s*\(range\);\s*if \(0 != geom_MODEL\)/,s=>
    s.replace('dir.div','if(range<=EPS)return occ_value;\n\tdir.div')],
  [/bool bNeedFullTest = true;[\s\S]*?if \(0 != geom_SOM\)/,()=>
    'if(GammaAudio::obstruction(geom_DB,geom_MODEL,base,dir,range,occ)!=GammaAudio::Hit::Clear)\n'+
    '            occ_value=psSoundOcclusionScale;\n        if (0 != geom_SOM)']
]);
patch('../xrCDB/xr_area_raypick.cpp',[
  [/CDB::TRI&\s+T\s*=\s*Static\.get_tris\(\) \[ R->id \];[\s\S]*?cache->verts\[2\]\.set\s*\(V\[T\.verts\[2\]\]\);/,
    ()=>'for(int i=0;i<3;i++)cache->verts[i]=R->verts[i];']
]);
patch('../xrPhysics/PHSimpleCharacter.cpp',[
  [/Fvector pos;GetPosition\( pos \);pos.y \+= material_pick_upset;/,()=>
    'Fvector pos;\n    if(!b_exist&&PhysicsRefObject())pos=PhysicsRefObject()->ObjectPosition();\n'+
    '    else GetPosition(pos);\n    pos.y+=material_pick_upset;'],
  [/#include "CalculateTriangle.h"/,s=>s+'\n#include "../xrCDB/GammaSpatial.h"'],
  [/CalculateInitTriangle\( inl_ph_world\(\)\.ObjectSpace\(\)\.GetStaticTris\(\)\+tri_id,[^\n]+\n\s*Fvector\* verts=inl_ph_world\(\)\.ObjectSpace\(\)\.GetStaticVerts\(\);/,()=>
    'auto face=GammaSpatial::resolve(inl_ph_world().ObjectSpace().GetStaticModel(),tri_id);\n'+
    '    if(!face.model)return false;\n    const Fvector* verts=face.vertices();\n'+
    '    CalculateInitTriangle(face.triangle(),tri,verts);'],
  [/CDB::TRI\s*\* tri\s*= inl_ph_world\(\)\.ObjectSpace\(\)\.GetStaticTris\( \) \+ R\.element;/,()=>
    'auto face=GammaSpatial::resolve(inl_ph_world().ObjectSpace().GetStaticModel(),R.element);\n'+
    '        if(!face.model)return false;\n        CDB::TRI* tri=face.triangle();']
]);
const r4='../Layers/xrRenderPC_R4/';
// Keep the original rain projection, stencil and draw calls. In wet-material
// mode its lifetime follows CEnvironment even after precipitation stops.
patch(r4+'r4_R_rain.cpp',[
  [/void CRender::render_rain\(\)/,s=>'extern ENGINE_API Fvector4 ps_gamma_wet_shape;\n'+s],
  [/if \(ps_ssfx_gloss_method == 0\)\s*fRainFactor =/,s=>s.replace('== 0','== 0 && ps_gamma_wet_shape.x < 0.5f')]
]);
patch(r4+'r4_rendertarget_draw_rain.cpp',[
  [/void CRenderTarget::draw_rain/,s=>'extern ENGINE_API Fvector4 ps_gamma_wet_shape;\nextern ENGINE_API Fvector4 ps_gamma_wet_objects;\nnamespace GammaRainTiming {void normal(bool);}\n'+s],
  [/\/\/\s*Apply normal\s+RCache\.set_Element\s*\(s_rain->E\[2\]\);/,s=>String.raw`// With no drops or runoff GRW5 outputs the unchanged normal. Preserve the
        // original G-buffer precision and skip the redundant fullscreen copy.
        // Check every active patch shader before suppressing its output.
        auto wetPatch=[](const ref_selement& element){
            auto& table=element->passes[0]->constants;
            return table && table->get("gammaWetShape") && table->get("gammaWetObjects");
        };
        const bool still=fRainFactor==0 || (ps_gamma_wet_objects.y==0 && ps_gamma_wet_objects.z==0);
        bool skipNormals=ps_gamma_wet_shape.x>.5f && still && wetPatch(s_rain->E[1]);
        if(skipNormals && RImplementation.o.dx10_msaa){
            const u32 count=RImplementation.o.dx10_msaa_opt?1:RImplementation.o.dx10_msaa_samples;
            for(u32 i=0;i<count;++i)skipNormals=skipNormals && wetPatch(s_rain_msaa[i]->E[0]);
        }
        GammaRainTiming::normal(!skipNormals);
        if(!skipNormals){
        ${s}`],
  [/\/\/\s*Apply gloss\s+RCache\.set_Element\s*\(s_rain->E\[3\]\);/,s=>'}\n        '+s],
  [/RCache.set_c\s*\("RainFallof",[^;]+;/,()=> ''],
  ...['s_rain->E\\[1\\]','s_rain_msaa\\[0\\]->E\\[0\\]','s_rain_msaa\\[i\\]->E\\[0\\]'].map(element=>
    [new RegExp('RCache\\.set_Element\\s*\\(\\s*'+element+'\\s*\\);'),s=>s+
      '\n        RCache.set_c("RainFallof", ps_r3_dyn_wet_surf_near, ps_r3_dyn_wet_surf_far, fRainFar, 0.f);'])
]);
patch('../xrGame/Actor_Network.cpp',[
  [/#include "pch_script.h"/,s=>s+'\n#include "../xrCDB/GammaAtlas.h"\n#include "../xrEngine/GammaSave.h"'],
  [/if \(!CInventoryOwner::net_Spawn\(DC\)\)/,s=>String.raw`// Choose the initial road spawn before the actor and capsule are created.
    if(E&&strstr(Core.Params,"-gamma_yanov")&&!GammaSave::loading()&&GammaAtlas::current(Level().ObjectSpace.GetStaticModel())){
        E->o_Position.set(-119.f,19.82f,-348.f);
        E->o_torso.yaw=-2.64f;
        E->o_Angle.y=E->o_torso.yaw;
        Msg("* Gamma pass: new actor on Zaton road");
    }
    `+s]
]);
put(r4+'GammaShadowStream.inl',readFileSync('engine/GammaShadowStream.inl'));
put(r4+'GammaMapStream.inl',readFileSync('engine/GammaMapStream.inl'));
put(r4+'GammaTrailR4.inl',readFileSync('engine/GammaTrailR4.inl'));
put(r4+'GammaViewCache.h',readFileSync('engine/GammaViewCache.h'));
put(r4+'GammaStand.h',readFileSync('engine/GammaStand.h'));
put(r4+'GammaFarGroves.inl',readFileSync('engine/GammaFarGroves.inl'));
put(r4+'GammaDraw.inl',readFileSync('engine/GammaDraw.inl'));
put(r4+'GammaCutR4.inl',readFileSync('engine/GammaCutR4.inl'));
put(r4+'GammaAtlasR4.inl',readFileSync('engine/GammaAtlasR4.inl'));
put(r4+'GammaR4Release.inl',readFileSync('engine/GammaR4Release.inl'));
put('../Layers/xrRender/GammaRainRelease.inl',readFileSync('engine/GammaRainRelease.inl'));
put('../Layers/xrRender/GammaModelAudit.inl',readFileSync('engine/GammaModelAudit.inl'));
patch('../Layers/xrRender/ModelPool.h',[
  [/void\s+dump\s*\(\);/,s=>s+'\n#if RENDER==R_R4\n    void auditMenu() const;\n#endif']
]);
patch('../Layers/xrRender/ModelPool.cpp',[
  [/void CModelPool::dump\(\)/,s=>'#include "GammaModelAudit.inl"\n\n'+s]
]);
patch('../Layers/xrRender/dxRainRender.h',[
  [/virtual ~dxRainRender\(\);/,s=>s+'\n#if RENDER==R_R4\n    static void startLevel();\n    static void finishLevel(bool audit);\n#endif']
]);
patch('../Layers/xrRender/dxRainRender.cpp',[
  ...streamBindings(4),
  [/int current_items;/,s=>s+'\n#include "GammaRainRelease.inl"']
]);
put(r4+'GammaFoliage.inl',readFileSync('engine/GammaFoliage.inl'));
put('../Layers/xrRender/GammaLights.inl',readFileSync('engine/GammaLights.inl'));
patch('../Layers/xrRender/Light_DB.cpp',[
  [/sun_adapted->set_position\s*\(AP\s*\);/,s=>'AP.mad(Device.vCameraPosition,AD,-500.f);\n        '+s],
  [/#include "light_db.h"/,s=>s+'\n#include "../../xrCDB/GammaAtlas.h"\n#include "../../xrEngine/IGame_Level.h"'],
  [/R_ASSERT2\(sun_original && sun_adapted,"Where is sun\?"\);/,s=>s+'\n#include "GammaLights.inl"']
]);
patch('../Layers/xrRender/DetailManager.cpp',[
  [/if \(!FS.exist\("\$level\$","level.details"\)\)/,()=>String.raw`float shift=0;LPCSTR gammaLevel=nullptr;
#if RENDER==R_R4
    extern float GammaDetailShift(CDetailManager*,LPCSTR&);
    shift=GammaDetailShift(this,gammaLevel);
#endif
    auto path=shift?"$game_levels$":"$level$";
    string_path gammaDetail;
    if(gammaLevel)sprintf_s(gammaDetail,"%s\\level.details",gammaLevel);
    auto name=gammaLevel?gammaDetail:"level.details";
    if (!FS.exist(path,name))`],
  [/FS.update_path\s*\(fn,"\$level\$","level.details"\);/,()=>'FS.update_path(fn,path,name);'],
  [/dtFS->r_chunk_safe\s*\(0,&dtH,sizeof\(dtH\)\);/,s=>s+'\n    dtH.offs_z-=int(shift/dm_slot_size);']
]);
patch('../Layers/xrRender/FSkinned.cpp',[
  ...['PM','ST'].map(kind=>[new RegExp('void CSkeletonX_'+kind+'::Render\\s*\\(float LOD\\)\\s*\\{'),
    s=>s+'\n#if defined(R_R4) && RENDER == R_R4\n    if(!p_rm_Vertices)_Load_hw(*this,nullptr);\n#endif']),
  [/void CSkeletonX_ext::_Load_hw\s*\(Fvisual& V, void \*\s*_verts_\)\s*\{[\s\S]*?\n\}(?=\s*#else\s*\/\/\s*USE_DX11\s+void CSkeletonX_ext::_Load_hw)/,s=>{
    const backup=/Vertices[1234]W\.create\s*\([^;]+;/g;
    if(s.match(backup)?.length!==4)throw Error('Unexpected skin vertex backup');
    return s.replace(backup,m=>m+'\n                if(!V.p_rm_Indices)return;')
      .replace('{','{\n#if defined(R_R4) && RENDER == R_R4\n'+
        '    const bool restore=_verts_==nullptr;\n'+
        '    if(restore){\n'+
        '        if(GammaFrame12::shareSkin(V,false))return;\n'+
        '        switch(RenderMode){\n'+
        '        case RM_SINGLE:case RM_SKINNING_1B:_verts_=*Vertices1W;break;\n'+
        '        case RM_SKINNING_2B:_verts_=*Vertices2W;break;\n'+
        '        case RM_SKINNING_3B:_verts_=*Vertices3W;break;\n'+
        '        case RM_SKINNING_4B:_verts_=*Vertices4W;break;\n'+
        '        }\n'+
        '        R_ASSERT(_verts_ && *m_Indices && V.iCount==m_Indices.size());\n'+
        '        if(!V.p_rm_Indices){\n'+
        '            R_CHK(dx10BufferUtils::CreateIndexBuffer(&V.p_rm_Indices,*m_Indices,V.iCount*2));\n'+
        '            HW.stats_manager.increment_stats_ib(V.p_rm_Indices);\n'+
        '        }\n'+
        '    }\n#endif')
      .replace(/\n\}$/, '\n#if defined(R_R4) && RENDER == R_R4\n    if(restore)GammaFrame12::shareSkin(V,true);\n#endif\n}');
  }],
  [/#include "SkeletonX.h"/,s=>s+'\n#if defined(R_R4) && RENDER == R_R4\nclass Fvisual; namespace GammaFrame12 {void registerPart(const void*,IReader*,unsigned,unsigned);void clonePart(Fvisual*,Fvisual*);bool shareSkin(Fvisual&,bool);}\n#endif'],
  ...['PM','ST'].map(kind=>[new RegExp('void CSkeletonX_'+kind+'::Load\\([^}]+?_Load_hw\\s*\\(\\*this,_verts_\\);'),
    s=>s+'\n#if defined(R_R4) && RENDER == R_R4\n    '+(kind==='PM'?'if(nSWI.count)GammaFrame12::registerPart(this,data,nSWI.sw[0].offset,nSWI.sw[0].num_tris*3);':'GammaFrame12::registerPart(this,data,0,dwPrimitives*3);')+'\n#endif']),
  ...['PM','ST'].map(kind=>[new RegExp('void CSkeletonX_'+kind+'::Copy\\s*\\([^}]+?_Copy\\s*\\(\\(CSkeletonX\\*\\)X\\);'),
    s=>s+'\n#if defined(R_R4) && RENDER == R_R4\n    GammaFrame12::clonePart(this,X);\n#endif'])
]);
patch('../Layers/xrRender/FBasicVisual.cpp',[
  [/void dxRender_Visual::Load\(const char\* N, IReader\* data, u32\)/,s=>
    '#if defined(R_R4) && RENDER == R_R4\nnamespace GammaFrame12 {bool deferSkinMaterial(dxRender_Visual*,const char*,const char*,int);}\n#endif\n'+s.replace('u32)','u32 flags)')],
  [/shader\.create\(fnS, fnT\);/,s=>
    '#if defined(R_R4) && RENDER == R_R4\n        if((flags&VLOAD_NOVERTICES)&&GammaFrame12::deferSkinMaterial(this,fnS,fnT,RImplementation.m_skinning))return;\n#endif\n        '+s]
]);
patch('../Layers/xrRender/FVisual.cpp',[
  [/dwPrimitives\s*=\s*iCount\/3;\s*#ifdef USE_DX11\s*\/\/BOOL/,s=>s.replace('//BOOL',
    '\n#if defined(R_R4) && RENDER == R_R4\n            if((dwFlags&VLOAD_NOVERTICES)&&GammaFrame12::deferSkin())return;\n#endif\n            //BOOL')],
  [/Fvisual::~Fvisual\(\)\s*\{/,s=>'#if defined(R_R4) && RENDER == R_R4\nnamespace GammaFrame12 {void forgetPart(Fvisual*);bool deferSkin();}\n#endif\n'+s+'\n#if defined(R_R4) && RENDER == R_R4\n    GammaFrame12::forgetPart(this);\n#endif']
]);
patch('../Layers/xrRenderDX10/3DFluid/dx103DFluidManager.h',[
  [/void SetScreenSize\(int width, int height\)/,s=>'bool GammaReady() const { return m_bInited; }\n    '+s]
]);
// The native scene does not draw the legacy HUD. Keep its owned material
// description until the UI, debug renderer or a wallmark actually binds it.

const r4Host='#include "../../xrEngine/GammaPlay.h"';
patch('../Layers/xrRender/dxUIShader.h',[
  [/virtual bool inited\(\) \{return hShader;\}/,()=> 'virtual bool inited() {return hShader || gammaShader.size()!=0;}'],
  [/ref_shader\s+hShader;/,s=>s+'\n    shared_str gammaShader,gammaTexture;\n    bool gammaUncached=false;\n    ref_shader& gammaBind();']
]);
patch('../Layers/xrRender/dxUIShader.cpp',[
  [/#include "dxUIShader.h"/,s=>s+r4Only(r4Host)],
  [/void dxUIShader::create\(LPCSTR sh, LPCSTR tex, bool no_cache\)\s*\{/,s=>
    'ref_shader& dxUIShader::gammaBind(){\n'+
    '    if(gammaShader.size()){\n'+
    '        if(gammaUncached)hShader.create(*gammaShader,*gammaTexture);\n'+
    '        else hShader=GetCachedUIShader(*gammaShader,*gammaTexture);\n'+
    '        gammaShader=nullptr;gammaTexture=nullptr;\n'+
    '    }\n    return hShader;\n}\n\n'+s+
    r4Only('    if(GammaPlayActive&&sh&&*sh){\n'+
      '        gammaShader=sh;gammaTexture=tex;gammaUncached=no_cache;\n'+
      '        hShader.destroy();return;\n    }')+
    '    gammaShader=nullptr;gammaTexture=nullptr;']
]);
patch('../Layers/xrRender/dxUIRender.cpp',[
  [/#include "dxUIShader.h"/,s=>s+r4Only(r4Host)],
  [/void dxUIRender::CreateUIGeom\(\)\s*\{/,s=>s+r4Only('    if(GammaPlayActive)return;')],
  [/void dxUIRender::StartPrimitive\([^{]*\{/,s=>s+r4Only(
    '    if(!hGeom_TL)hGeom_TL.create(FVF::F_TL,RCache.Vertex.Buffer(),0);\n'+
    '    if(!hGeom_LIT)hGeom_LIT.create(FVF::F_LIT,RCache.Vertex.Buffer(),0);')],
  [/VERIFY\(pShader->hShader\);/,s=>'pShader->gammaBind();\n    '+s]
]);
patch('../Layers/xrRender/dxDebugRender.cpp',[
  [/\(\(dxUIShader\*\)&\*shader\)->hShader/,s=>s.replace('hShader','gammaBind()')]
]);
patch('../Layers/xrRender/dxEnvironmentRender.cpp',[
  [/#include "stdafx.h"/,s=>s+r4Only(r4Host+'\nnamespace GammaLevelResidency {bool skipSkyBinding();}')],
  [/void dxEnvironmentRender::OnFrame\(CEnvironment &env\)\s*\{/,s=>s+r4Only('    if(GammaLevelResidency::skipSkyBinding())return;')],
  [/void dxEnvironmentRender::OnDeviceCreate\(\)\s*\{/,s=>s+r4Only('    if(GammaPlayActive)return;')],
  [/if \(env.bNeed_re_create_env\)/,()=> 'if (env.bNeed_re_create_env||!sh_2sky||!sh_2geom)'],
  [/void dxEnvironmentRender::RenderClouds\(CEnvironment &env\)\s*\{/,s=>s+r4Only(
    '    if(!clouds_sh||!clouds_geom){\n'+
    '        clouds_sh.create("clouds","null");\n'+
    '        clouds_geom.create(v_clouds_fvf,RCache.Vertex.Buffer(),RCache.Index.Buffer());\n    }')]
]);
patch(r4+'CSCompiler.cpp',[
  [/m_Textures\[stage\] = texture->get_SRView\(\);/,s=>
    'if(auto* surface=texture->surface_get())surface->Release();\n    '+s]
]);
patch('../Layers/xrRender/xrRender_console.cpp',[
  // Defaults and bounds from Monolith.
  [/void\s+xrRender_initconsole\s*\(\)\s*\{/,s=>`Fvector4 ps_ssfx_sss_quality = {12.f, 4.f, 1.f, 1.f};
Fvector3 ps_ssfx_water_quality = {1.f, 2.f, 0.f};
int ps_ssfx_ssr_quality = 0;
`+s+`
	if (FS.path_exist("$gre_gamma$")) {
		CMD4(CCC_Vector4, "ssfx_sss_quality", &ps_ssfx_sss_quality, Fvector4().set(1, 1, 0, 0), Fvector4().set(24, 12, 1, 1));
		CMD4(CCC_Vector3, "ssfx_water_quality", &ps_ssfx_water_quality, Fvector3().set(0, 0, 0), Fvector3().set(4, 3, 0));
		CMD4(CCC_Integer, "ssfx_ssr_quality", &ps_ssfx_ssr_quality, 0, 5);
	}`]
]);
put('../Layers/xrRender/GammaShaderFamily.h',readFileSync('engine/GammaShaderFamily.h'));
patch(r4+'r4.cpp',[
  [/IReader\*\s+R\s*= FS\.r_open\s*\("\$game_shaders\$",pname\);/,s=>
    'IReader* R=GammaShaderFamily::include(pFileName);\n\t\tif(!R)R=FS.r_open("$game_shaders$",pname);'],
  // init_cacades() only resizes the array. A minimal startup profile never
  // executes the SSFX console command that populates its projection sizes.
  [/void\s+CRender::create\s*\(\s*\)\s*\{/,s=>s+'\n    init_cascades();'],
  [/void\s+CRender::destroy\s*\(\)\s*\{/,s=>s+'\n    GammaRainTiming::release();'],
  [/ShaderElement\*\s+CRender::rimp_select_sh_static\b[^]*?return pVisual->shader->E\[id\]/,s=>
    'namespace GammaRainTiming {extern const bool enabled;void release();void terrain(dxRender_Visual*,bool,float,float);}\n'+
    s.replace('return pVisual','if(GammaRainTiming::enabled && id!=SE_R2_SHADOW)GammaRainTiming::terrain(pVisual,id==SE_R2_NORMAL_HQ,_sqrt(cdist_sq)-pVisual->vis.sphere.R,r_dtex_range);\n    return pVisual')],
  ...['Normal','Near','Far'].map(name=>[new RegExp('void\\s+CRender::rm'+name+'\\s*\\(\\)\\s*\\{'),s=>s+'\n    if(!HW.pContext)return;']),
  [/surface\.Surface = texture->get_SRView\(\);/,s=>
    'if(auto* resource=texture->surface_get())resource->Release();\n    '+s],
  [/add_StaticWallmark\s*\(pShader->hShader,/,s=>s.replace('hShader','gammaBind()')],
  [/CRender RImplementation;/,s=>s+'\n#include "GammaAuxiliaryR4.inl"'],
  [/D3D_QUERY_DESC\s+qdesc;[^{}]*?::PortalTraverser\.initialize\(\);[^{}]*?FluidManager\.SetScreenSize\(Device\.dwWidth, Device\.dwHeight\);/,()=>
    'ZeroMemory(q_sync_point,sizeof(q_sync_point));\n'+
    '    if(Target->GammaReady())GammaLevelResidency::ensureEvents(*this);\n'+
    '    ::PortalTraverser.initialize();\n'+
    '    if(Target->GammaReady())GammaLevelResidency::ensureFluid();\n'+
    '    GammaLevelResidency::reportAux(*this,"boot");'],
  [/(void CRender::reset_end\(\)\s*\{)\s*D3D_QUERY_DESC\s+qdesc;[\s\S]*?(Target\s*=\s*xr_new<CRenderTarget>\s*\(\);)/,
    s=>s.replace(/D3D_QUERY_DESC[\s\S]*?(?=Target\s*=)/,'')+'\n    if(Target->GammaReady())GammaLevelResidency::ensureEvents(*this);'],
  [/FluidManager\.Destroy\(\);/,s=>'GammaLevelResidency::reportAux(*this,"end");\n    '+s],
  [/#include "stdafx.h"/,s=>s+'\nclass CRender; namespace GammaLevelResidency { void openProfile(); void closeProfile(); bool deferred(); void requestMaterial(CRender&,unsigned); }\n#include "../xrRender/GammaShaderFamily.h"'],
  [/void\s+CRender::create\s*\(\)\s*\{/,s=>s+'\n    GammaLevelResidency::openProfile();'],
  [/void\s+CRender::destroy\s*\(\)\s*\{/,s=>s+'\n    GammaLevelResidency::closeProfile();'],
  [/VERIFY\(id<int\(Shaders.size\(\)\)\);/,s=>s+' GammaLevelResidency::requestMaterial(*this,id);'],
  [/void\s+CRender::reset_begin\s*\(\)[\s\S]+?(?=void\s+CRender::OnFrame)/,s=>{
    const pattern=/if \(b_loaded && \(\(dm_current_size/g;
    if(s.match(pattern)?.length!==2)throw Error('Unexpected details reset');
    return s.replace(pattern,'if (b_loaded && !GammaLevelResidency::deferred() && ((dm_current_size');
  }],
  [/void\s+CRender::add_Visual\s*\(IRenderVisual\* V, bool ignore_opt\)\s*\{/,s=>'namespace GammaFrame12 {bool captureVisual(IRenderVisual*,const Fmatrix*,BOOL,BOOL);}\n'+s+'\n    if(GammaFrame12::captureVisual(V,val_pTransform,val_bHUD,val_bInvisible))return;\n    '],
  [/HRESULT\s+CRender::shader_compile\s*\(/,s=>'#include "GammaScatterR4.inl"\n#include "GammaWetR4.inl"\n#include "GammaDetailR4.inl"\n#include "GammaGradeR4.inl"\n#include "GammaSsrR4.inl"\n'+s],
  [/u32 const file_crc = crc32\(pSrcData, SrcDataLen\);/,s=>
    // Our shader changes are written for AXR sources. The full GAMMA profile
    // keeps its own shaders until they are ported on top of them.
    'std::string gammaTerrain;\n'+
    '    const bool gammaManaged=(strstr(Core.Params,"-gamma_gre")||strstr(Core.Params,"-gamma_weather"))&&!GammaShaderFamily::profile();\n'+
    `    if(pTarget[0]=='p' && !_stricmp(name,"bloom_luminance_3") && gammaManaged){
        if(!GammaGradeR4::luminance(pSrcData,SrcDataLen,gammaTerrain)){
            Msg("! Gamma eye: unsupported shader %s",name);return E_FAIL;
        }
        pSrcData=reinterpret_cast<const DWORD*>(gammaTerrain.data());SrcDataLen=UINT(gammaTerrain.size());
    }
    if(pTarget[0]=='p' && !_strnicmp(name,"combine_2_",10) && gammaManaged){
        if(!GammaGradeR4::adapt(pSrcData,SrcDataLen,gammaTerrain)){
            Msg("! Gamma LUT: unsupported shader %s",name);return E_FAIL;
        }
        pSrcData=reinterpret_cast<const DWORD*>(gammaTerrain.data());SrcDataLen=UINT(gammaTerrain.size());
    }
`+
    '    if(pTarget[0]==\'p\' && gammaManaged && (!_stricmp(name,"ssfx_ao")||!_stricmp(name,"ssfx_ao_blur"))){\n'+
    '        if(!GammaOcclusionR4::adapt(pSrcData,SrcDataLen,gammaTerrain,name[7]!=0)){Msg("! Gamma AO: unsupported %s",name);return E_FAIL;}\n'+
    '        pSrcData=reinterpret_cast<const DWORD*>(gammaTerrain.data());SrcDataLen=UINT(gammaTerrain.size());\n    }\n'+
    `    if(pTarget[0]=='p' && gammaManaged && (!_stricmp(name,"ogse_sunshafts_blur") ||
        !_stricmp(name,"ogse_sunshafts_final") || !strncmp(name,"accum_volumetric_sun_",21))){
        if(!GammaScatterR4::prepareShafts(pSrcData,SrcDataLen,gammaTerrain)){
            Msg("! Gamma shafts: unsupported shader %s",name);return E_FAIL;
        }
        pSrcData=reinterpret_cast<const DWORD*>(gammaTerrain.data());SrcDataLen=UINT(gammaTerrain.size());
    }
`+
    '    const bool gammaScatter=strstr(Core.Params,"-gamma_scatter")&&!GammaShaderFamily::profile();\n'+
    '    const bool gammaWater=strstr(name,"water") && (gammaScatter||gammaManaged);\n'+
    '    if(pTarget[0]==\'v\' && gammaWater && GammaScatterR4::waterVertex(pSrcData,SrcDataLen,gammaTerrain)){\n'+
    '        pSrcData=reinterpret_cast<const DWORD*>(gammaTerrain.data());SrcDataLen=UINT(gammaTerrain.size());\n'+
    '    }\n'+
    `    if(pTarget[0]=='p' && !strncmp(name,"deffer_base_",12) && (strstr(name,"_d")||strstr(name,"_steep")) &&
        gammaManaged){
        if(GammaDetailR4::adapt(pSrcData,SrcDataLen,gammaTerrain)){
            pSrcData=reinterpret_cast<const DWORD*>(gammaTerrain.data());SrcDataLen=UINT(gammaTerrain.size());
        }else Msg("! Gamma details: unsupported shader %s",name);
    }
`+
    '    const bool gammaDistant=strstr(name,"deffer_impl_flat") && !strstr(name,"deffer_impl_flat_d");\n'+
    '    if(pTarget[0]==\'p\' && (strstr(name,"deffer_terrain_high")||gammaDistant) && gammaManaged){\n'+
    '        if(GammaWetR4::terrain(pSrcData,SrcDataLen,gammaTerrain,gammaDistant)){\n'+
    '            pSrcData=reinterpret_cast<const DWORD*>(gammaTerrain.data());SrcDataLen=UINT(gammaTerrain.size());\n'+
    '        }else Msg("! Gamma terrain: unsupported shader %s",name);\n'+
    '    }\n'+
    '    if(pTarget[0]==\'p\' && !strncmp(name,"ssfx_ssr",8) && (name[8]!=\'_\' || !strncmp(name+8,"_blur",5) || !strncmp(name+8,"_combine",8)) && gammaManaged){\n'+
    '        bool adapted=false;\n'+
    '        if(name[8]==\'_\')adapted=GammaSsrR4::edges(pSrcData,SrcDataLen,gammaTerrain,name[9]==\'b\');\n'+
    '        else {\n'+
    '            includer loader; LPCVOID header=nullptr; UINT size=0;\n'+
    '            if(SUCCEEDED(loader.Open(D3D_INCLUDE_LOCAL,"screenspace_reflections.h",nullptr,&header,&size))){\n'+
    '                adapted=GammaSsrR4::adapt(pSrcData,SrcDataLen,gammaTerrain,std::string(static_cast<const char*>(header),size));\n'+
    '                loader.Close(header);\n'+
    '            }\n'+
    '        }\n'+
    '        if(adapted){\n'+
    '            pSrcData=reinterpret_cast<const DWORD*>(gammaTerrain.data());SrcDataLen=UINT(gammaTerrain.size());\n'+
    '        }else Msg("! Gamma SSR: unsupported shader %s",name);\n'+
    '    }\n'+
    '    if(pTarget[0]==\'p\' && strstr(name,"rain_patch_normal_") && gammaManaged){\n'+
    '        if(GammaWetR4::rain(pSrcData,SrcDataLen,gammaTerrain)){\n'+
    '            pSrcData=reinterpret_cast<const DWORD*>(gammaTerrain.data());SrcDataLen=UINT(gammaTerrain.size());\n'+
    '        }else Msg("! Gamma rain: unsupported shader %s",name);\n'+
    '    }\n'+
    '    std::string gammaSource;\n'+
    '    const DWORD* gammaOriginal=pSrcData;const UINT gammaLength=SrcDataLen;\n'+
    '    if(pTarget[0]==\'p\' && (gammaWater || (gammaManaged && (strstr(name,"combine_1")||strstr(name,"accum_sun_near")||strstr(name,"accum_sun_far"))) || (gammaScatter && (strstr(name,"combine_1")||strstr(name,"accum_")||strstr(name,"clouds")||strstr(name,"effects_rain")))) &&\n'+
    '       GammaScatterR4::prepare(pSrcData,SrcDataLen,gammaSource,gammaScatter,gammaManaged)){\n'+
    '        pSrcData=reinterpret_cast<const DWORD*>(gammaSource.data());SrcDataLen=UINT(gammaSource.size());\n'+
    '    }\n    '+s.replace("u32 const","u32")],
  [/&pErrorBuf\s*\);\s*(?=if \(SUCCEEDED\(_result\)\))/,s=>s+
    'bool gammaCreated=false;\n'+
    '        if(SUCCEEDED(_result)&&!gammaSource.empty()){\n'+
    '            _result=create_shader(pTarget,reinterpret_cast<DWORD*>(pShaderBuf->GetBufferPointer()),u32(pShaderBuf->GetBufferSize()),file_name,result,o.disasm);\n'+
    '            gammaCreated=SUCCEEDED(_result);\n'+
    '            if(!gammaCreated){SPS* gammaPS=static_cast<SPS*>(result);_RELEASE(gammaPS->ps);}\n'+
    '        }\n'+
    '        if(FAILED(_result)&&!gammaSource.empty()){\n'+
    '            Msg("! Gamma shader incompatible with override, using original");\n'+
    '            _RELEASE(pShaderBuf);_RELEASE(pErrorBuf);\n'+
    '            file_crc=crc32(gammaOriginal,gammaLength);\n'+
    '            _result=D3DCompile(gammaOriginal,gammaLength,"",defines,&Includer,pFunctionName,pTarget,Flags,0,&pShaderBuf,&pErrorBuf);\n'+
    '        }\n        '],
  [/_result = create_shader\(pTarget, reinterpret_cast<DWORD\*>\(file->pointer\(\)\),[^;]+;/,s=>
    '{'+s+'\n                        if(FAILED(_result)&&!gammaSource.empty()){SPS* gammaPS=static_cast<SPS*>(result);_RELEASE(gammaPS->ps);}\n                    }'],
  [/_result = create_shader\(pTarget, reinterpret_cast<DWORD\*>\(pShaderBuf->GetBufferPointer\(\)\),[^;]+;/,
    s=>'if(!gammaCreated) '+s+'\n            if(!gammaSource.empty()){_RELEASE(pShaderBuf);_RELEASE(pErrorBuf);}'],
  // SSFX 23 quality switches used by GAMMA's shaders.
  [/defines\[def_it\]\.Name = "SSFX_MODEXE";/,s=>`string32 gammaQuality[5];
	if (GammaShaderFamily::profile()) {
		const struct { LPCSTR name; int value; } gammaDefines[] = {
			{"SSFX_SSR_QUALITY", clampr(ps_ssfx_ssr_quality, 0, 5)},
			{"SSFX_WATER_QUALITY", clampr(int(ps_ssfx_water_quality.x), 0, 4)},
			{"SSFX_WATER_PARALLAX", clampr(int(ps_ssfx_water_quality.y), 0, 3)},
			{"SSFX_SSS_DIR_QUALITY", clampr(int(ps_ssfx_sss_quality.x), 1, 24)},
			{"SSFX_SSS_OMNI_QUALITY", clampr(int(ps_ssfx_sss_quality.y), 1, 12)}
		};
		for (int i = 0; i < 5; ++i) {
			xr_sprintf(gammaQuality[i], "%d", gammaDefines[i].value);
			defines[def_it].Name = gammaDefines[i].name;
			defines[def_it++].Definition = gammaQuality[i];
			xr_strcat(sh_name, gammaQuality[i]);
			len += xr_strlen(gammaQuality[i]);
		}
	}
	`+s],
  [/#include "r4.h"/,s=>s+'\nextern Fvector4 ps_ssfx_sss_quality;extern Fvector3 ps_ssfx_water_quality;extern int ps_ssfx_ssr_quality;\nnamespace GammaAtlasR4 {void mountDetails(CRender&);void selectDetails(CRender&);void unloadDetails(CRender&);}'],
  [/Details->Unload\(\);/,s=>'GammaAtlasR4::unloadDetails(*this);\n        '+s],
  [/Details->Load\(\);/,s=>s+'\n        GammaAtlasR4::mountDetails(*this);'],
  [/if \(ps_r2_ls_flags.test\(R2FLAG_EXP_MT_CALC\) && g_pGameLevel\)/,s=>
    'static const bool gammaAudit=strstr(Core.Params,"-gamma_smoke")&&strstr(Core.Params,"-gamma_cycles ");\n'+
    '    if(gammaAudit){\n'+
    '        static bool hadLevel=false;\n'+
    '        if(g_pGameLevel&&b_loaded)hadLevel=true;\n'+
    '        if(!g_pGameLevel&&hadLevel){hadLevel=false;Models->auditMenu();}\n'+
    '    }\n    GammaAtlasR4::selectDetails(*this);\n    '+s]
]);
patch(r4+'blender_ss_sunshafts.cpp',[
  [/#include "Blender_ss_sunshafts\.h"/,s=>s+'\n#include "../xrRender/GammaShaderFamily.h"'],
  [/[\s\S]+/,s=>{
    if(s.split('"ogse_ssss_notransform"').length!==6)throw Error('Sun shaft passes changed');
    // Anomaly kept the original file name.
    return s.replaceAll('"ogse_ssss_notransform"','GammaShaderFamily::profile()?"ssss_notransform":"ogse_ssss_notransform"');
  }]
]);
patch(r4+'r2_R_sun.cpp',[
  [/#include "stdafx.h"/,s=>s+'\nnamespace GammaAtlasR4 {bool sunRegion(unsigned);}'],
  [/[\s\S]+/,s=>{
    const re=/if \(vol>largest_sector_vol\)/g;
    if(s.match(re)?.length!==3)throw Error('Missing sun sector loops');
    return s.replace(re,'if (vol>largest_sector_vol && GammaAtlasR4::sunRegion(s))');
  }]
]);
// The PS and GS fallback checks already opened the selected shader. Use
// that same reader for compilation so the existing r_close balances it.
patch('../Layers/xrRenderDX10/dx10ResourceManager_Resources.cpp',[
  [/R_ASSERT\s*\(decl && vb\);/,s=>r4Only('    if(HW.pDevice)')+s],
  [/SGeometry& G\s*=\s*\*\(v_geoms\[it\]\);/,s=>s+r4Only('        if(!vb)break;')],
  [/void\s+CResourceManager::DeleteGeom\s*\(const SGeometry\* Geom\)\s*\{/,s=>
    r4Only('namespace GammaRaster { void forget(const SGeometry*); }')+s+r4Only('    if(!HW.pDevice)GammaRaster::forget(Geom);')],
  [/#include "stdafx.h"/,s=>s+r4Only('namespace GammaLevelResidency {bool deferFile(const char*);}')],
  [/#include "\.\.\/xrRender\/ShaderResourceTraits\.h"/,s=>s+'\n#include "../xrRender/GammaShaderFamily.h"'],
  ...['vs','ps'].flatMap(ext=>[
    [new RegExp('getShaderPath\\(\\),\\/\\*_name\\*\\/shName,"\\.'+ext+'"\\);\\s*FS\\.update_path\\s*\\(cname,\\s*"\\$game_shaders\\$", cname\\);'),
      s=>s+'\n\t\tGammaShaderFamily::locate(cname,shName,".'+ext+'");'],
    [new RegExp('HRESULT\\s*const _hr\\s*= ::Render->shader_compile\\s*\\([^;]*_'+ext+'\\s*\\);'),
      s=>s.replace(/HRESULT\s*const/,'HRESULT')+
        '\n\t\tif(GammaShaderFamily::survey(_hr,name,".'+ext+'",cname)){\n\t\t\tIReader* stub=FS.r_open(cname);\n'+
        '\t\t\t_hr=::Render->shader_compile("stub_default",(DWORD const*)stub->pointer(),stub->length(),"main",c_target,Flags,(void*&)_'+ext+');\n'+
        '\t\t\tFS.r_close(stub);\n\t\t}']
  ]),
  [/if \(Device.b_is_Ready && !bDeferredLoad\) T->Load\(\);/,()=> 'if(Device.b_is_Ready&&!bDeferredLoad'+r4Only(
      '            &&!GammaLevelResidency::deferFile(Name)&&HW.pDevice')+'        )T->Load();'],
  [/[\s\S]+/,source=>{
    const open=/IReader\*\s+R\s*=\s*FS\.r_open\(cname\);[^{}]*if \(!R\)\s*\{[^{}]*R\s*=\s*FS\.r_open\(cname\);\s*\}\s*IReader\* file\s*=\s*FS\.r_open\(cname\);/g;
    const sites=source.match(open);
    if(sites?.length!==2||!sites[0].includes('stub_default.ps')||!sites[1].includes('stub_default.gs'))
      throw Error('Expected both PS and GS source readers');
    return source.replace(open,block=>block.slice(0,block.lastIndexOf('}')+1).replace(/\bR\b/g,'file'));
  }]
]);
// The decoder stores packed RGB24 until To() expands it to RGBA8.
// CPU reads use the source layout. D3D row/slice strides and the residency
// estimate must all use the expanded layout, including mip and cube offsets.
patch('../Layers/xrRenderDX10/XRayDDSLoader.h',[
  [/inline size_t GetSizeInMemory\(\) const/,s=>
    'BearTexturePixelFormat UploadFormat() const {return m_px==TPF_R8G8B8?TPF_R8G8B8A8:m_px;}\n'+
    '    size_t UploadBytes() const {return GetSizeInMemory(m_w,m_h,m_mips,UploadFormat())*m_depth;}\n    '+s]
]);
patch('../Layers/xrRenderDX10/XRayDDSLoader.cpp',[
  [/GetSizeWidth\(mip_w, m_px\)/,()=> 'GetSizeWidth(mip_w, UploadFormat())'],
  [/GetSizeDepth\(mip_w, mip_h, m_px\)/,()=> 'GetSizeDepth(mip_w, mip_h, UploadFormat())']
]);
patch('../Layers/xrRenderDX10/dx10Texture.cpp',[
  // TW_Save is an uncalled debug dump. Keep XRayDDSLoader as the sole
  // loader, so a build define cannot reintroduce the obsolete D3DX11 path.
  [/void\s+TW_Save\s*\(ID3DTexture2D\* T,[\s\S]*?D3DX11SaveTextureToFile[^}]+\}/,()=> ''],
  [/\/\/\s*Moved here just to avoid warning\s*D3DX11_IMAGE_INFO\s+IMG;\s*ZeroMemory\(&IMG, sizeof\(IMG\)\);/,()=> ''],
  [/ID3DBaseTexture\*\s+CRender::texture_load[\s\S]+/,s=>{
    const branches=/#ifdef OLD_LOADER_DDS[\s\S]*?#else\s*([\s\S]*?)#endif/g;
    if(s.match(branches)?.length!==3)throw Error('DDS loader layout changed');
    return s.replace(branches,'$1').replaceAll('TextureLoader.GetSizeInMemory()','TextureLoader.UploadBytes()').replace(/#ifndef OLD_LOADER_DDS\s*FS\.r_close\(S\);\s*goto _DDS;\s*#endif\s*goto\s+_DDS_2D;/g,'FS.r_close(S);\n            goto _DDS;');
  }],
  [/if \(FS.exist\(fn,"\$level\$",\s*fname,\s*".dds"\)\)/,s=>
    'if(strstr(Core.Params,"-gamma_atlas")&&(!strcmp(fname,"terrain\\\\terrain_jupiter")||!strcmp(fname,"terrain\\\\terrain_pripyat"))){string_path scoped;xr_sprintf(scoped,sizeof(scoped),"%s\\\\%s",fname+16,fname);if(FS.exist(fn,"$game_levels$",scoped,".dds"))goto _DDS;}\n    if((strstr(fname,"\\\\level_lods")||!strncmp(fname,"jupiter\\\\lmap#",13)||!strncmp(fname,"pripyat\\\\lmap#",13)||!strncmp(fname,"labx8\\\\lmap#",11)||!strncmp(fname,"jupiter_underground\\\\lmap#",25))&&FS.exist(fn,"$game_levels$",fname,".dds"))goto _DDS;\n    '+s]
]);
put(r4+'GammaPortals.inl',readFileSync('engine/GammaPortals.inl'));
put(r4+'GammaBridge.inc',bridgeShaders());
put(r4+'GammaScatterR4.inc',scatterR4Shaders());
for(const name of ['GammaScattering.h','GammaScatterR4.h','GammaScatterR4.inl','GammaWetR4.inl','GammaDetailR4.inl','GammaGradeR4.inl','GammaAoPhaseR4.inl','GammaOcclusionR4.inl','GammaShaftsR4.inl','GammaSsrR4.inl','GammaRainTimingR4.inl','GammaGpuBudget.inl'])
  put(r4+name,readFileSync('engine/'+name));
for(const file of ['GammaAirApi.h','GammaAirRuntime.h','GammaAirHost.inl','GammaAirConfig.cpp','GammaLightsR4.h','GammaLightsR4.inl'])
  put(file,readFileSync('engine/'+file));
put(r4+'GammaVolumeR4.inc',volumeR4Shaders());
put(r4+'GammaWaterR4.inc',waterR4Shaders());
put(r4+'GammaSurfaceR4.inc',surfaceR4Shaders());
put(r4+'GammaCloudsR4.inc',cloudsR4Shaders());
for(const file of ['GammaCloudsR4.h','GammaCloudsR4.cpp','GammaClouds.inl','GammaBudget.h','GammaPostR4.h','GammaPostR4.cpp','GammaPostHostR4.inl','GammaDevice12.inl','GammaLighting12.h','GammaLevel12.h','GammaGeometry12.h','GammaDetail12.h','GammaLightR4.h','GammaLightR4.cpp','GammaFrame12.h','GammaFrame12.inl','GammaLzo.h','GammaMip12.h','GammaMip12.inl','GammaCapture.h','GammaSave12.inl','GammaFrameSource.inl','GammaLevelResidency.inl','GammaTargetsR4.inl','GammaAuxiliaryR4.inl','GammaSkinSource.inl'])
  put(r4+file,readFileSync('engine/'+file));
for(const file of ['GammaAirBindR4.inl','GammaVolumeR4.h','GammaVolumeHostR4.inl','GammaAirApi.h'])
  put(r4+file,readFileSync('engine/'+file));
patchAir(patch,r4);
patch(r4+'r4_rendertarget_phase_scene.cpp',[
  [/#include "stdafx.h"/,s=>s+'\n#include "../../xrEngine/IGame_Level.h"\n#include "GammaDraw.inl"'],
  [/void\s+CRenderTarget::phase_scene_end\s*\(\)\s*\{/,s=>s+'\n    GammaDraw::render(RImplementation.o.albedo_wo?rt_Accumulator->pRT:rt_Color->pRT,rt_Position->pRT,RImplementation.o.dx10_msaa?rt_MSAADepth->pZRT:HW.pBaseZB);']
]);
put('../Layers/xrRenderDX10/GammaShaderVm.inl',readFileSync('engine/GammaShaderVm.inl'));
patch('../Layers/xrRender/Shader.h',[[/u32\s+isWater\s*:\s*1;/,s=>s+'\n\t\tu32 gammaLens : 2; // 3D scopes: 1 back, 2 depth, 3 reticle']]);
patch('../Layers/xrRender/Shader.cpp',[
  [/flags\.isWater\s*= FALSE;/,s=>s+'\n\tflags.gammaLens = 0;'],
  [/if \(flags\.bDistort\s*!= S\.flags\.bDistort\)\s*return FALSE;/,s=>s+'\n\tif (flags.gammaLens != S.flags.gammaLens) return FALSE;']
]);
patch('../Layers/xrRenderDX10/dx10ResourceManager_Scripting.cpp',[
  [/(adopt_dx10sampler\s*\(const adopt_dx10sampler&[^\n]*\n)/,s=>s+'\tadopt_dx10sampler& _clamp() { if (m_pC) m_pC->i_dx10Address(m_SI, D3DTADDRESS_CLAMP); return *this; }\n'],
  [/class_<adopt_dx10sampler>\("_dx10sampler"\)/,s=>s+'\n\t\t\t.def("clamp", &adopt_dx10sampler::_clamp, return_reference_to<1>())'],
  [/adopt_compiler&\s+_o_wmark\s*\(bool\s+E\)/,s=>'adopt_compiler& _lens(u32 type) { C->SH->flags.gammaLens = type; return *this; }\n\t'+s],
  [/\.def\("wmark",\s*&adopt_compiler::_o_wmark\s*,return_reference_to<1>\(\)\)/,s=>s+'\n\t\t\t.def("scopelense", &adopt_compiler::_lens, return_reference_to<1>())'],
  [/void\s+CResourceManager::LS_Unload\s*\(\)/,s=>'#include "GammaShaderVm.inl"\n'+s],
  [/#include\s+"\.\.\/xrRender\/dxRenderDeviceRender\.h"/,s=>s+'\n#include "../xrRender/GammaShaderFamily.h"'],
  [/FS\.file_list_close\s*\(folder\);/,s=>s+`
	if (GammaShaderFamily::profile()) {
		folder = FS.file_list_open("$game_shaders$", "gre_axr\\\\r3\\\\", FS_ListFiles|FS_RootOnly);
		R_ASSERT2(folder, "AXR shader scripts are not mounted");
		for (LPCSTR file : *folder) {
			string_path path, name;
			strconcat(sizeof(path), path, ::Render->getShaderPath(), file);
			if (!GammaShaderFamily::script(file) || FS.exist(path, "$game_shaders$", path)) continue;
			GammaShaderFamily::own(path, file, "");
			xr_strcpy(name, file);
			*strext(name) = 0;
			Script::bfLoadFileIntoNamespace(LSVM, path, name, true);
		}
		FS.file_list_close(folder);
	}`]
]);
patch(r4+'r4_loader.cpp',[
  [/#include "\.\.\/xrRenderDX10\/3DFluid\/dx103DFluidVolume.h"/,s=>s+'\nnamespace GammaLevelResidency {void ensureFluid();}'],
  [/(if\(version == 3\)\s*\{\s*u32 cnt = F->r_u32\(\);)(?=\s*for[^{]*\{\s*dx103DFluidVolume)/,s=>s+'\n            if(cnt)GammaLevelResidency::ensureFluid();'],
  [/void CRender::level_Load\(IReader\* fs\)/,s=>'#include "../xrRender/dxRainRender.h"\n'+s],
  [/R_ASSERT\s*\(!b_loaded\);/,s=>s+'\n    GammaFrame12::beginLevel();\n    if(GammaPlayActive){\n        GammaPlayActive->horizon=GammaPostR4::GammaHorizonOptionsV1;\n        if(GammaPlayActive->simulationOnly)GammaPlayActive->updateSpatial=[](){RImplementation.Calculate();};\n        else GammaPlayActive->drawLevel12=GammaFrame12::prepareLevel(fs)?GammaFrame12::drawLevel12:nullptr;\n    }\n    GammaLevelResidency::begin();\n    if(!HW.pDevice&&!GammaLevelResidency::deferred()){bool ready=Target->GammaEnsureTargets();R_ASSERT(ready);}\n    dxRainRender::startLevel();'],
  [/Shaders\.clear_and_free\s*\(\);/,s=>s+'\n    extern void GammaCollectShaderTemps(); GammaCollectShaderTemps();'],
  [/void CRender::level_Unload\(\)/,s=>'#include "GammaR4Release.inl"\n'+s],
  [/Puddles->Load\(\);/,()=> 'if(Puddles){Puddles->Unload();xr_delete(Puddles);}\n    GammaR4Release::release(*this);'],
  [/Details->Unload\s*\(\);/,s=>'GammaAtlasR4::unloadDetails(*this);\n    if(Details)'+s],
  [/#include "\.\.\/xrRender\/FHierrarhyVisual.h"/,s=>s+'\n#include "GammaPortals.inl"\n#include "GammaCutR4.inl"\n#include "GammaAtlasR4.inl"\n#include "GammaFrameSource.inl"\n#include "GammaSkinSource.inl"\n#include "GammaLevelResidency.inl"'],
  [/LoadSectors\s*\(fs\);/,s=>s+
    '\n    GammaAtlasR4::mount(*this,[this](IReader* second,CStreamReader* geom,CStreamReader* fast,IReader* visuals){'+
    '\n        LoadBuffers(geom,FALSE);LoadSWIs(geom);LoadBuffers(fast,TRUE);LoadVisuals(visuals);LoadSectors(second);\n    });\n    GammaAtlasR4::mountDetails(*this);'],
  [/fs->r\s*\(&P,sizeof\(P\)\);/,s=>s+
    '\n            if(GammaAtlasR4::loading)for(auto& v:P.vertices)v.add(GammaAtlasR4::loading->offset);'],
  [/V->Load\(0,chunk,0\);/,s=>s+'\n        GammaAtlasR4::relocate(V,H.type);'],
  [/Visuals.clear\s*\(\);/,s=>s+'\n    if(GammaPlayActive){GammaPlayActive->drawLevel12=nullptr;GammaPlayActive->updateSpatial=nullptr;GammaPlayActive->horizon=nullptr;}\n    GammaLevelResidency::reset();\n    GammaFrame12::endLevel();\n    GammaFrame12::releaseCover();\n    GammaAtlasR4::release();'],
  [/xr_strcpy\s*\(n_tlist,delim\+1\);/,s=>s+
    '\n            if(!strncmp(n_tlist,"terrain\\\\terrain_zaton,",22) && (GammaLand::shading(g_pGameLevel->ObjectSpace.GetStaticModel(),0)||GammaPass::road(g_pGameLevel->ObjectSpace.GetStaticModel()))) GammaCutR4::shaders.push_back(i);'],
  [/\/\/ Components\s*Wallmarks/,s=>'GammaCutR4::scan(fs);\n    '+s],
  [/V = Models->Instance_Create\s*\(H.type\);/,()=> 'V = std::binary_search(GammaCutR4::fixed.begin(),GammaCutR4::fixed.end(),index) ? (GammaAtlasR4::editingVolumes() ? static_cast<dxRender_Visual*>(xr_new<GammaAtlasR4::Paged<GammaCutR4::Fixed>>()) : xr_new<GammaCutR4::Fixed>()) : GammaAtlasR4::create(*this,H.type);'],
  [/LoadVisuals\s*\(chunk\);/,s=>s+'\n        GammaCutR4::fixed.clear();'],
  [/dx10BufferUtils::CreateVertexBuffer/,s=>'GammaAtlasR4::geometryBlock(!!_alternative,true,fs->tell(),vCount*vSize,vSize,pData);\n            GammaAtlasR4::vertices(!!_alternative,i,pData,vCount,vSize,dcl);\n            GammaCutR4::vertices(!!_alternative,i,pData,vCount,vSize);\n            '+s],
  [/dx10BufferUtils::CreateIndexBuffer/,s=>'GammaAtlasR4::geometryBlock(!!_alternative,false,fs->tell(),iCount*2,2,pData);\n            if(GammaAtlasR4::editingVolumes())GammaAtlasR4::cutVolumes(!!_alternative,i,(u16*)pData,iCount);else GammaCutR4::indices(!!_alternative,i,(u16*)pData,iCount);\n            '+s],
  [/FS.r_close\s*\(geom\);\s*\}\s*\/\/ Visuals/,s=>s+'\n        GammaCutR4::finish();'],
  [/void CRender::LoadSectors\(IReader\* fs\)\s*\{/,s=>s+
    '\n    auto* gammaBase=g_pGameLevel->ObjectSpace.GetStaticModel();'+
    '\n    const bool gammaRoom=GammaSpatial::room(gammaBase)!=nullptr;'],
  [/xr_new<CSector>\s*\(\)/,s=>'gammaRoom ? xr_new<GammaPortals::Sector>() : '+s],
  [/Shaders\[i\]\s*=\s*dxRenderDeviceRender::Instance\(\)\.Resources->Create\(n_sh,n_tlist\);/,s=>
    'if(GammaLevelResidency::deferred())GammaLevelResidency::record(i,n_sh,n_tlist);\n            else '+s],
  [/Details\s*=\s*xr_new<CDetailManager>\s*\(\);[\s\S]+?(?=\s*\/\/ Sectors)/,s=>{
    const titles=/g_pGamePersistent->SetLoadStageTitle\("[^"]+"\);\s*g_pGamePersistent->LoadTitle\s*\(\);/g;
    if(s.match(titles)?.length!==3)throw Error('Unexpected visual load stages');
    return 'Details=nullptr;\n    auto buildVisuals=[this](IReader* fs,bool late){\n        IReader* chunk=nullptr;\n        '+
      s.replace(titles,line=>'if(!late){'+line+'}')+
      '\n        if(late){\n            for(auto* sector:Sectors)static_cast<GammaLevelResidency::Sector*>(sector)->attach(*this);\n            Load3DFluid();\n        }\n    };\n'+
      '    if(GammaLevelResidency::deferred())GammaLevelResidency::build=buildVisuals;\n    else buildVisuals(fs,false);';
  }],
  [/CSector\*\s+__S\s*=[^\n]+;\s*__S->load\s*\(\*P\);\s*Sectors.push_back\s*\(__S\);/,s=>
    'if(GammaLevelResidency::deferred()){\n            auto* node=xr_new<GammaLevelResidency::Sector>();\n            node->topology(*this,*P);\n            Sectors.push_back(node);\n        }else{\n            '+s+'\n        }'],
  [/\/\/ 3D Fluid\s*Load3DFluid\s*\(\);/,s=>'if(GammaLevelResidency::deferred())GammaLevelResidency::report(*this,GammaPlayActive->simulationOnly?"simulation":"native");\n    else '+s],
  [/const bool use_cache = /,s=>s+'!gammaRoom && !GammaAtlasR4::loading && '],
  [/if \(do_rebuild\)\s*\{\s*if \(CL.getTS\(\) < 2\)/,s=>
    'if(gammaRoom) GammaPortals::install(*this, CL, gammaBase);\n\t\t'+s],
  [/void CRender::level_Unload\(\)\s*\{/,s=>s+'\n    GammaCutR4::fragments.clear();GammaCutR4::stairRim.clear();GammaCutR4::gateRim.clear();\n    extern void GammaReleaseBridge(); GammaReleaseBridge();']
]);
patch(r4+'r2_sector_detect.cpp',[
  [/#include "r4.h"/,s=>s+'\n#include "../../xrCDB/GammaSpatial.h"'],
  [/IRender_Sector\* CRender::detectSector\(const Fvector& P\)\s*\{/,s=>s+
    '\n    if(g_pGameLevel){'+
    '\n        auto* room=GammaSpatial::room(g_pGameLevel->ObjectSpace.GetStaticModel());'+
    '\n        if(room && room->inside>=0 && room->contains(P))return getSector(room->inside);'+
    '\n    }'],
  [/CDB::TRI\*\s*pTri\s*= g_pGameLevel->ObjectSpace.GetStaticTris\(\)\+ID;/,()=>
    'auto face=GammaSpatial::resolve(g_pGameLevel->ObjectSpace.GetStaticModel(),ID);\n'+
    '        if(!face.model)return nullptr;\n        auto* pTri=face.triangle();'],
  [/return getSector\(pTri->sector\);/,s=>
    'auto* room=GammaSpatial::room(g_pGameLevel->ObjectSpace.GetStaticModel());'+
    '\n        if(room && int(pTri->sector)==room->inside && !room->contains(P))return getSector(room->outside);\n        '+s]
]);
patch(r4+'r4_rendertarget_accum_spot.cpp',[
  [/#include "stdafx.h"/,s=>s+'\nnamespace GammaAtlasR4 {bool sheltered();}'],
  [/if \(!L->flags\.bVolumetric\) return;/,s=>s+
    '\n    // The near field of an eye-mounted lamp is already integrated in combine.'+
    '\n    // Cube-face slices intersect the near plane when the eye is at the emitter.'+
    '\n    float gammaVolumeWeight=1.f;'+
    '\n    if(L->flags.type==IRender_Light::OMNIPART && GammaAtlasR4::sheltered() && strstr(Core.Params,"-gamma_scatter")){'+
    '\n        const float u=clampr((L->position.distance_to(Device.vCameraPosition)-.35f)/.85f,0.f,1.f);'+
    '\n        if(u<=0.f)return;'+
    '\n        gammaVolumeWeight=u*u*(3.f-2.f*u);'+
    '\n    }'],
  [/L_clr\.mul\(L->m_volumetric_distance\);/,s=>s+'\n    L_clr.mul(gammaVolumeWeight);'],
  [/fQuality\s*=\s*L->m_volumetric_quality;/,s=>s+
    '\n        // A shadowed point contributes six additive cones. Limit the slice count'+
    '\n        // for overlapping indoor cones before native energy normalization.'+
    '\n        if(L->flags.type==IRender_Light::OMNIPART && GammaAtlasR4::sheltered()){'+
    '\n            const float scale=1080.f / float(_max(1u,Device.dwHeight));'+
    '\n            fQuality=_min(fQuality,clampr(.26f*scale,.16f,.32f));'+
    '\n        }']
]);
patch(r4+'r4_R_render.cpp',[
  [/Target->accum_direct_blend\s*\(\);/,s=>s+'\n        if(GammaRainTiming::inspectAo)GammaRainTiming::sampleSun(Target->rt_Accumulator->pSurface,sun_color.g);'],
  [/#include "\.\.\/\.\.\/xrEngine\/x_ray\.h"/,s=>s+'\n#include "GammaRainTimingR4.inl"'],
  [/\brender_rain\(\);/,s=>String.raw`const bool measure=GammaRainTiming::enabled && currentViewPort==MAIN_VIEWPORT && ps_gamma_wet_shape.x>=.5f;
        if(measure)GammaRainTiming::begin();
        ${s}
        if(measure)GammaRainTiming::finish();
        if(GammaRainTiming::inspectRain && currentViewPort==MAIN_VIEWPORT)GammaRainTiming::sampleRain(Target->rt_Accumulator->pSurface);
        if(GammaRainTiming::inspectGloss && currentViewPort==MAIN_VIEWPORT)GammaRainTiming::sampleGloss(Target->rt_Color->pSurface);
        if(GammaRainTiming::inspectPools && currentViewPort==MAIN_VIEWPORT)GammaRainTiming::samplePools(Target->rt_Color->pSurface,Target->rt_Position->pSurface);`],
  [/\/\/ Sync point\s*Device\.Statistic->RenderDUMP_Wait_S\.Begin\s*\(\);\s*if \(currentViewPort == MAIN_VIEWPORT\)\s*\{/,s=>s+'\n        GammaLevelResidency::ensureEvents(*this);'],
  [/void CRender::render_menu\s*\(\)\s*\{/,s=>s+'\n    if(!Target->GammaEnsureTargets())return;'],
  [/void CRender::RenderToTarget\(RRT target\)\s*\{/,s=>s+'\n    if(!Target->GammaEnsureTargets())return;'],
  [/void CRender::AfterWorldRender\(\)\s*\{/,s=>s+'\n    if((currentViewPort==SECONDARY_WEAPON_SCOPE||debugSecondVP)&&!Target->GammaEnsureTargets())return;'],
  // The inventory preview can be requested before the first world pass.
  [/void CRender::Render3DStatic\(\)\s*\{/,s=>s+'\n    if(!GammaLevelResidency::ensureTargets(*Target))return;'],
  [/Debug\.fatal\(DEBUG_INFO, "None or wrong Target specified: %i", target\);\s*break;/,s=>s.replace('break;','return;')],
  [/HW\.pContext->CopyResource\(Target->rt_secondVP->pSurface, res\);/,s=>s+'\n        res->Release();'],
  [/HW\.pContext->CopySubresourceRegion\(res2, 0, 0, 0, 0, res, 0, &sourceRegion\);/,s=>s+'\n        res2->Release();'],
  [/HW\.m_pSwapChain->GetBuffer\(0, __uuidof\(ID3D11Texture2D\), \(LPVOID\*\)&pBuffer\);/,()=> 'extern HRESULT GammaBackBuffer(ID3D11Texture2D**);\n    if(FAILED(GammaBackBuffer(&pBuffer)))return;'],
  [/\/\/ Configure\s*\n\s*RImplementation\.o\.distortion/,s=>'if(GammaFrame12::renderWorld()){g_r=0;return;}\n    if(!GammaLevelResidency::ensureTargets(*Target)||!GammaLevelResidency::ensure(*this)){g_r=0;return;}\n    '+s],
  [/#include "stdafx.h"/,s=>s+'\nnamespace GammaFrame12 {bool renderWorld();}\nclass CRender; class CRenderTarget; namespace GammaLevelResidency {void ensureEvents(CRender&);bool ensure(CRender&);bool ensureTargets(CRenderTarget&);}'],
  [/#include "..\/..\/xrEngine\/customhud.h"/,s=>s+'\n#include "GammaPostR4.h"'],
  [/void\s+CRender::Render\s*\(\s*\)[\s\S]+/,s=>{
    let count=0;
    const next=s.replace(/r_dsgraph_render_hud\s*\(\);/g,match=>{
      count++;
      return match+'\n        if(currentViewPort==MAIN_VIEWPORT&&!o.dx10_msaa)GammaPostR4::markWeapon(HW.pContext,HW.pBaseZB,Device.dwFrame);';
    });
    if(count!==2)throw Error('Expected two R4 weapon paths');
    return next;
  }],
  [/#include "stdafx.h"/,s=>s+'\nnamespace GammaPortals {void observe(CRender&);}\nnamespace GammaAtlasR4 {void visible(CRender&);bool sheltered();}'],
  [/if\s*\(o\.sunstatic\)\s*bSUN\s*=\s*FALSE;/,s=>s+'\n    const bool gammaBelow=GammaAtlasR4::sheltered();\n    if(gammaBelow)bSUN=FALSE;'],
  [/if \(ps_r2_ls_flags\.test\(R3FLAG_DYN_WET_SURF\) && !bWinterMode\)/,s=>s.replace('if (','if (!gammaBelow && ')],
  [/\/\/ Traverse frustums/,s=>'if(phase==PHASE_NORMAL)GammaAtlasR4::visible(*this);\n        '+s],
  [/CPortalTraverser::VQ_FADE\s*\);/,s=>s+'\n        if(phase==PHASE_NORMAL)GammaPortals::observe(*this);']
]);
const spatialHeader=[/#include "xrCDB\.h"/,s=>s+'\n#include "GammaSpatial.h"'];
patch('../xrCDB/xr_area.cpp',[
  [/#include "xr_area.h"/,s=>s+'\n#include "GammaAtlas.h"'],
  [/m_BoundingVolume.set\s*\(H.aabb\);/,s=>s+'\n    GammaAtlas::load(&Static,m_BoundingVolume,build_callback);'],
  [/const bool bUseCache =/,s=>'GammaSpatial::prepare(&Static);\n\t'+s+' !strstr(Core.Params,"-gamma_land") && !strstr(Core.Params,"-gamma_yanov") &&']
]);
patch('../xrCDB/xrCDB.cpp',[
  [/#include "xrCDB\.h"/,s=>s+'\n#include "GammaSpatial.inl"'],
  [/\/\/ Release data pointers/,s=>'GammaSpatial::replaceTerrain(this,verts,verts_count,tris,tris_count);\n    '+s],
  [/MODEL::~MODEL\(\)\s*\{/,s=>s+'\n    GammaSpatial::release(this);'],
  [/syncronize\(\);\s*\/\/ maybe model still in building/,s=>s+'\n    GammaPages::detach(this,tree,verts,tris);'],
  [/status = S_READY;\s*\}/,()=> 'status = S_READY;\n    GammaPages::adopt(this,tree,verts,tris);\n    GammaSpatial::attach(this);\n}'],
  [/tree->Load\(rstream\);\s*status = S_READY;/,s=>s+'\n    GammaSpatial::attach(this);']
]);
patchPhysics((name,edits)=>patch(name,name.endsWith('/ParticleEffectDef.cpp')?[...edits,...particleDefinition]:name.endsWith('/PHMovementControl.cpp')?[...edits,...motionHooks]:
  name.endsWith('/HudItem.cpp')?[...edits,...hudEvents,
    // Anomaly backpacks are worn without a hands model.
    [/pSettings->r_u32\s*\(section,"animation_slot"\)/,()=>'READ_IF_EXISTS(pSettings, r_u32, section, "animation_slot", 0)']]:edits));
for(const name of jobNames.keys())if(!namedFiles.has(name))patch(name,[]);
for(const [query,args] of [['ray','r_start,r_dir,r_range'],['box','b_center,b_dim'],['frustum','F']]){
  patch('../xrCDB/xrCDB_'+query+'.cpp',[spatialHeader,
    [/\}\s*$/,()=> '    GammaSpatial::'+query+'(*this,m_def,'+query+'_mode,'+args+');\n}\n']
  ]);
}
put('gamma-ray.ico',readFileSync('branding/gamma-ray.ico'));
put('GammaSplash.inl',readFileSync('engine/GammaSplash.inl'));
put('gamma-splash.png',readFileSync('branding/splash.png'));
// Optional x64 SDKs for the Horizon translation unit only. AXR links the DLL CRT.
const vendor='$(ProjectDir)../../../vendor';
const temporal=[],includes=[],runtime=[];
if(existsSync('.build/vendor/DLSS/include/nvsdk_ngx.h')&&existsSync('.build/vendor/DLSS/lib/Windows_x86_64/x64/nvsdk_ngx_d.lib')&&existsSync('.build/vendor/DLSS/lib/Windows_x86_64/rel/nvngx_dlss.dll')){
  temporal.push('GAMMA_DLSS_SDK');
  includes.push('DLSS/include');
  runtime.push('DLSS/lib/Windows_x86_64/rel/nvngx_dlss.dll');
}
if(existsSync('.build/vendor/FSR/upscalers/include/ffx_upscale.h')&&existsSync('.build/vendor/FSR/signedbin/amd_fidelityfx_upscaler_dx12.dll')&&existsSync('.build/vendor/FSR/signedbin/amd_fidelityfx_loader_dx12.dll')){
  temporal.push('GAMMA_FSR_SDK');
  includes.push('FSR');
  runtime.push('FSR/signedbin/amd_fidelityfx_loader_dx12.dll','FSR/signedbin/amd_fidelityfx_upscaler_dx12.dll');
}
if(existsSync('.build/vendor/XeSS/bin/libxess.dll')){
  runtime.push('XeSS/bin/libxess.dll');
  includes.push('XeSS/inc');
}
const x64='Condition="\'$(Configuration)|$(Platform)\'==\'Release|x64\'"';
const srCompile='<PreprocessorDefinitions '+x64+'>'+temporal.join(';')+';%(PreprocessorDefinitions)</PreprocessorDefinitions>'+
  '<AdditionalIncludeDirectories '+x64+'>'+includes.map(s=>vendor+'/'+s).join(';')+';%(AdditionalIncludeDirectories)</AdditionalIncludeDirectories>';
const srLink=temporal.includes('GAMMA_DLSS_SDK')?'<ItemDefinitionGroup '+x64+'><Link><AdditionalDependencies>'+vendor+
  '/DLSS/lib/Windows_x86_64/x64/nvsdk_ngx_d.lib;advapi32.lib;%(AdditionalDependencies)</AdditionalDependencies></Link></ItemDefinitionGroup>':'';
const srCopy=runtime.length?'<Target Name="GammaTemporal" AfterTargets="Build" '+x64+'><Copy SourceFiles="'+runtime.map(s=>vendor+'/'+s).join(';')+
  '" DestinationFolder="$(OutDir)" SkipUnchangedFiles="true" /></Target>':'';
patch('xrEngine.vcxproj',[
  [/<\/Project>\s*$/,s=>srLink+srCopy+'\n'+s],
  [/<ClCompile Include="IGame_Level\.cpp" \/>/,s=>s+'\n    <ClCompile Include="GammaAirConfig.cpp"><PrecompiledHeader>NotUsing</PrecompiledHeader><ExceptionHandling>Sync</ExceptionHandling></ClCompile>'],
  [/<Image Include="advanced_xray_splash\.bmp" \/>/,()=>'<ClInclude Include="GammaSplash.inl" />'],
  [/<Image Include="advanced_xray_splash\.png" \/>/,()=>'<Image Include="gamma-splash.png" />'],
  [/<ClCompile Include="device\.cpp" \/>/,s=>s+['GammaDiagnostics','GammaHorizon'].map(name=>
    '\n    <ClCompile Include="'+name+'.cpp"><PrecompiledHeader>NotUsing</PrecompiledHeader>'+
    (name==='GammaHorizon'?'<ExceptionHandling>Sync</ExceptionHandling>'+srCompile:'')+'</ClCompile>').join('')],
  [/<Image Include="stalker_cs\.ico" \/>/,()=>'<Image Include="gamma-ray.ico" />']
]);
patch('resource.rc',[
  [/IDB_BITMAP1\s+BITMAP\s+"advanced_xray_splash\.bmp"/,()=>''],
  [/IDB_PNG1 PNG "advanced_xray_splash\.png"/,()=>'IDB_PNG1 PNG "gamma-splash.png"'],
  [/ICON\s+"stalker_cs\.ico"/,()=> 'ICON "gamma-ray.ico"'],
  [/"FileDescription", "Advanced X-Ray"/,()=>'"FileDescription", "Gamma-Ray"'],
  [/"ProductName", "S\.T\.A\.L\.K\.E\.R\.: Advanced X-Ray"/,()=>'"ProductName", "Gamma-Ray (Advanced X-Ray)"'],
  [/"OriginalFilename", "xrEngine.exe"/,()=>'"OriginalFilename", "AdvancedXRay.exe"']
]);
patch('x_ray.cpp',[
  // GRE can boot a menu without executing g_language. Save while xrGame's
  // string table and pSettings are alive, before tearing down the session.
  [/Device\.Run\s*\(\s*\);\s*\/\/ Destroy APP/,s=>s.replace('// Destroy APP',
    'if (GammaPlayActive && !g_bBenchmark && !g_SASH.IsRunning()) Console->Execute("cfg_save");\n\n\t// Destroy APP')],
  [/Console->Execute\s*\("cfg_save"\);\s*Console->Destroy/,s=>'if (!GammaPlayActive) '+s],
  // GRE already owns the presentation queue and Canvas UI. Publish the
  // loader stages at the fiber boundary, without entering the legacy GPU pass.
  [/void CApplication::LoadBegin\s*\(\)\s*\{[\s\S]*?load_stage\s*=\s*0;/,s=>s+
    '\n        if(auto* host=GammaPlayActive){++host->loadCycle;host->loading=1;host->loadStage=host->loadTotal=host->loadDraws=0;}'],
  [/void CApplication::LoadEnd\s*\(\)\s*\{[\s\S]*?g_appLoaded\s*=\s*TRUE;/,s=>s+
    '\n        if(auto* host=GammaPlayActive)host->loading=0;'],
  [/void CApplication::LoadDraw\s*\(\)\s*\{[\s\S]*?Device\.dwFrame\s*\+=\s*1;/,s=>s+
    '\n    if(auto* host=GammaPlayActive){host->loadStage=load_stage;host->loadTotal=max_load_stage;++host->loadDraws;return;}'],
  [/void CApplication::load_draw_internal\s*\(\)\s*\{/,s=>s+'\n    if(GammaPlayActive)return;'],
  [/#include "stdafx.h"/,s=>s+'\n#include "GammaPlay.h"'],
  [/int APIENTRY WinMain\(/,s=>'#include "GammaPlayEngine.inl"\n'+s],
  [/g_pGameLevel->net_Stop\s*\(\);/,s=>'extern void GammaCloseNavigation(IGame_Level*);\n'+
    '            GammaCloseNavigation(g_pGameLevel);\n            '+s],
  [/else if \(E==eDisconnect\)\s*\{/,s=>s+'\n        const bool gammaHadLevel=g_pGameLevel!=nullptr;'],
  [/if\(\s*\(FALSE == Engine\.Event\.Peek\("KERNEL:quit"\)\)/,s=>s.replace("if(","if(!GammaPlayActive && ")],
  [/g_pGamePersistent->Disconnect\(\);/,s=>s+
    '\n        if(gammaHadLevel){'+
    '\n            const bool gammaAudit=strstr(Core.Params,"-gamma_cycles ")&&strstr(Core.Params,"-gamma_smoke");'+
    '\n            Engine.Sheduler.finishLevel(gammaAudit);'+
    '\n            g_SpatialSpace->releaseCachedItems(gammaAudit?"scene":nullptr);'+
    '\n            g_SpatialSpacePhysic->releaseCachedItems(gammaAudit?"physics":nullptr);'+
    '\n            if(strstr(Core.Params,"-gamma_yanov")){\n'+
    '                extern XRCORE_API void GammaLogDisconnect(bool);\n'+
    '                GammaLogDisconnect(gammaAudit);\n            }'+
    '\n        }'],
  [/#define STALKER_PRESENCE_MUTEX "Local\\\\STALKER-COP"/,()=>
    'const char* STALKER_PRESENCE_MUTEX = strstr(lpCmdLine,"-gamma_yanov") ? "Local\\\\GammaRay-Yanov" : "Local\\\\STALKER-COP";'],
  [/HWND CreateSplashWindow\(HINSTANCE hInst\)[\s\S]*?void SetSplashImage\([^)]*\)[\s\S]*?\n\}/,
    ()=>'#include "GammaSplash.inl"\n#include "GammaNature.inl"'],
  [/Core\._initialize\s*\("xray",NULL, TRUE, fsgame\[0\] \? fsgame : NULL\);/,s=>s+
    '\n    if(GammaPlayActive)xr_strcpy(Core.Params,sizeof(Core.Params),lpCmdLine);\n    if(strstr(lpCmdLine,"-gamma_nature")){int code=GammaNature();Core._destroy();return code;}'],
  [/logoWindow = ShowSplash\(hInstance, nCmdShow\);\s*SendMessage\(logoWindow, WM_DESTROY, 0, 0\);/,s=>
    'if (!GammaPlayActive && !strstr(lpCmdLine, "-gamma_smoke")) {\n        bool usedFile = false;\n        logoWindow = GammaShowSplash(hInstance, true, false, usedFile);\n    }'],
  [/ShowWindow\( Device.m_hWnd , SW_SHOWNORMAL \);/,s=>'if (!GammaPlayActive && !strstr(Core.Params, "-gamma_smoke")) '+s],
  [/g_discord\.Initialize\(\);/,s=>'if (!GammaPlayActive && !strstr(Core.Params, "-gamma_smoke")) '+s],
  [/PostQuitMessage\s*\(0\);/,s=>'if(GammaPlayActive)GammaPlayActive->exiting=1;else '+s],
  [/int APIENTRY WinMain\([^)]*\)\s*\{/,s=>s+'\n    extern int GammaProbe();\n'+
    '    extern int GammaHorizonRun(bool,bool=true,bool=false,bool=false);\n'+
    '    if (strncmp(lpCmdLine,"-gamma_horizon_film ",20)==0) return GammaHorizonRun(true,true,false,true);\n'+
    '    if (strcmp(lpCmdLine, "-gamma_horizon_weather") == 0 || strncmp(lpCmdLine,"-gamma_horizon_weather ",23)==0) return GammaHorizonRun(true,true,true);\n'+
    '    if (strcmp(lpCmdLine, "-gamma_horizon_bare") == 0 || strncmp(lpCmdLine,"-gamma_horizon_bare ",20)==0) return GammaHorizonRun(false,false);\n'+
    '    if (strcmp(lpCmdLine, "-gamma_horizon") == 0 || strncmp(lpCmdLine,"-gamma_horizon ",15)==0) return GammaHorizonRun(false);\n'+
    '    if (strcmp(lpCmdLine, "-gamma_horizon_probe") == 0 || strncmp(lpCmdLine,"-gamma_horizon_probe ",21)==0) return GammaHorizonRun(true);\n'+
    '    if (strcmp(lpCmdLine, "-gamma_splash_file") == 0) return GammaSplashProbe(hInstance, false);\n'+
    '    if (strcmp(lpCmdLine, "-gamma_splash_embedded") == 0) return GammaSplashProbe(hInstance, true);\n'+
    '    if (strcmp(lpCmdLine, "-gamma_probe") == 0) return GammaProbe();']
]);
patch('../Layers/xrRender/xr_effgamma.cpp',[
  [/CHK_DX \(HW\.m_pSwapChain->GetContainingOutput/,s=>'if(!HW.m_pSwapChain)return;\n        '+s]
]);
patch('../Layers/xrRender/HW.h',[
  [/void\s+UpdateViews\(\);/,s=>s+'\n    void GammaCreateViews();']
]);
patch('../Layers/xrRenderDX10/dx10R_Backend_Runtime.h',[
  [/if \(dsFlags != 0\)(?=\s*HW.pContext->ClearDepthStencilView)/,()=> 'if (dsFlags != 0 && RCache.get_ZB())']
]);
patch('../Layers/xrRenderDX10/dx10HW.cpp',[
  [/void CHW::CreateD3D\(\)\s*\{/,s=>s+'\n    if(GammaPlayActive&&GammaPlayActive->simulationOnly){m_pAdapter=nullptr;m_bUsePerfhud=false;return;}'],
  [/DXGI_ADAPTER_DESC Desc;\s*R_CHK\( m_pAdapter->GetDesc\(&Desc\) \);[^;]*Desc\.Description\);/,s=>
    'DXGI_ADAPTER_DESC Desc={};\n    if(m_pAdapter){\n        '+s.slice(s.indexOf('R_CHK'))+'\n    }'],
  // Retain the virtual camera aspect for gameplay even without a monitor.
  [/void CHW::selectResolution\([^)]*\)\s*\{/,s=>s+'\n    if(GammaPlayActive&&GammaPlayActive->simulationOnly){\n'+
    '        const bool configured=psCurrentVidMode[0]&&psCurrentVidMode[1];\n'+
    '        dwWidth=configured?psCurrentVidMode[0]:1280;dwHeight=configured?psCurrentVidMode[1]:720;return;\n    }'],
  [/void fill_vid_mode_list\(CHW\* _hw\)\s*\{\s*if\(vid_mode_token != NULL\)/,s=>s.replace('if(vid_mode_token != NULL)','if(!_hw->m_pAdapter||vid_mode_token != NULL)')],
  [/void free_vid_mode_list\(\)\s*\{\s*for\( int i=0; vid_mode_token/,s=>s.replace('for( int','if(!vid_mode_token)return;\n    for( int')],

  [/void CHW::UpdateViews\(\)\s*\{[\s\S]*?viewPortsRTZB\.insert\(std::make_pair\(SECONDARY_WEAPON_SCOPE, HWViewPortRTZB\(\)\)\);/,s=>
    s.replace('HRESULT R;','')+
    '\n    storedVP=MAIN_VIEWPORT;\n    pBaseRT=nullptr; pBaseZB=nullptr;\n'+
    '    if(GammaPlayActive&&!pDevice)return;\n'+
    '    GammaCreateViews();\n}\n\nvoid CHW::GammaCreateViews(){\n'+
    '    DXGI_SWAP_CHAIN_DESC &sd=m_ChainDesc;\n    HRESULT R;\n    storedVP=MAIN_VIEWPORT;'],
  // GRE draws its own UI. Legacy scripts still use the ImGui context, but
  // the embedded game has no reason to allocate a second UI renderer.
  [/ImGui_ImplDX11_Init\(pDevice, pContext\);/,s=>'if(!GammaPlayActive)'+s+'\n    else Msg("* GRE UI: renderer backend=%s",io.BackendRendererUserData?"unexpected":"none");'],
  [/ImGui_ImplDX11_Shutdown\(\);/,s=>'if(!GammaPlayActive)'+s+'\n    else Msg("* GRE UI: shutdown backend=%s",ImGui::GetIO().BackendRendererUserData?"unexpected":"none");'],
  ...['InvalidateDeviceObjects','CreateDeviceObjects'].map(name=>[
    new RegExp('ImGui_ImplDX11_'+name+'\\(\\);'),s=>'if(!GammaPlayActive)'+s]),

  [/#include "..\/xrRender\/HW.h"/,s=>s+'\n#include "../../xrEngine/GammaDeviceR4.inl"'],
  [/R =  D3D11CreateDeviceAndSwapChain\([^;]+;[\s\S]*?R_CHK\(R\);/,s=>
    'if(GammaPlayActive&&GammaPlayActive->simulationOnly){\n'+
    '        FeatureLevel={};pDevice=nullptr;pContext=nullptr;m_pSwapChain=nullptr;sd.Windowed=TRUE;\n'+
    '        Msg("* GRE raster: simulation only adapter=%u device11=%u context11=%u",unsigned(m_pAdapter!=nullptr),unsigned(pDevice!=nullptr),unsigned(pContext!=nullptr));FlushLog();\n'+
    '    }else if(GammaStartNative(sd,FeatureLevel)){\n'+
    '        pDevice=nullptr;pContext=nullptr;m_pSwapChain=nullptr;\n'+
    '        Msg("* GRE raster: native queue device11=%u context11=%u",unsigned(pDevice!=nullptr),unsigned(pContext!=nullptr));FlushLog();\n'+
    '    }else{\n        R=GammaRasterDevice(m_DriverType,createDeviceFlags,pFeatureLevels,3,&sd,&m_pSwapChain,&pDevice,&FeatureLevel,&pContext);'+s.slice(s.indexOf(';')+1)+'\n    }'],
  [/void CHW::DestroyDevice\(\)\s*\{/,s=>s+'\n    if(GammaPlayActive)Msg("* GRE raster: shutdown device11=%u context11=%u",unsigned(pDevice!=nullptr),unsigned(pContext!=nullptr));'],
  [/if \(!m_ChainDesc.Windowed\) m_pSwapChain/,()=> 'if (m_pSwapChain && !m_ChainDesc.Windowed) m_pSwapChain'],
  [/m_pSwapChain->SetFullscreenState\(!bWindowed, NULL\);/,s=>'if(m_pSwapChain){'+s+'}else cd.Windowed=TRUE;'],
  [/CHK_DX\(m_pSwapChain->ResizeTarget\(&desc\)\);/,s=>'if(m_pSwapChain){'+s+'}'],
  [/CHK_DX\(m_pSwapChain->ResizeBuffers\([^;]+;/,s=>'if(m_pSwapChain){'+s+'}'],
  [/R = m_pSwapChain->GetBuffer\(0, __uuidof\(ID3DTexture2D\), reinterpret_cast<void\*\*>\(&temp1\)\);/,s=>'if(!m_pSwapChain)R=GammaOffscreen(pDevice,sd,&temp1);else '+s],
  [/void CHW::updateWindowProps\(HWND m_hWnd\)\s*\{/,s=>s+'\n    if (strstr(Core.Params, "-gamma_gre")||strstr(Core.Params, "-gamma_smoke")) return;']
]);
patch('Xr_input.cpp',[
  [/#include "xr_input.h"/,s=>s+'\n#include "GammaPlay.h"'],
  [/void CInput::iCapture\(IInputReceiver \*p\)\s*\{\s*VERIFY\(p\);\s*if \(pMouse\)\s*MouseUpdate\(\);\s*if \(pKeyboard\)\s*KeyUpdate\(\);/,s=>
    s.slice(0,s.indexOf('VERIFY(p);'))+'VERIFY(p);\n'+
    '    if (GammaPlayActive || !g_loading_events.empty()) {\n'+
    '        // The old menu may already be torn down during IGame_Level::Load.\n'+
    '        DWORD pending = INFINITE;\n'+
    '        if (pMouse) pMouse->GetDeviceData(sizeof(DIDEVICEOBJECTDATA), nullptr, &pending, 0);\n'+
    '        pending = INFINITE;\n'+
    '        if (pKeyboard) pKeyboard->GetDeviceData(sizeof(DIDEVICEOBJECTDATA), nullptr, &pending, 0);\n'+
    '        ZeroMemory(mouseState, sizeof(mouseState));\n'+
    '        ZeroMemory(KBState, sizeof(KBState));\n'+
    '    } else {\n        if (pMouse) MouseUpdate();\n        if (pKeyboard) KeyUpdate();\n    }'],
  [/void CInput::OnFrame\s*\(void\)\s*\{/,s=>s+'\n    #include "GammaPlayInput.inl"\n    if (strstr(Core.Params, "-gamma_smoke")) return;']
]);
// With -nosound, play() leaves the emitter empty. set_position assumes a live emitter.
patch('Rain.cpp',['snd_Wind','snd_Ambient','snd_RainOnMask'].map(sound=>[
  new RegExp(sound+'\\.set_position\\s*\\([^;]+;\\s*'+sound+'\\.set_range\\s*\\([^;]+;'),
  calls=>'if ('+sound+'._feedback()) {\n                '+calls+'\n            }'
]));
put('GammaReplayClock.h',readFileSync('engine/GammaReplayClock.h'));
put('../xrPhysics/GammaPhysicsIsland.inl',readFileSync('engine/GammaPhysicsIsland.inl'));
put('../xrPhysics/GammaPhysicsDetail.inl',readFileSync('engine/GammaPhysicsDetail.inl'));
for(const path of ['../xrPhysics/','../3rd party/ode/ode/src/'])
  put(path+'GammaPhysicsDetail.h',readFileSync('engine/GammaPhysicsDetail.h'));
// QuickStep uses random_device directly, independently of both dRand and XR.
// Keep the original shuffle in play. Seed the replay solver on its own thread.
patch('../3rd party/ode/ode/src/quickstep.cpp',[
  [/#include <algorithm>/,s=>s+'\n'+
    '#include "GammaPhysicsDetail.h"\n'+
    'static thread_local int gammaIslandTier=0;\n'+
    'extern "C" __declspec(dllexport) int dGammaIslandTier(int tier){\n'+
    '    const int old=gammaIslandTier;gammaIslandTier=tier;return old;\n}\n'+
    'static thread_local bool gammaReplayStep=false;\n'+
    'static thread_local std::minstd_rand gammaSolver;\n'+
    'extern "C" __declspec(dllexport) void dGammaReplayStep(unsigned seed){\n'+
    '    gammaSolver.seed(seed); gammaReplayStep=true;\n}'],
  [/SOR_LCP \(m,nb,J,jb,body,invI,lambda,cforce,rhs,lo,hi,cfm,findex,&world->qs\);/,s=>
    'dxQuickStepParameters localSolver=world->qs;\n'+
    '        if(gammaIslandTier&&nb==1&&nj>0) localSolver.num_iterations=GammaPhysicsDetail::iterations(\n'+
    '            localSolver.num_iterations,GammaPhysicsDetail::Tier(gammaIslandTier));\n        '+s.replace('&world->qs','&localSolver')],
  [/std::shuffle\(order, order \+ m, std::random_device\(\)\);/,s=>
    'if(gammaReplayStep)std::shuffle(order,order+m,gammaSolver);\n            else '+s]
]);
patch('../xrPhysics/PHWorld.cpp',[
  [/bool CPHWorld::IsFreezed\(\)/,s=>
    'extern "C" __declspec(dllexport) bool GammaPhysicsCanDetach(){\n'+
    '    return ph_world&&!ph_world->Processing()&&!ph_world->IsFreezed();\n}\n'+s],
  [/#include "stdafx.h"/,s=>s+'\n#include "../xrEngine/GammaReplayClock.h"\n'+
    'extern "C" __declspec(dllimport) void dGammaReplayStep(unsigned seed);'],
  [/void CPHWorld::Step\(\)/,s=>'#include "GammaPhysicsDetail.inl"\n'+s],
  [/obj->IslandStep\(fixed_step\);/,s=>
    'if(GammaPhysicsDetail::enabled()&&!IsFreezed()){\n'+
    '            const auto tier=GammaPhysicsDetail::classify(*obj,Device().vCameraPosition_saved);\n'+
    '            if(tier!=GammaPhysicsDetail::Full){\n'+
    '                GammaPhysicsDetail::Scope budget(tier);\n                '+s+'\n'+
    '            }else '+s+'\n        }else '+s],
  [/\+\+m_steps_num;/,s=>s+'\n    if(GammaReplayClock::active())dGammaReplayStep(GammaReplayClock::mix(45404u^unsigned(m_steps_num)));']
]);
put('GammaSchedulerRelease.inl',readFileSync('engine/GammaSchedulerRelease.inl'));
patch('xrSheduler.h',[
  [/void\s+Destroy\s*\(\);/,s=>s+'\n    void finishLevel(bool audit);']
]);
patch('xrSheduler.cpp',[
  [/void CSheduler::Destroy\(\)/,s=>'#include "GammaSchedulerRelease.inl"\n\n'+s],
  [/#include "stdafx.h"/,s=>s+'\n#include "GammaReplayClock.h"'],
  [/Device\.dwPrecacheFrame == 0 && CPU::QPC\(\) > cycles_limit/,s=>'!GammaReplayClock::active() && '+s]
]);
patch('xr_ioc_cmd.cpp',[
  [/float\s+fps_limit\s*=\s*500\.0f;/,()=> 'float fps_limit = 144.0f;'],
  [/("rs_fps_limit",\s*&fps_limit,\s*10\.f,\s*)900\.f/,s=>s.replace('900.f','144.f')]
]);
patch('device.cpp',[
  [/if \(g_appLoaded\)\s*\{\s*ImGui::Render\(\);/,s=>s.replace('g_appLoaded','g_appLoaded && !GammaPlayActive')],
  [/if\(g_current_renderer == 4\)\s*ImGui_ImplDX11_NewFrame\(\);/,s=>
    'if(GammaPlayActive){\n        if(!io.Fonts->IsBuilt())io.Fonts->Build();\n    }else '+s],
  // Precache advances exactly once per submitted view. Keep the original
  // sound, light and resource cleanup, independent of the swap chain.
  [/void CRenderDevice::End\s*\(void\)\s*\{[\s\S]*?(?=g_bRendering\s*=\s*FALSE;)/,s=>{
    const split=s.indexOf('if (dwPrecacheFrame)');
    if(split<0)throw Error('Missing precache end');
    const advance=s.slice(split).replace(/\b(dwPrecacheFrame|b_is_Active|b_is_Ready|m_hWnd|Pause)\b/g,'device.$1')
      .replace('m_pRender->updateGamma()', 'if(!native)m_pRender->updateGamma()');
    return 'static bool GammaEndPrecache(CRenderDevice& device,IRenderDeviceRender* m_pRender,bool native){\n'+
      '    bool load_finished=false;\n    '+advance+'return load_finished;\n}\n\n'+s.slice(0,split)+
      '\n#ifdef INGAME_EDITOR\n    load_finished =\n#endif\n    GammaEndPrecache(*this,m_pRender,false);\n    ';
  }],
  [/if\s*\(Begin\(\)\)\s*\{\s*\{\s*ZoneScopedN\("Render process"\);/,s=>
    'auto* host=GammaPlayActive;\n'+
    // FrameMove can enqueue level work after the check at the top of on_idle.
    // Let GRE keep the loading surface until the queued work is consumed.
    '            const bool deferLevel=host&&!g_loading_events.empty();\n'+
    '            const bool simulation=host&&host->simulationOnly;\n'+
    '            if(simulation&&!deferLevel&&Render->currentViewPort==MAIN_VIEWPORT){\n'+
    '                host->observer={vCameraPosition.x,vCameraPosition.y,-vCameraPosition.z,vCameraDirection.x,vCameraDirection.y,-vCameraDirection.z,vCameraTop.x,vCameraTop.y,-vCameraTop.z,mProject._22};\n'+
    '                if(host->updateSpatial&&g_pGameLevel&&g_pGameLevel->bReady)host->updateSpatial();\n'+
    '                if(dwPrecacheFrame)GammaEndPrecache(*this,m_pRender,true);\n'+
    '            }\n'+
    '            bool direct=false;\n'+
    '            if(!simulation&&!deferLevel&&host&&host->drawLevel12&&g_pGameLevel&&g_pGameLevel->bReady&&!bMainMenuActive()&&Render->viewPortsThisFrame.size()==1&&Render->currentViewPort==MAIN_VIEWPORT){\n'+
    '                g_bRendering=TRUE;\n'+
    '                direct=host->drawLevel12();\n'+
    '                g_bRendering=FALSE;\n'+
    '            }\n'+
    '            if(direct){\n'+
    '                ++host->directPasses;\n'+
    '                if(dwPrecacheFrame){++host->directPrecache;GammaEndPrecache(*this,m_pRender,true);}\n'+
    '            }\n'+
    '            else if(!simulation&&!deferLevel) '+s+'\n                    if(host){++host->legacyPasses;if(dwPrecacheFrame)++host->legacyPrecache;}'],
  [/void CRenderDevice::message_loop\(\)\s*\{/,s=>s+'\n    #include "GammaPlayStep.inl"'],
  [/const u64 frameEndTime = TimerGlobal.GetElapsed_ms\(\);[\s\S]*?(?=#ifdef MOVE_CURRENT_FRAME_COUNTR)/,()=> ''],
  [/#include "stdafx.h"/,s=>s+'\n#include "GammaFramePacer.h"\n#include "GammaPlay.h"'],
  [/#include "stdafx.h"/,s=>s+'\n#include "GammaReplayClock.h"'],
  [/dwTimeGlobal\s*\+=\s*33;/,s=>s+'\n        if(GammaReplayClock::active())dwTimeContinual=dwTimeGlobal;'],
  [/void CRenderDevice::SecondaryThreadProc\(void\* context\)/,s=>'#include "GammaThreadTrace.inl"\n'+s],
  [/for \(u32 pit = 0; pit < device.seqParallel.size\(\); pit\+\+\)/,()=>
    'if(GammaThreadTrace::enabled())GammaThreadTrace::trace().receive(unsigned(device.seqParallel.size()));\n'+
    '        u32 pit=0;\n        for (; pit < device.seqParallel.size(); pit++)'],
  [/device\.seqParallel\[pit\]\(\);/,s=>'{\n'+
    '            const auto before=GammaThreadTrace::beginCall();\n'+
    '            '+s+'\n            if(before)GammaThreadTrace::trace().job(pit,GammaThreadTrace::stamp()-before);\n        }'],
  [/device.seqParallel.clear\(\);/,s=>
    'if(GammaThreadTrace::enabled()){auto& t=GammaThreadTrace::trace();t.parallelEnd=GammaThreadTrace::stamp();t.executed=pit;}\n        '+s],
  [/device.seqFrameMT.Process\(rp_Frame\);/,s=>s+'\n        if(GammaThreadTrace::enabled())GammaThreadTrace::trace().finish=GammaThreadTrace::stamp();'],
  [/syncProcessFrame\.Set\(\);/,s=>'if(GammaThreadTrace::enabled())GammaThreadTrace::trace().send();\n'+
    '            if(GammaReplayClock::active())GammaReplayClock::phase(dwFrame,2);\n            '+s+
    '\n            if(GammaReplayClock::active()){syncFrameDone.Wait();gammaWaited=true;GammaReplayClock::phase(dwFrame,3);}'],
  [/m_pRender->End\(\);/,s=>'extern void GammaCaptureSeam(); GammaCaptureSeam();\n    '+s],
  [/void CRenderDevice::on_idle\s*\(\)/,s=>'#include "GammaWorld.inl"\n\n'+s],
  [/Device\.seqFrame\.Process\s*\(rp_Frame\);/,()=>
    'if(GammaReplayClock::active())GammaReplayClock::phase(dwFrame,1);\n    Device.seqFrame.Process(GammaThreadTrace::enabled()?GammaThreadTrace::frame:rp_Frame);'],
  [/ImGui_NewFrame\(\);\s*FrameMove\(\);/,s=>s.replace('FrameMove();','if(GammaThreadTrace::enabled())GammaThreadTrace::trace().beginMove();\n    FrameMove();')+
    '\n    if(GammaThreadTrace::enabled())GammaThreadTrace::trace().worldStart=GammaThreadTrace::stamp();'+
    '\n    GammaWorld::onFrame(gammaSmoke);'+
    '\n    if(GammaThreadTrace::enabled())GammaThreadTrace::trace().worldEnd=GammaThreadTrace::stamp();'],
  [/g_pGameLevel->ApplyCamera\(\); \/\/ Apply camera params[^\r\n]*/,s=>s+'\n        if(gammaSmoke)GammaZoneTour::applyView();'],
  [/if \(psDeviceFlags.test\(rsConstantFPS\)\)/,()=> 'if(GammaPlayActive){\n        static double elapsed=0.0;\n        const double delta=Paused()?0.0:GammaPlayActive->seconds;\n        elapsed+=delta;fTimeDelta=float(delta); fTimeGlobal=float(elapsed);\n        const u32 previous=dwTimeGlobal;dwTimeGlobal=u32(u64(elapsed*1000.0+0.5));\n        dwTimeDelta=dwTimeGlobal-previous;dwTimeContinual=dwTimeGlobal;Timer.Start();\n    } else if (psDeviceFlags.test(rsConstantFPS)||(strstr(Core.Params,"-gamma_yanov")&&strstr(Core.Params,"-gamma_smoke")))'],
  [/if\(wi\.dwWindowStatus!=WS_ACTIVECAPTION\)/,()=>
    'if (wi.dwWindowStatus != WS_ACTIVECAPTION && !GammaPlayActive && !strstr(Core.Params, "-gamma_smoke"))'],
  [/const u64 frameStartTime = TimerGlobal.GetElapsed_ms\(\);/,()=>
    'bool gammaWaited=false;'+
    '\n    static const bool gammaSmoke = strstr(Core.Params, "-gamma_smoke") != nullptr;\n'+
    '    static const bool gammaTrace = gammaSmoke || strstr(Core.Params, "-gamma_trace") != nullptr;\n'+
    '    if (GammaPlayActive || gammaSmoke) b_is_Active = TRUE;\n'+
    '    extern void GammaBeginFrame();\n    if (gammaTrace) GammaBeginFrame();\n'+
    '    if (GammaThreadTrace::enabled()) GammaThreadTrace::trace().frameStart=GammaThreadTrace::stamp();\n'+
    '    static GammaFramePacer gammaPacer;\n'+
    '    const bool gammaPaused = Device.Paused() || bMainMenuActive();\n'+
    '    if(!GammaPlayActive)gammaPacer.wait(gammaPaused && fps_limit > 125.f ? 125.f : fps_limit);'],
  [/syncFrameDone\.Wait\(\);\s*\/\/ wait until secondary thread[^\r\n]*/,s=>
    'if(GammaThreadTrace::enabled())GammaThreadTrace::trace().wait=GammaThreadTrace::stamp();\n    if(!gammaWaited)'+s+'\n'+
    '    if(GammaThreadTrace::enabled())GammaThreadTrace::trace().done=GammaThreadTrace::stamp();\n'+
    '    if (gammaTrace) {\n'+
    '        extern void GammaEndFrame(unsigned,const char*,unsigned,int,bool);\n'+
    '        const bool ready = g_pGameLevel && g_pGameLevel->bReady;\n'+
    '        const char* world = ready && pApp && pApp->Level_Current < pApp->Levels.size()\n'+
    '            ? pApp->Levels[pApp->Level_Current].folder : "menu";\n'+
    '        GammaEndFrame(dwFrame, world ? world : "unknown", ready ? g_pGameLevel->Objects.o_count() : 0, g_current_renderer, !!Paused());\n'+
    '        if(GammaThreadTrace::enabled())GammaThreadTrace::trace().end(dwFrame);\n'+
    '        static unsigned samples = 0;\n'+
    '        if (gammaSmoke && ready && !dwPrecacheFrame && !Paused() && g_pGameLevel->Objects.o_count() && GammaWorld::shouldStop(++samples)) {\n'+
    '            Engine.Event.Defer("KERNEL:disconnect");\n'+
    '            if(GammaNavSession::world().again())samples=0;\n'+
    '            else Engine.Event.Defer("KERNEL:quit");\n'+
    '        }\n'+
    '    }']
]);
// A file without an edit any more returns to its AXR text.
const listing=join(base,'.staged');
if(existsSync(listing))for(const name of JSON.parse(readFileSync(listing,'utf8'))){
  if(staged.has(name)||!existsSync(join(base,name)))continue;
  if(git('ls-tree','--name-only',revision,name).length)writeFileSync(join(base,name),git('show',revision+':'+name));
  else unlinkSync(join(base,name));
}
writeFileSync(listing,JSON.stringify([...staged].sort()));
console.log('Gamma-Ray staged on AXR '+revision);
