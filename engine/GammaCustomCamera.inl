// Included in xrGame/level_script.cpp. Monolith's scripted first-person camera
// (level.set_cam_custom_position_direction) over the existing camera manager.
#include "Actor.h"
#include "ActorEffector.h"
// Own id: AXR scripts and effects already use the ids up to cefNext+21.
static const ECamEffectorType GammaCustomCameraId = (ECamEffectorType)(cefNext + 32);
class GammaCustomCamera : public CEffectorCam
{
    static void follow(Fvector& current, const Fvector& target, u32 steps)
    {
        if (steps <= 1 || (fis_zero(current.x) && fis_zero(current.y) && fis_zero(current.z))) {
            current = target;
            return;
        }
        const float alpha = _min(1.f, 2.f / float(steps + 1) * float(Device.dwTimeDelta) / float(steps));
        current.mad(current, Fvector().sub(target, current), alpha);
    }
public:
    // The camera manager owns and deletes the effector, also together with the actor.
    static GammaCustomCamera* active;
    Fvector position{}, hpb{};
    Fvector up{}, forward{}, eye{};
    u32 smoothing = 1;
    bool showHud = false;
    bool finished = false;
    GammaCustomCamera() : CEffectorCam(GammaCustomCameraId, float(INT_MAX)) { active = this; }
    virtual ~GammaCustomCamera() { if (active == this) active = nullptr; }
    virtual BOOL Valid() { return !finished; }
    virtual BOOL ProcessCam(SCamEffectorInfo& info, float = 1.f)
    {
        Fmatrix target;
        target.setHPB(hpb.x, hpb.y, hpb.z);
        follow(up, target.j, smoothing);
        follow(forward, target.k, smoothing);
        follow(eye, position, smoothing);
        info.n = up;
        info.d = forward;
        info.p = eye;
        return TRUE;
    }
};
GammaCustomCamera* GammaCustomCamera::active = nullptr;

bool GammaCustomCameraHidesHud()
{
    const GammaCustomCamera* camera = GammaCustomCamera::active;
    return camera && !camera->finished && !camera->showHud;
}
// An effector still queued when its level ends is never handed to a manager.
void GammaReleaseCustomCamera() { GammaCustomCamera::active = nullptr; }

static void GammaSetCustomCamera(Fvector& position, Fvector& hpb, u32 smoothing, bool showHud, bool hudAffect)
{
    CActor* actor = Actor();
    if (!actor) return;
    if (!GammaCustomCamera::active) actor->Cameras().AddCamEffector(xr_new<GammaCustomCamera>());
    GammaCustomCamera* camera = GammaCustomCamera::active;
    camera->finished = false;
    camera->position = position;
    camera->hpb = hpb;
    camera->smoothing = smoothing;
    camera->showHud = showHud;
    camera->SetHudAffect(hudAffect);
}
static void GammaSetCustomCamera4(Fvector& p, Fvector& d, u32 smoothing, bool showHud) { GammaSetCustomCamera(p, d, smoothing, showHud, false); }
static void GammaSetCustomCamera3(Fvector& p, Fvector& d, u32 smoothing) { GammaSetCustomCamera(p, d, smoothing, false, false); }
static void GammaSetCustomCamera2(Fvector& p, Fvector& d) { GammaSetCustomCamera(p, d, 1, false, false); }
static void GammaRemoveCustomCamera()
{
    if (!GammaCustomCamera::active) return;
    // The manager adds effectors at the end of its update. One removed before
    // that is dropped by Valid on the next update.
    GammaCustomCamera::active->finished = true;
    if (CActor* actor = Actor()) actor->Cameras().RemoveCamEffector(GammaCustomCameraId);
}
static void GammaRegisterCustomCamera(lua_State* L)
{
    using namespace luabind;
    module(L, "level")[
        def("set_cam_custom_position_direction", &GammaSetCustomCamera),
        def("set_cam_custom_position_direction", &GammaSetCustomCamera4),
        def("set_cam_custom_position_direction", &GammaSetCustomCamera3),
        def("set_cam_custom_position_direction", &GammaSetCustomCamera2),
        def("remove_cam_custom_position_direction", &GammaRemoveCustomCamera)
    ];
}
