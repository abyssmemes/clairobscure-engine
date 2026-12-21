// Optional GRE measurements. Keep each weather sample with its timestamp pair.
// The Horizon timer polls completed slots without flushing or waiting for the GPU.
#include <wrl/client.h>
#include <unordered_map>
extern ENGINE_API Fvector4 ps_gamma_wet_shape;
namespace GammaRainTiming {
    using Microsoft::WRL::ComPtr;
    static void dx(HRESULT hr){CHK_DX(hr);}
    #include "GammaGpuBudget.inl"
    extern const bool enabled=wcsstr(GetCommandLineW(),L"--gre-rain-timing")!=nullptr;
    static GpuBudget timer;
    struct Tag {u32 frame; float rain,wet; int normals;};
    static Tag tags[8];
    static_assert(std::size(tags)==std::size(timer.ring));
    struct Selection {u32 frame;float range,edge;bool nearPass;};
    static auto& ground(){
        static std::unordered_map<const dxRender_Visual*,Selection> state;
        return state;
    }
    void release(){
        if(enabled){timer=GpuBudget{};ground().clear();}
    }
    // Track only a real terrain pair selected on consecutive frames. Changes
    // caused by moving the range slider or camera cuts don't count as walking.
    void terrain(dxRender_Visual* visual,bool nearPass,float edge,float range){
        auto matches=[&](int index,const char* name){
            auto& element=visual->shader->E[index];
            if(!element || !element->passes.size())return false;
            auto& ps=element->passes[0]->ps;
            return ps && ps->cName.size() && strstr(*ps->cName,name);
        };
        if(!matches(SE_R2_NORMAL_HQ,"deffer_terrain_high") ||
           !matches(SE_R2_NORMAL_LQ,"deffer_impl_flat"))return;
        auto& old=ground()[visual];
        if(old.frame+1==Device.dwFrame && old.range==range && old.nearPass!=nearPass &&
           fabsf(edge-old.edge)<.25f)
            Msg("* GRE wet LOD frame=%u range=%.4f edge=%.4f to=%.4f hq=%d",
                Device.dwFrame,range,old.edge,edge,int(nearPass));
        old={Device.dwFrame,range,edge,nearPass};
    }
    void normal(bool apply){
        if(timer.recording)tags[timer.slot].normals=apply?1:0;
    }
    static Tag completed;
    static bool valid;
    static void begin(){
        auto& tag=tags[timer.slot];
        const auto count=timer.samples;
        auto& env=g_pGamePersistent->Environment();
        Tag next{Device.dwFrame,env.CurrentEnv->rain_density,env.wetness_accum,-1};
        timer.begin(HW.pDevice,HW.pContext,true);
        valid=timer.samples!=count;
        if(valid)completed=tag;
        if(timer.recording)tag=next;
    }
    static void finish(){
        timer.finish(HW.pContext);
        if(valid)
            Msg("* GRE rain frame=%u rain=%.4f wet=%.4f ms=%.6f normals=%d",
                completed.frame,completed.rain,completed.wet,timer.lastMs,completed.normals);
    }
}
