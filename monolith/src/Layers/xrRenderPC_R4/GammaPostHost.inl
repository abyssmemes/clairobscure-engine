// Gamma-Ray post pass on the Modded Exes renderer. It runs on the finished
// frame after phase_pp and before the HUD.
#include "GammaPostR4.h"
extern Fvector4 ps_gamma_post;
extern ENGINE_API float psHUD_FOV;
static void GammaPostCombine(ref_rt& position){
    static Fvector4 applied={-1.f,-1.f,-1.f,-1.f};
    const Fvector4& o=ps_gamma_post;
    if(memcmp(&applied,&o,sizeof(o))){
        applied=o;
        const int options[4]={int(o.x),int(o.y),int(o.z),int(o.w)};
        char reply[512];
        if(!GammaPostR4::GammaHorizonOptionsV1(options,4,reply,sizeof(reply)))Msg("! r4_gamma_post: value out of range");
    }
    if(Device.m_SecondViewport.IsSVPFrame()||!g_pGameLevel||RImplementation.o.dx10_msaa||
       Device.mProject._11<=0||Device.mProject._22<=0)return;
    const auto& p=Device.vCameraPosition;
    const auto& f=Device.vCameraDirection;
    const auto& u=Device.vCameraTop;
    const auto& r=Device.vCameraRight;
    GammaPostR4::View view={{r.x,r.y,r.z,1.f/Device.mProject._11},{u.x,u.y,u.z,1.f/Device.mProject._22},
        {f.x,f.y,f.z,0},{p.x,p.y,p.z,0},{1,1,1,.35f},Device.fTimeDelta,0,0,Device.dwFrame,false};
    if(g_pGamePersistent->m_pGShaderConstants)
        view.aim=clampr(g_pGamePersistent->m_pGShaderConstants->hud_params.x,0.f,1.f);
    GammaPostR4::render(HW.pDevice,HW.pContext,HW.pBaseRT,position?position->pTexture->get_SRView():nullptr,view);
    // Report a refusal once per reason instead of failing silently.
    static int reported=0;
    const int state=GammaPostR4::state();
    if(state!=reported){reported=state;Msg("* Gamma post: state %d",state);}
}
