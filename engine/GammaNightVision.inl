// Preserve the lifetime of a scripted PPE even when R4 resets the stock
// helmet contribution at the end of its combine pass.
namespace {
CActor* gammaNightOwner=nullptr;
float gammaNightFactor=0.f;
void gammaClearNight(CActor* actor)
{
    if(!actor || actor!=gammaNightOwner)return;
    if(g_pGamePersistent && g_pGamePersistent->devices_shader_data.nightvision_lum_factor==gammaNightFactor)
        g_pGamePersistent->devices_shader_data.nightvision_lum_factor=0.f;
    gammaNightOwner=nullptr;
    gammaNightFactor=0.f;
}
}
void GammaSetNightFactor(float factor)
{
    if(!g_pGamePersistent || !_valid(factor))return;
    gammaClearNight(gammaNightOwner);
    if(factor==0.f || !Actor())return;
    gammaNightOwner=Actor();
    gammaNightFactor=factor;
    g_pGamePersistent->devices_shader_data.nightvision_lum_factor=factor;
}
