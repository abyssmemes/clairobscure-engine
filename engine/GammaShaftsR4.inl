#pragma once
extern ENGINE_API Fvector4 ps_gamma_shafts;
namespace GammaShaftsR4 {
// Keep runtime settings local to each draw. GRE must never rewrite user.ltx.
inline bool managed(){return ps_gamma_shafts.x>0.f && RImplementation.currentViewPort==MAIN_VIEWPORT;}
inline u32 mode(){
    if(!managed())return ps_sunshafts_mode;
    switch(int(ps_gamma_shafts.x)){
        case 1:return R2SS_SCREEN_SPACE;
        case 2:return R2SS_VOLUMETRIC;
        default:return R2SS_COMBINE_SUNSHAFTS;
    }
}
inline bool volume(){return mode()!=R2SS_SCREEN_SPACE;}
inline bool screen(){
    if(mode()==R2SS_VOLUMETRIC)return false;
    const auto& env=*g_pGamePersistent->Environment().CurrentEnv;
    // No visible source behind the camera. Avoid profiling a full-screen
    // mask, three blurs and blend when their contribution would be zero.
    return env.m_fSunShaftsIntensity>.0001f &&
        Device.vCameraDirection.dotproduct(env.sun_dir)<-.001f;
}
inline float share(bool volume){
    // The two terms represent the same light. Only split authored combined profiles.
    return managed() && mode()==R2SS_COMBINE_SUNSHAFTS ? (volume?.7f:.3f) : 1.f;
}
inline void bindOptics(){
    if(!managed()){
        RCache.set_c("gammaShaftOptics",0.f,0.f,0.f,0.f);
        return;
    }
    const auto& env=*g_pGamePersistent->Environment().CurrentEnv;
    const float mist=clampr(env.fog_density,0.f,1.f);
    const float cloud=clampr(env.clouds_color.w,0.f,1.f);
    RCache.set_c("gammaShaftOptics",1.f,.012f+.036f*mist,(.43f+.32f*mist)*(1.f-.8f*cloud),0.f);
}
inline void report(){
    static Fvector4 last={-1.f,-1.f,-1.f,-1.f};
    const auto& v=ps_gamma_shafts;
    if(v.x==last.x&&v.y==last.y&&v.z==last.z&&v.w==last.w)return;
    last=v;
    if(managed())Msg("* Gamma shafts: mode %.0f strength %.2f length %.2f radius %.2f",v.x,v.w,v.y,v.z);
}
}
namespace GammaRainTiming {
    extern const bool inspectShafts;
    void shafts(ID3D11Texture2D*,bool);
}
