// Hook the legacy compilation units through stage.mjs so every edit is
// applied once to the pinned AXR sources, including in an incremental tree.
import {targetProbes} from './patch-target-probe.mjs';
import {eventHeader} from './patch-events.mjs';
export const airHeader=[/#include "stdafx.h"/,s=>s+'\n#include "../xrEngine/GammaAirApi.h"'];
export const airWorld=[
  [/IGame_Level::IGame_Level\s*\(\)/,s=>'#include "GammaAirHost.inl"\n'+s],
  [/void\s+IGame_Level::OnFrame\s*\(\s*\)\s*\{/,s=>s+'\n    GammaAirApi::tick(*this);']
];
export const saveAir=
  '\n        if(strstr(Core.Params,"-gamma_scatter")){\n'+
  '            unsigned words[GammaAirApi::maxWords];unsigned n=GammaAirApi::snapshot(words);\n'+
  '            if(n){stream.open_chunk(GammaAirApi::saveChunk);stream.w(words,n*4);stream.close_chunk();}\n        }';
export const loadAir=
  '\n    if(strstr(Core.Params,"-gamma_scatter")){\n'+
  '        unsigned n=source.find_chunk(GammaAirApi::saveChunk);\n'+
  '        if(source.tell()>source.length()||n>source.length()-source.tell())n=0;\n'+
  '        GammaAirApi::loading(n?source.pointer():nullptr,n);\n    }';
export function patchAir(patch,r4){
  patch('../xrGame/step_manager.cpp',[airHeader,
    [/#include "stdafx.h"/,s=>s+'\n#include "GammaEvents.h"'],
    [/if\(b_play && is_on_ground\(\) \)/,()=> 'if(b_play && is_on_ground() && (!smart_cast<CActor*>(m_object) || GammaEvents::step(m_object->material().last_material_idx(),m_step_info.params.step[i].power,b_hud_view)))'],
    [/event_on_step\(\);/,s=>'if(strstr(Core.Params,"-gamma_scatter")&&is_on_ground())\n'+
      '                GammaAirApi::contact(m_object->Position(),m_object->material().last_material_idx(),.07f*m_step_info.params.step[i].power);\n            '+s]
  ]);
  patch('../xrGame/Actor_Movement.cpp',[airHeader,eventHeader,
    [/this->callback\(GameObject::eOnActorJump\)\(this->lua_game_object\(\)\);/,s=>s+'\n            if(this==g_actor)GammaEvents::jump(false,0.f);'],
    [/if \(!\(mstate_real&mcFall\) && \(character_physics_support\(\)->get_movement\(\)->Environment\(\)==CPHMovementControl::peInAir\)\)/,s=>
      'extern bool GammaActorSwimming(CPHMovementControl*);\n'+
      '    const bool swimming=GammaActorSwimming(character_physics_support()->get_movement());\n'+
      '    if(swimming){\n'+
      '        mstate_real&=~(mcFall|mcJump|mcSprint|mcLanding|mcLanding2);\n'+
      '        m_fFallTime=s_fFallTime;\n'+
      '    }else '+s],
    [/CPHMovementControl::EEnvironment curr_env\s*=\s*character_physics_support\(\)->get_movement\(\)->Environment\(\);/,s=>s+
      '\n    if(swimming){\n'+
      '        mstate_real=(mstate_real&~mcAnyMove)|(mstate_wf&mcAnyMove);\n'+
      '        if(vControlAccel.square_magnitude()>EPS)vControlAccel.normalize().mul(100.f);\n'+
      '        Jump=(mstate_wf&mcJump)&&CanMove()?1.f:0.f;\n'+
      '    }else'],
    ...['ValidateMState','CheckControls'].map(name=>[new RegExp('void CActor::g_cl_'+name+'\\([^\\{]+\\{'),s=>s+
      '\n    extern int GammaActorStance(CPHMovementControl*);\n    const int pose=GammaActorStance(character_physics_support()->get_movement());\n    if(pose==0)mstate_wf&=~mcCrouch;\n    else if(pose>0){\n        mstate_wf|=mcCrouch;\n        if(pose==2)mstate_wf|=mcAccel;else mstate_wf&=~mcAccel;\n    }']),
    [/#include "actor.h"/,s=>s+'\n#include "material_manager.h"'],
    [/this->callback\(GameObject::eOnActorLand\)/,s=>
      'if(strstr(Core.Params,"-gamma_scatter"))GammaAirApi::contact(Position(),material().last_material_idx(),\n'+
      '                .045f*character_physics_support()->get_movement()->GetContactSpeed());\n'+
      '            if(this==g_actor)GammaEvents::jump(true,character_physics_support()->get_movement()->GetContactSpeed());\n            '+s]
  ]);
  patch('../xrGame/WeaponFire.cpp',[airHeader,
    [/for\(int i = 0; i < l_cartridge.param_s.buckShot; \+\+i\)/,s=>
      'if(strstr(Core.Params,"-gamma_scatter"))GammaAirApi::fire(P,D);\n    '+s]
  ]);
  // The initial radius is 8 m. Applying the active-light dead band
  // to an unregistered lamp or an omni face quantises authoring data.
  patch('../Layers/xrRender/light.h',[
    [/ref_shader\s+s_spot;/,s=>s+'\n#if RENDER==R_R4\n    shared_str gammaProjection;\n#endif']
  ]);
  patch('../Layers/xrRender/light.cpp',[
    // A projector can be spawned before a single compatibility pass. Store
    // its texture on the light, then resolve it before copying omni faces.
    [/void light::set_texture\s*\(LPCSTR name\)\s*\{\s*if \(\(0==name\)/,s=>s.replace('{',
      '{\n#if RENDER==R_R4\n'+
      '    gammaProjection=nullptr;\n'+
      '    if(name&&name[0]&&(!RImplementation.Target||!RImplementation.Target->GammaReady())){\n'+
      '        gammaProjection=name;\n        return;\n    }\n#endif\n')],
    [/void\s+light::export_to\s*\(light_Package& package\)\s*\{/,s=>s+
      '\n#if RENDER==R_R4\n'+
      '    if(gammaProjection.size()&&RImplementation.Target&&RImplementation.Target->GammaReady()){\n'+
      '        shared_str texture=gammaProjection;\n        set_texture(texture.c_str());\n    }\n#endif\n'],
    [/_max\s*\(range\*0\.1f,EPS_L\);/,s=>
      '(!flags.bActive&&(flags.type==POINT||flags.type==OMNIPART))?EPS_L:'+s]
  ]);
  patch('../Layers/xrRender/r__dsgraph_build.cpp',[
    // 3D scope lenses: the back plate is ordinary HUD geometry. Depth and
    // reticle parts belong to a separate pass that is not ported yet, so they
    // are skipped as Monolith does when 3D scopes are switched off.
    [/_MatrixItem\s+item\s*=\s*\{SSA,RI\.val_pObject,pVisual,\*RI\.val_pTransform\};/,s=>s+`
	if (sh->flags.gammaLens > 1) {
		static bool logged = false;
		if (!logged) { Msg("* GRE 3D scope reticle pass is not available"); logged = true; }
		return;
	}`],
    // The static water PS has already refracted the submerged pixels. A second
    // distortion of the composed image would also bend above-water geometry.
    [/ShaderElement\*\s+sh_d\s+= &\*pVisual->shader->E\[4\];\s*if \(RImplementation\.o\.distortion && sh_d && sh_d->flags\.bDistort && pmask\[sh_d->flags\.iPriority\/2\]\) \{(?=\s*mapSorted_Node\* N\s*= mapDistort\.insert_anyway\(distSQ\);)/,
     s=>'ShaderElement* sh = RImplementation.rimp_select_sh_static(pVisual,distSQ);\n    '+s+`
#ifdef USE_DX11
        extern ENGINE_API Fvector4 ps_gamma_water;
        const auto integrated=[&](){
            if(ps_gamma_water.x<0 || !sh || !sh->flags.isWater || sh->passes.empty() || sh_d->passes.size()!=1)return false;
            const auto& water=sh->passes[0]->ps;
            const auto& distortion=sh_d->passes[0]->ps;
            return water && water->constants.get("gammaWaterProfile") && distortion &&
                !strcmp(distortion->cName.c_str(),"waterd");
        };
        const bool singlePass=integrated();
        if(singlePass){
            static bool logged=false;
            if(!logged){Msg("* Gamma water: skipped duplicate waterd distortion");logged=true;}
        }
        if(!singlePass)
#endif
        {`],
    [/\/\/ Select shader\s+ShaderElement\*\s+sh\s*=\s*RImplementation\.rimp_select_sh_static\(pVisual,distSQ\);/,()=>'}']
  ]);
  patch('../Layers/xrRender/Blender_Recorder_StandartBinding.cpp',[
    [/RCache\.set_c\(C, ps_ssfx_pom\);/,s=>'#ifdef USE_DX11\n        gammaBindParallax(C, ps_ssfx_pom, false);\n#else\n        '+s+'\n#endif'],
    [/RCache\.set_c\(C, ps_ssfx_terrain_pom\);/,s=>'#ifdef USE_DX11\n        gammaBindParallax(C, ps_ssfx_terrain_pom, true);\n#else\n        '+s+'\n#endif'],
    [/class cl_wind_params : public R_constant_setup/,s=>`
#ifdef USE_DX11
#include "../xrRenderPC_R4/GammaPostR4.h"
#include "GammaWetBinding.inl"
static struct GammaOpticsBinder : public R_constant_setup {
    void setup(R_constant* C) override {
        const auto settings=GammaPostR4::environment();
        RCache.set_c(C,settings.cloudShade-.68f,settings.ripples-1.f,0.f,0.f);
    }
} gammaOptics;
#endif
`+s],
    [/r_Constant\("wind_params", &binder_wind_params\);/,s=>s+'\n#ifdef USE_DX11\n    r_Constant("m_v2w", &binder_m_v2w);\n    r_Constant("gammaWeatherOptics", &gammaOptics);\n    r_Constant("gammaSunContact", &binder_gamma_occlusion);\n    r_Constant("gammaOcclusion", &binder_gamma_occlusion);\n    r_Constant("gammaEyeProfile", &binder_gamma_eye);\n    r_Constant("gammaGradeProfile", &binder_gamma_grade);\n    r_Constant("gammaDetailProfile", &binder_gamma_detail);\n    r_Constant("gammaWaterProfile", &binder_gamma_water);\n    r_Constant("gammaWetShape", &binder_gamma_wet_shape);\n    r_Constant("gammaWetResponse", &binder_gamma_wet_response);\n    r_Constant("gammaWetObjects", &binder_gamma_wet_objects);\n#endif']
  ]);
  patch(r4+'xrRender_R4.vcxproj',[
    [/[\s\S]+/,s=>s.replaceAll('d3dx11.lib;','')],
    [/<ClCompile Include="r4\.cpp" \/>/,s=>s+'\n    <ClCompile Include="GammaLightR4.cpp"><PrecompiledHeader>NotUsing</PrecompiledHeader><ExceptionHandling>Sync</ExceptionHandling></ClCompile>\n    <ClCompile Include="GammaPostR4.cpp"><PrecompiledHeader>NotUsing</PrecompiledHeader><ExceptionHandling>Sync</ExceptionHandling></ClCompile>\n    <ClCompile Include="GammaCloudsR4.cpp"><PrecompiledHeader>NotUsing</PrecompiledHeader><ExceptionHandling>Sync</ExceptionHandling></ClCompile>']
  ]);
  // Keep the original R4 resource creation sequence intact. The controller
  // and CPU post-process parameters are valid even without a raster pass.
  patch(r4+'r4_rendertarget.h',[
    [/void\s+accum_direct_volumetric\s*\([^\n]+?&mShadow\)/,s=>s.slice(0,-1)+', const u32 firstIndex=0)'],
    [/ref_rt\s+rt_LUM_pool\[/,s=>'u32 gammaAoFrame=0,gammaAoWidth=0,gammaAoHeight=0;\n    Fvector4 gammaAoLast={};\n    bool gammaSingleEye=false;\n    '+s],
    [/float\s+param_color_map_(?:influence);\s*float\s+param_color_map_interpolate;/,()=>
      'float param_color_map_influence=0.f,param_color_map_interpolate=0.f;'],
    [/color_map_manager\.SetTextures\(tex0, tex1\);/,()=> 'gammaMaps[0]=tex0;gammaMaps[1]=tex1;if(gammaReady)color_map_manager.SetTextures(tex0,tex1);'],
    [/CRenderTarget\s*\(\);(?=\s*~CRenderTarget)/,s=>[
      'private:',
      '    bool gammaReady=false,gammaBuilding=false;',
      '    bool gammaSsrDepth=false;',
      '    u32 gammaSsrFrame=0;',
      '    Fvector4 gammaSsrLast={};',
      '    shared_str gammaMaps[2],gammaRead[2];',
      '    unsigned gammaRamp[2][256]={};',
      '    bool gammaValid[2]={};',
      '    u32 gammaWidth=0,gammaHeight=0,gammaSamples=1;',
      '    void GammaBuildTargets(u32 SampleCount);',
      'public:',
      '    bool GammaEnsureTargets();',
      '    void GammaGradient(unsigned* table,float& strength);',
      '    bool GammaReady() const{return gammaReady;}',
      '    unsigned GammaPostSurfaces();',s].join('\n')]
  ]);
  patch(r4+'r4_rendertarget.cpp',[
    [/\/\/\s*Autogen mipmaps\s*desc.MipLevels = 0;[\s\S]*?D3DX11FilterTexture\([^;]+;/,()=>`// Point sample the original SNORM jitter texels. Preserve the byte
                // patterns and upload all levels in one texture creation.
                static_assert(TEX_jitter>0 && !(TEX_jitter&(TEX_jitter-1)), "Power-of-two jitter required");
                D3D_SUBRESOURCE_DATA chain[D3D11_REQ_MIP_LEVELS]={};
                u32 smaller[TEX_jitter*TEX_jitter];
                chain[0]={tempData[0],subData[0].SysMemPitch,0};
                desc.MipLevels=1;
                u32* next=smaller;
                for(unsigned n=TEX_jitter/2;n;n/=2){
                    unsigned stride=TEX_jitter/n;
                    for(unsigned y=0;y<n;++y)for(unsigned x=0;x<n;++x)
                        next[y*n+x]=tempData[0][(y*stride+stride/2)*TEX_jitter+x*stride+stride/2];
                    chain[desc.MipLevels++]={next,UINT(n*sizeof(u32)),0};
                    next+=n*n;
                }
                R_CHK(HW.pDevice->CreateTexture2D(&desc,chain,&t_noise_surf_mipped));
                t_noise_mipped=dxRenderDeviceRender::Instance().Resources->_CreateTexture(r2_jitter_mipped);
                t_noise_mipped->surface_set(t_noise_surf_mipped);`],
    [/CRenderTarget::CRenderTarget\s*\(\s*\)\s*\{[\s\S]*?(?=CRenderTarget::~CRenderTarget)/,s=>{
      const split=s.indexOf('dxRenderDeviceRender::Instance().Resources->Evict');
      if(split<0)throw Error('Missing resource creation boundary');
      const fields=[...new Set([...s.matchAll(/\b(rt_(?:ssfx\w*|blur\w*|smaa\w*|dof|sunshafts\w*|pp_bloom|flares))\.create/g)].map(m=>m[1]))];
      if(fields.length<30)throw Error('Incomplete R4 post-processing allocation');
      return [
        '#include "../../xrEngine/GammaPlay.h"',
        '#include <set>',
        '#include "GammaTargetsR4.inl"',
        'unsigned CRenderTarget::GammaPostSurfaces(){',
        '    std::set<ID3DTexture2D*> textures;',
        '    auto add=[&](ref_rt& r){if(r&&r->pSurface)textures.insert(r->pSurface);};',
        fields.map(name=>'    add('+name+');').join('\n'),
        '    return unsigned(textures.size());',
        '}',
        s.slice(0,split),
        '    dwWidth=gammaWidth=Device.dwWidth;',
        '    dwHeight=gammaHeight=Device.dwHeight;',
        '    gammaSamples=SampleCount;',
        '    t_ss_async=nullptr;',
        '    if(GammaLevelResidency::deferRasterTargets())GammaLevelResidency::reportTargets(*this,"boot");',
        '    else GammaEnsureTargets();',
        '}',
        'void CRenderTarget::GammaBuildTargets(u32 SampleCount){',
        s.slice(split).replace(/\bDevice\.dwWidth\b/g,'gammaWidth').replace(/\bDevice\.dwHeight\b/g,'gammaHeight')
      ].join('\n');
    }],
    [/CRenderTarget::~CRenderTarget\s*\(\s*\)\s*\{/,s=>s+'\n    if(GammaPlayActive)GammaLevelResidency::reportTargets(*this,"end");\n    extern void GammaReleaseVolume();GammaReleaseVolume();\n    extern void GammaReleasePost();GammaReleasePost();\n    if(!gammaReady)return;']
  ]);
  patch(r4+'r4_rendertarget_phase_ss_sunshafts.cpp',[
    [/#include "stdafx.h"/,s=>s+'\n#include "GammaShaftsR4.inl"'],
    [/void CRenderTarget::phase_sunshafts[\s\S]+$/,s=>{
      const draw=/RCache.set_c\("c_sunshafts", params\);/g;
      if(s.match(draw)?.length!==4)throw Error('Unexpected screen shaft draws');
      return s.replace(draw,m=>m+'\n    GammaShaftsR4::bindOptics();');
    }],
    [/params.x = env.m_fSunShaftsIntensity\*4;/,()=> 'params.x=env.m_fSunShaftsIntensity*4.f*GammaShaftsR4::share(false);'],
    [/params.y = ps_r2_ss_sunshafts_length;/,()=> 'params.y=GammaShaftsR4::managed()?ps_gamma_shafts.y:ps_r2_ss_sunshafts_length;'],
    [/params.w = ps_r2_ss_sunshafts_radius;/,()=> 'params.w=GammaShaftsR4::managed()?ps_gamma_shafts.z:ps_r2_ss_sunshafts_radius;'],
    [/HW.pContext->CopyResource\(rt_Generic_0->pTexture->surface_get\(\), rt_Generic->pTexture->surface_get\(\)\);/,()=>
      'HW.pContext->CopyResource(rt_Generic_0->pSurface,rt_Generic->pSurface);\n'+
      '    if(GammaRainTiming::inspectShafts)GammaRainTiming::shafts(rt_sunshafts_1->pSurface,false);']
  ]);
  patch(r4+'r4_rendertarget_accum_direct.cpp',[
    // The cascade and volumetric passes consume the same cuboid. Its
    // index range is not necessarily the first allocation of the frame.
    [/facetable\[16\]\[3\]/,()=>'facetable[][3]'],
    [/void CRenderTarget::accum_direct_cascade[\s\S]+?void CRenderTarget::accum_direct_blend/,s=>{
      const draw=/D3DPT_TRIANGLELIST,Offset,0,8,0,16/g;
      if(s.match(draw)?.length!==4 || !/Index.Lock\s*\(sizeof\(facetable\)\/sizeof\(u16\),i_offset\)/.test(s))
        throw Error('Unexpected R4 sun cascade index buffer');
      return s.replace(draw,'D3DPT_TRIANGLELIST,Offset,0,8,i_offset,_countof(facetable)')
        .replace('sub_phase, Offset, m_shadow);','sub_phase, Offset, m_shadow, i_offset);');
    }],
    [/void CRenderTarget::accum_direct_volumetric\s*\([^\n]+?&mShadow\)/,s=>s.slice(0,-1)+', const u32 firstIndex)'],
    [/void CRenderTarget::accum_direct_volumetric[\s\S]+$/,s=>s.replace('Offset,0,8,0,16','Offset,0,8,firstIndex,_countof(facetable)')],
    [/#include "..\/..\/xrEngine\/environment.h"/,s=>s+'\n#include "GammaVolumeHostR4.inl"\n#include "GammaShaftsR4.inl"'],
    [/if \(!\(ps_sunshafts_mode == R2SS_VOLUMETRIC .*?\)\)/,()=>'if (!GammaShaftsR4::volume())'],
    [/\/\/RCache.set_c\s*\("Ldynamic_dir",\s*L_dir.x,L_dir.y,L_dir.z,0 \);/,()=>
      'GammaShaftsR4::bindOptics();\n        Fvector direction; Device.mView.transform_dir(direction,fuckingsun->direction);\n'+
      '        RCache.set_c("Ldynamic_dir",direction.x,direction.y,direction.z,0.f);\n'+
      '        const float intensity=g_pGamePersistent->Environment().CurrentEnv->m_fSunShaftsIntensity*GammaShaftsR4::share(true);\n'+
      '        RCache.set_c("sun_shafts_intensity",intensity,intensity,intensity,0.f);'],
    [/Offset,0,8,firstIndex,_countof\(facetable\)\);/,s=>s+
      '\n           if(GammaRainTiming::inspectShafts)GammaRainTiming::shafts(rt_Generic_2->pSurface,true);'],
    [/void CRenderTarget::accum_direct\s*\([\s\S]+/,s=>{
      let count=0;
      const changed=s.replace(/m_shadow.mul\s*\(xf_project,\s*xf_invview\);/g,m=>{
        count++;
        return m+'\n            if(sub_phase==SE_SUN_NEAR&&strstr(Core.Params,"-gamma_scatter")&&RImplementation.o.HW_smap)\n'+
          '                GammaVolumeR4::host().update(&xf_project,rt_smap_depth->pTexture->get_SRView(),&fuckingsun->direction);';
      });
      if(count!==3)throw Error('Expected three shadow paths');
      return changed.replace(/void CRenderTarget::accum_direct(?:_f|_cascade)?\s*\([^)]*\)\s*\{/g,
        m=>m+'\n    GammaVolumeR4::SkyBinding gammaSky;');
    }]
  ]);
  patch(r4+'r4_rendertarget_phase_ssao.cpp',[
    [/void CRenderTarget::phase_ssfx_il\(\)/,s=>'#include "GammaAoPhaseR4.inl"\n'+s],
    [/HW\.pContext->CopyResource\(rt_ssfx_il->pTexture->surface_get\(\), rt_ssfx_temp2->pTexture->surface_get\(\)\);/,()=>
      'HW.pContext->CopyResource(rt_ssfx_il->pSurface,rt_ssfx_temp2->pSurface);']
  ]);
  patch(r4+'blender_blur.cpp',[
    [/"ssfx_ao_blur", FALSE, FALSE, FALSE\);\s*C\.r_dx10Texture\("ao_image", r2_RT_ssfx_temp3\);/,s=>s+'\n        C.r_dx10Texture("s_position",r2_RT_P);'],
    ...['r2_RT_ssfx_temp2','r2_RT_ssfx_temp'].map(rt=>[
      new RegExp('"ssfx_ssr_blur", FALSE, FALSE, FALSE\\);\\s*C\\.r_dx10Texture\\("ssr_image", '+rt+'\\);'),
      s=>s+'\n        C.r_dx10Texture("s_position",r2_RT_P);'
    ]),
    [/C\.r_dx10Texture\("ssr_image", r2_RT_ssfx\); \/\/ Prev Frame/,s=>s+'\n        C.r_dx10Texture("s_prev_pos", r2_RT_ssfx_prevPos);']
  ]);
  patch('../Layers/xrRender/rendertarget_phase_blur.cpp',[
    [/void CRenderTarget::phase_ssfx_ssr\(\)/,s=>'namespace GammaRainTiming {extern const bool inspectSsr,compareSsr;void compareHistory(ID3D11Texture2D*);void sampleScopeSsr(ID3D11Texture2D*,float,float,bool);void sampleSsr(ID3D11Texture2D*,ID3D11Texture2D*,float,float);}\n'+s],
    [/void CRenderTarget::phase_ssfx_ssr\(\)\s*\{[\s\S]*?(?=void CRenderTarget::phase_ssfx_volumetric_blur)/,s=>{
      const replace=(re,value)=>{
        if(s.match(new RegExp(re.source,'g'))?.length!==1)throw Error('Unexpected SSR phase '+re);
        s=s.replace(re,()=>value);
      };
      replace(/float ScaleFactor = [^;]+;/,String.raw`extern ENGINE_API Fvector4 ps_gamma_ssr;
    extern ENGINE_API Fvector4 ps_gamma_wet_shape;
    auto& table=s_ssfx_ssr->E[0]->passes[0]->constants;
    const bool adapted=table && table->get("gammaSSR");
    const bool profile=adapted && ps_gamma_wet_shape.x>.5f;
    const bool primary=RImplementation.currentViewPort==MAIN_VIEWPORT;
    Fvector4 setup=ps_ssfx_ssr;
    gammaSsrDepth=false;
    if(profile){
        setup.set(1.f/ps_gamma_ssr.y,ps_gamma_ssr.z,0.f,ps_ssfx_ssr.w);
        bool consecutive=gammaSsrFrame+1==Device.dwFrame && gammaSsrLast.y==ps_gamma_ssr.y;
        bool same=consecutive && gammaSsrLast.x==ps_gamma_ssr.x && gammaSsrLast.w==ps_gamma_ssr.w;
        gammaSsrDepth=primary && ps_gamma_ssr.w>0.f && ps_gamma_ssr.x>0.f;
        if(gammaSsrDepth && same)setup.z=ps_gamma_ssr.w;
        if(primary && (!same || gammaSsrLast.z!=ps_gamma_ssr.z))
            Msg("* Gamma SSR: strength %.2f scale %.2f blur %.2f history %.2f",ps_gamma_ssr.x,ps_gamma_ssr.y,ps_gamma_ssr.z,ps_gamma_ssr.w);
        if(primary){
            gammaSsrFrame=Device.dwFrame;
            gammaSsrLast=ps_gamma_ssr;
        }
        if(ps_gamma_ssr.x<=0.f)return;
    }else if(primary){
        gammaSsrLast.set(0,0,0,0);
    }
    float ScaleFactor=std::min(std::max(setup.x,1.f),2.f);`);
      replace(/Fvector4 s = ps_ssfx_ssr;/,'');
      replace(/RCache\.set_Element\(s_ssfx_ssr->E\[0\]\);/,String.raw`RCache.set_Element(s_ssfx_ssr->E[0]);
    if(adapted)RCache.set_c("gammaSSR",profile?1.f:0.f,ps_gamma_ssr.x,0.f,0.f);
    if(profile && primary)m_previous.set(Matrix_previous);`);
      replace(/HW\.pContext->CopyResource\(rt_ssfx->[^;]+;/,String.raw`if(GammaRainTiming::inspectSsr && !primary && profile)
        GammaRainTiming::sampleScopeSsr(rt_ssfx_temp2->pSurface,ScaleFactor,setup.z,gammaSsrDepth);
    if((GammaRainTiming::inspectSsr || GammaRainTiming::compareSsr) && primary && profile){
        u_setrt(rt_ssfx_temp,0,0,HW.pBaseZB);
        if(ScaleFactor>1.f)HW.pContext->RSSetViewports(1,&VP_Scaled);
        if(GammaRainTiming::compareSsr)RCache.set_c("gammaSSR",1.f,ps_gamma_ssr.x,1.f,0.f);
        else RCache.set_c("ssr_setup",setup.x,setup.y,0.f,setup.w);
        RCache.Render(D3DPT_TRIANGLELIST,Offset,0,4,0,2);
        if(GammaRainTiming::compareSsr){
            GammaRainTiming::compareHistory(rt_ssfx_temp->pSurface);
            RCache.set_c("gammaSSR",1.f,ps_gamma_ssr.x,0.f,0.f);
        }else GammaRainTiming::sampleSsr(rt_ssfx_temp2->pSurface,rt_ssfx_temp->pSurface,ScaleFactor,setup.z);
        u_setrt(rt_ssfx_temp2,0,0,HW.pBaseZB);
        if(ScaleFactor>1.f)HW.pContext->RSSetViewports(1,&VP_Scaled);
        RCache.set_c("ssr_setup",setup);
    }
    if(!profile || gammaSsrDepth){
        D3D11_BOX box={0,0,0,UINT(ceilf(scale_X)),UINT(ceilf(scale_Y)),1};
        HW.pContext->CopySubresourceRegion(rt_ssfx->pSurface,0,0,0,0,rt_ssfx_temp2->pSurface,0,&box);
    }`);
      replace(/if \(ps_ssfx_ssr\.y > 0\)/,'if (setup.y > 0)');
      replace(/else\s*\{\s*\/\/ NO BLUR/,'else if(!profile)\n    {\n        // NO BLUR');
      // Only the two spatial passes read this flag. The trace still uses setup.w for ray jitter.
      replace(/"blur_params", 1\.0, 0\.0, scale_X, scale_Y/, '"blur_params", profile?-1.f:1.f, 0.f, scale_X, scale_Y');
      replace(/"blur_params", 0\.0, 1\.0, w, h/, '"blur_params", 0.f, profile?-1.f:1.f, w, h');
      if(s.match(/"ssr_setup", ps_ssfx_ssr/g)?.length!==4)throw Error('Unexpected SSR constants');
      return s.replaceAll('"ssr_setup", ps_ssfx_ssr','"ssr_setup", setup');
    }]
  ]);
  patch(r4+'r4_rendertarget_phase_luminance.cpp',[
    [/void\s+CRenderTarget::phase_luminance\(\)\s*\{/,s=>s+
      '\n    extern ENGINE_API Fvector4 ps_gamma_eye;\n    extern ENGINE_API float ps_gamma_meter;\n    if(ps_gamma_eye.x>=0 && RImplementation.currentViewPort==SECONDARY_WEAPON_SCOPE)return;'],
    [/Device\.dwFrame%HW\.Caps\.iGPUNum;/,s=>'ps_gamma_eye.x>=0.f?0:'+s],
    [/Fvector3 tonemap_none, tonemap_full, tonemap_result;/,s=>
      'if(ps_gamma_eye.x>=0.f)tonemap_amount=ps_gamma_meter;\n        '+s]
  ]);
  patch(r4+'r4_rendertarget_phase_combine.cpp',[...targetProbes,
    [/if\( RImplementation\.o\.ssao_hdao && RImplementation\.o\.ssao_ultra\)[\s\S]*?(?=\/\/ Save previus and current matrices)/,s=>
      'if(ps_gamma_occlusion.x<0.f || RImplementation.currentViewPort!=MAIN_VIEWPORT){\n    '+s+'}\n    '],
    [/\/\*if \(RImplementation\.o\.ssfx_ao[\s\S]*?\*\//,()=>
      'if(ps_gamma_occlusion.x>0.f){ssfx_PrevPos_Requiered=true;phase_ssfx_ao();}'],
    // AXR clamps the AFR pool to at least two even on a single adapter.
    // Keep consecutive exposures in one chain. Seed the legacy chains on release.
    [/t_LUM_src->surface_set\s*\(rt_LUM_pool\[gpu_id/,s=>
      'if(ps_gamma_eye.x>=0.f){gpu_id=0;gammaSingleEye=true;}\n'+
      '        else if(gammaSingleEye){\n'+
      '            for(u32 id=1;id<HW.Caps.iGPUNum;++id)\n'+
      '                HW.pContext->CopyResource(rt_LUM_pool[2*id]->pSurface,rt_LUM_pool[0]->pSurface);\n'+
      '            gammaSingleEye=false;\n        }\n        '+s],
    [/std::swap\s*\(rt_LUM_pool\[gpu_id\*2\+0\],rt_LUM_pool\[gpu_id\*2\+1\]\);/,s=>
      'if(ps_gamma_eye.x<0 || RImplementation.currentViewPort!=SECONDARY_WEAPON_SCOPE){\n'+
      '            if(GammaRainTiming::inspectEye && RImplementation.currentViewPort==MAIN_VIEWPORT)GammaRainTiming::sampleEye(rt_LUM_pool[gpu_id*2+1]->pSurface);\n            '+s+'\n        }'],
    // In managed R4 sessions both AA variants sample the atlas during combine.
    [/if \(ps_r4_shaders_flags\.test\(R4FLAG_SS_LUT\)\)\s*phase_lut\(\);/,()=>
      'if (ps_r4_shaders_flags.test(R4FLAG_SS_LUT) && !strstr(Core.Params,"-gamma_gre") && !strstr(Core.Params,"-gamma_weather")) phase_lut();'],
    // surface_get adds a COM reference. These targets already own pSurface.
    [/HW\.pContext->CopyResource\(rt_Generic_temp->pTexture->surface_get\(\), rt_Generic_0->pTexture->surface_get\(\)\);/,()=> 'HW.pContext->CopyResource(rt_Generic_temp->pSurface, rt_Generic_0->pSurface);'],
    [/HW\.pContext->CopyResource\(rt_Generic_temp->pTexture->surface_get\(\), rt_Generic_0_r->pTexture->surface_get\(\)\);/,()=> 'HW.pContext->CopyResource(rt_Generic_temp->pSurface, rt_Generic_0_r->pSurface);'],
    [/#include "..\/..\/xrEngine\/environment.h"/,s=>s+'\nnamespace GammaRainTiming {extern const bool timeSsr,inspectEye;void sampleEye(ID3D11Texture2D*);void startSsr(bool,bool);void endSsr();}'],
    [/if \(RImplementation\.o\.ssfx_ssr\)\s*\{\s*phase_ssfx_ssr\(\);/,()=>String.raw`const bool sharedDepth=ssfx_PrevPos_Requiered;
   if (RImplementation.o.ssfx_ssr)
   {
       extern ENGINE_API Fvector4 ps_gamma_wet_shape;
       const bool timing=GammaRainTiming::timeSsr && RImplementation.currentViewPort==MAIN_VIEWPORT && ps_gamma_wet_shape.x>.5f;
       if(timing)GammaRainTiming::startSsr(false,false);
       phase_ssfx_ssr();
       if(timing)GammaRainTiming::endSsr();
       ssfx_PrevPos_Requiered |= gammaSsrDepth;`],
    [/HW\.pContext->CopyResource\(rt_ssfx_prevPos->pTexture->surface_get\(\), rt_Position->pTexture->surface_get\(\)\);/,()=> String.raw`{
           const bool measureCopy=GammaRainTiming::timeSsr && RImplementation.currentViewPort==MAIN_VIEWPORT && gammaSsrDepth;
           if(measureCopy)GammaRainTiming::startSsr(true,sharedDepth);
           HW.pContext->CopyResource(rt_ssfx_prevPos->pSurface, rt_Position->pSurface);
           if(measureCopy)GammaRainTiming::endSsr();
       }`],
    [/if \(RImplementation\.m_bMakeAsyncSS\)\s*\{/,s=>s+'\n        if(!GammaEnsureTargets())return;'],
    [/hr = HW\.m_pSwapChain->GetBuffer\([^;]+;\s*HW\.pContext->CopyResource\( t_ss_async, pBuffer \);/,()=> 'extern HRESULT GammaBackBuffer(ID3D11Texture2D**);\n        hr=GammaBackBuffer(&pBuffer);\n        if(SUCCEEDED(hr)){HW.pContext->CopyResource(t_ss_async,pBuffer);pBuffer->Release();}'],
    [/#include "..\/..\/xrEngine\/environment.h"/,s=>s+'\n#include "GammaAirBindR4.inl"\n#include "GammaPostHostR4.inl"\nvoid GammaReleasePost(){GammaPostR4::release();GammaLightR4::release();}'],
    [/if \(ps_r2_ls_flags\.test\(R2FLAG_DOF\)\)\s*phase_dof\(\);/,()=> 'if (!gammaLens && ps_r2_ls_flags.test(R2FLAG_DOF)) phase_dof();'],
    [/vDofKernel\.mul\(kernel_size\);/,s=>'if(gammaLens)kernel_size=0;\n        '+s],
    [/RCache\.set_c\s*\("ssao_kernel_size",\s*fSSAOKernelSize\s*\);/,s=>s+'\n        GammaPostR4::LightBinding gammaLight(rt_Position->pTexture->get_SRView(),rt_Accumulator->pTexture->get_SRView());'],
    [/RImplementation\.r_dsgraph_render_water\(\);/,s=>'{GammaPostR4::WaterBinding water;\n        '+s+'}'],
    [/phase_flares\(\);/,s=>s+'\n    if(!_menu_pp)GammaPostR4::combine(rt_Position?rt_Position->pTexture->get_SRView():nullptr);'],
    [/void\s+CRenderTarget::phase_combine\s*\(\s*\)\s*\{/,s=>s+'\n    GammaVolumeR4::SkyBinding gammaSky;\n    const bool gammaBelow=GammaAtlasR4::sheltered();\n    const bool gammaLens=GammaPlayActive&&g_pGameLevel&&RImplementation.currentViewPort==MAIN_VIEWPORT&&!RImplementation.o.dx10_msaa&&strstr(Core.Params,"-gamma_scatter")&&GammaPostR4::controlsDof();'],
    [/g_pGamePersistent->Environment\(\)\.RenderLast\(\);/,s=>'if(!gammaBelow) '+s],
    [/#include "..\/..\/xrEngine\/environment.h"/,s=>s+'\n#include "GammaShaftsR4.inl"'],
    [/if \(ps_r_sun_shafts > 0 && .*?R2SS_COMBINE_SUNSHAFTS\)\)/,()=>
      'GammaShaftsR4::report();\n        if (!gammaBelow && ps_r_sun_shafts > 0 && !m_bCubemapScreenshotInProcess && GammaShaftsR4::screen())'],
    [/if \(ps_r2_postscreen_flags\.test\(R2FLAG_RAIN_DROPS\)/,s=>s.replace('if (','if (!gammaBelow && ')],
    [/g_pGamePersistent->Environment\(\)\.RenderFlares\(\);/,s=>'if(!gammaBelow) '+s],
    [/RCache.set_Element\s*\(s_combine->E\[0\]\s*\);/,s=>'GammaVolumeR4::Binding gammaVolume;\n        '+s],
    ...['s_combine','s_combine_msaa\\[0\\]','s_combine_msaa\\[i\\]'].map(name=>[
      new RegExp('RCache\\.set_Element\\s*\\(\\s*'+name+'->E\\[0\\]\\s*\\);'),s=>s+'\n        bindGammaAir();'])
  ]);
}
