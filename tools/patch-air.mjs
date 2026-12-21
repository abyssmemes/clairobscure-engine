// Hook the legacy compilation units through stage.mjs so every edit is
// applied once to the pinned AXR sources, including in an incremental tree.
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
  patch('../Layers/xrRender/Blender_Recorder_StandartBinding.cpp',[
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
    [/r_Constant\("wind_params", &binder_wind_params\);/,s=>s+'\n#ifdef USE_DX11\n    r_Constant("gammaWeatherOptics", &gammaOptics);\n    r_Constant("gammaWetShape", &binder_gamma_wet_shape);\n    r_Constant("gammaWetResponse", &binder_gamma_wet_response);\n    r_Constant("gammaWetObjects", &binder_gamma_wet_objects);\n#endif']
  ]);
  patch(r4+'xrRender_R4.vcxproj',[
    [/[\s\S]+/,s=>s.replaceAll('d3dx11.lib;','')],
    [/<ClCompile Include="r4\.cpp" \/>/,s=>s+'\n    <ClCompile Include="GammaLightR4.cpp"><PrecompiledHeader>NotUsing</PrecompiledHeader><ExceptionHandling>Sync</ExceptionHandling></ClCompile>\n    <ClCompile Include="GammaPostR4.cpp"><PrecompiledHeader>NotUsing</PrecompiledHeader><ExceptionHandling>Sync</ExceptionHandling></ClCompile>\n    <ClCompile Include="GammaCloudsR4.cpp"><PrecompiledHeader>NotUsing</PrecompiledHeader><ExceptionHandling>Sync</ExceptionHandling></ClCompile>']
  ]);
  // Keep the original R4 resource creation sequence intact. The controller
  // and CPU post-process parameters are valid even without a raster pass.
  patch(r4+'r4_rendertarget.h',[
    [/float\s+param_color_map_(?:influence);\s*float\s+param_color_map_interpolate;/,()=>
      'float param_color_map_influence=0.f,param_color_map_interpolate=0.f;'],
    [/color_map_manager\.SetTextures\(tex0, tex1\);/,()=> 'gammaMaps[0]=tex0;gammaMaps[1]=tex1;if(gammaReady)color_map_manager.SetTextures(tex0,tex1);'],
    [/CRenderTarget\s*\(\);(?=\s*~CRenderTarget)/,s=>[
      'private:',
      '    bool gammaReady=false,gammaBuilding=false;',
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
  patch(r4+'r4_rendertarget_accum_direct.cpp',[
    [/#include "..\/..\/xrEngine\/environment.h"/,s=>s+'\n#include "GammaVolumeHostR4.inl"'],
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
  patch(r4+'r4_rendertarget_phase_combine.cpp',[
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
    [/if \(ps_r_sun_shafts > 0 &&/,s=>s.replace('if (','if (!gammaBelow && ')],
    [/if \(ps_r2_postscreen_flags\.test\(R2FLAG_RAIN_DROPS\)/,s=>s.replace('if (','if (!gammaBelow && ')],
    [/g_pGamePersistent->Environment\(\)\.RenderFlares\(\);/,s=>'if(!gammaBelow) '+s],
    [/RCache.set_Element\s*\(s_combine->E\[0\]\s*\);/,s=>'GammaVolumeR4::Binding gammaVolume;\n        '+s],
    ...['s_combine','s_combine_msaa\\[0\\]','s_combine_msaa\\[i\\]'].map(name=>[
      new RegExp('RCache\\.set_Element\\s*\\(\\s*'+name+'->E\\[0\\]\\s*\\);'),s=>s+'\n        bindGammaAir();'])
  ]);
}
