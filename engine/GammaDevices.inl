// Included in CustomDetector.cpp. See GammaDevices.h.
#include "GammaDevices.h"
#include "../xrEngine/camerabase.h"
#include "camerafirsteye.h"
#include "xr_level_controller.h"
#include "../Include/xrRender/Kinematics.h"
#include "../xrPhysics/PhysicsShell.h"


CFlashlight::CFlashlight()
{
    spot = ::Render->light_create();
    spot->set_shadow(true);
    omni = ::Render->light_create();
    omni->set_shadow(false);
    glow = ::Render->glow_create();
}
CFlashlight::~CFlashlight()
{
    spot.destroy();
    omni.destroy();
    glow.destroy();
}
void CFlashlight::Load(LPCSTR section)
{
    inherited::Load(section);
    lightSection = READ_IF_EXISTS(pSettings, r_string, section, "light_section", "torch_definition");
}
BOOL CFlashlight::net_Spawn(CSE_Abstract* data)
{
    if (!inherited::net_Spawn(data)) return FALSE;
    const auto* s = *lightSection;
    animator = defaultAnimator = LALib.FindItem(pSettings->r_string(s, "color_animator"));
    color = pSettings->r_fcolor(s, "color_r2");
    omniColor = pSettings->r_fcolor(s, "omni_color_r2");
    brightness = color.intensity();
    const bool hud = !!READ_IF_EXISTS(pSettings, r_bool, s, "hud_mode", FALSE);
    spot->set_type(IRender_Light::LT(READ_IF_EXISTS(pSettings, r_u8, s, "type", 2)));
    spot->set_color(color);
    spot->set_range(pSettings->r_float(s, "range_r2"));
    spot->set_cone(deg2rad(pSettings->r_float(s, "spot_angle")));
    spot->set_texture(READ_IF_EXISTS(pSettings, r_string, s, "spot_texture", nullptr));
    spot->set_hud_mode(hud);
    spot->set_volumetric(!!READ_IF_EXISTS(pSettings, r_bool, s, "volumetric", FALSE));
    spot->set_volumetric_quality(READ_IF_EXISTS(pSettings, r_float, s, "volumetric_quality", 1.f));
    spot->set_volumetric_intensity(READ_IF_EXISTS(pSettings, r_float, s, "volumetric_intensity", 1.f));
    spot->set_volumetric_distance(READ_IF_EXISTS(pSettings, r_float, s, "volumetric_distance", 1.f));
    omni->set_type(IRender_Light::LT(READ_IF_EXISTS(pSettings, r_u8, s, "omni_type", 1)));
    omni->set_color(omniColor);
    omni->set_range(pSettings->r_float(s, "omni_range_r2"));
    omni->set_hud_mode(hud);
    glow->set_texture(pSettings->r_string(s, "glow_texture"));
    glow->set_color(color);
    glow->set_radius(pSettings->r_float(s, "glow_radius"));
    return TRUE;
}
void CFlashlight::switchLight(bool on)
{
    if (lit == on) return;
    lit = on;
    spot->set_active(on);
    omni->set_active(on);
    glow->set_active(on);
}
void CFlashlight::UpdateCL()
{
    inherited::UpdateCL();
    if (!IsWorking() || !charged() || !HudItemData()) {
        switchLight(false);
        return;
    }
    if (flicker && Device.fTimeGlobal - flickerTime >= flickerDelay) {
        flickerTime = Device.fTimeGlobal;
        if (::Random.randI(1, 101) >= flickerChance) flickerOn = !flickerOn;
    }
    switchLight(!flicker || flickerOn);

    firedeps fire;
    HudItemData()->setup_firedeps(fire);
    const Fvector& direction = fire.m_FireParticlesXForm.k;
    spot->set_position(fire.vLastFP);
    omni->set_position(fire.vLastFP);
    glow->set_position(fire.vLastFP);
    spot->set_rotation(direction, fire.m_FireParticlesXForm.i);
    omni->set_rotation(direction, fire.m_FireParticlesXForm.i);
    glow->set_direction(direction);
    if (!animator) return;
    int frame;
    // The library item is shared, so scale time instead of its frame rate.
    const u32 value = animator->CalculateBGR(rate > 0.f ? Device.fTimeGlobal * rate / animator->fFPS : Device.fTimeGlobal, frame);
    Fcolor current;
    current.set(float(color_get_B(value)), float(color_get_G(value)), float(color_get_R(value)), 1.f);
    current.mul_rgb(brightness / 255.f);
    spot->set_color(current);
    omni->set_color(current);
    glow->set_color(current);
}
void CFlashlight::OnH_B_Independent(bool destroy)
{
    inherited::OnH_B_Independent(destroy);
    switchLight(false);
}
void CFlashlight::OnMoveToRuck(const SInvItemPlace& previous)
{
    inherited::OnMoveToRuck(previous);
    switchLight(false);
}
void CFlashlight::setAnimator(LPCSTR name, bool enableFlicker, int chance, float delay, float framerate)
{
    animator = LALib.FindItem(name);
    rate = framerate;
    flicker = enableFlicker;
    flickerChance = chance;
    flickerDelay = delay;
    flickerTime = Device.fTimeGlobal;
}
void CFlashlight::resetAnimator()
{
    animator = defaultAnimator;
    rate = 0.f;
    flicker = false;
    flickerOn = true;
    spot->set_color(color);
    omni->set_color(omniColor);
    glow->set_color(color);
}

void CGammaBackpack::Load(LPCSTR section)
{
    inherited::Load(section);
    m_bAutoCrouch = false;
    m_flags.set(FUsingCondition, READ_IF_EXISTS(pSettings, r_bool, section, "use_condition", TRUE));
}

CHolderEntityObject::CHolderEntityObject()
{
    camera = xr_new<CCameraFirstEye>(this, CCameraBase::flRelativeLink | CCameraBase::flPositionRigid | CCameraBase::flDirectionRigid);
    camera->Load("holder_entity_object_cam");
}
CHolderEntityObject::~CHolderEntityObject() { xr_delete(camera); }
void CHolderEntityObject::Load(LPCSTR section)
{
    inherited::Load(section);
    weaponAllowed = !!pSettings->r_bool(section, "allow_weapon");
    m_bExitLocked = !!pSettings->r_bool(section, "lock_exit");
    m_bEnterLocked = !!pSettings->r_bool(section, "lock_enter");
    const Fvector zero = Fvector().set(0.f, 0.f, 0.f);
    exitPosition = READ_IF_EXISTS(pSettings, r_fvector3, section, "exit_pos", zero);
    cameraPosition = READ_IF_EXISTS(pSettings, r_fvector3, section, "camera_pos", zero);
    cameraAngle = READ_IF_EXISTS(pSettings, r_fvector3, section, "camera_angle", zero);
}
BOOL CHolderEntityObject::net_Spawn(CSE_Abstract* data)
{
    if (!inherited::net_Spawn(data)) return FALSE;
    U16Vec fixed;
    fixed.push_back(smart_cast<IKinematics*>(Visual())->LL_GetBoneRoot());
    PPhysicsShell() = P_build_Shell(this, false, fixed);
    processing_activate();
    setVisible(TRUE);
    setEnabled(TRUE);
    return TRUE;
}
void CHolderEntityObject::net_Destroy()
{
    inherited::net_Destroy();
    processing_deactivate();
}
void CHolderEntityObject::UpdateCL()
{
    inherited::UpdateCL();
    if (!OwnerActor() || !OwnerActor()->IsMyCamera()) return;
    cam_Update(Device.fTimeDelta, g_fov);
    OwnerActor()->Cameras().UpdateFromCamera(camera);
    OwnerActor()->Cameras().ApplyDevice(VIEWPORT_NEAR);
}
void CHolderEntityObject::Hit(SHit* hit)
{
    if (!Owner()) inherited::Hit(hit);
}
void CHolderEntityObject::cam_Update(float, float fov)
{
    Fvector position;
    XFORM().transform_tiny(position, cameraPosition);
    if (OwnerActor()) {
        OwnerActor()->Orientation().yaw = -camera->yaw;
        OwnerActor()->Orientation().pitch = -camera->pitch;
    }
    camera->f_fov = fov;
    camera->Update(position, cameraAngle);
    Level().Cameras().UpdateFromCamera(camera);
}
bool CHolderEntityObject::attach_Actor(CGameObject* actor)
{
    CHolderCustom::attach_Actor(actor);
    m_pPhysicsShell->EnabledCallbacks(FALSE);
    return true;
}
void CHolderEntityObject::detach_Actor()
{
    CHolderCustom::detach_Actor();
    m_pPhysicsShell->EnabledCallbacks(TRUE);
}
void CHolderEntityObject::OnMouseMove(int dx, int dy)
{
    if (Remote()) return;
    const float scale = camera->f_fov / g_fov * psMouseSens * psMouseSensScale / 50.f;
    if (dx) camera->Move(dx < 0 ? kLEFT : kRIGHT, _abs(float(dx) * scale));
    if (dy) {
        const float d = (psMouseInvert.test(1) ? -1.f : 1.f) * float(dy) * scale * 3.f / 4.f;
        camera->Move(d > 0.f ? kUP : kDOWN, _abs(d));
    }
}
