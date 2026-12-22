// Included in level_script.cpp before CLevel::script_register. Port of the
// Monolith functions for screen projection, map spots and weather values.
#include <DirectXMath.h>
#include "../Include/xrAPI/xrAPI.h"
#include "GammaScriptLight.h"
#include "../xrEngine/xr_efflensflare.h"
#include "../xrEngine/thunderbolt.h"
#include "../xrEngine/xr_input.h"
#include "UICursor.h"
#include "string_table.h"
#include "ui/UIWindow.h"
#include <shellapi.h>
extern ENGINE_API Fvector4 GammaWeatherBoost[7];
extern ENGINE_API float psHUD_FOV;
namespace GammaWorldLua {
static Fmatrix hudTransform()
{
    Fmatrix projection, result;
    projection.build_projection(psHUD_FOV, Device.fASPECT, HUD_VIEWPORT_NEAR, g_pGamePersistent->Environment().CurrentEnv->far_plane);
    return result.mul(projection, Device.mView);
}
static Fvector2 toUi(Fvector position, bool hud, bool offscreen)
{
    const Fmatrix m = hud ? hudTransform() : Device.mFullTransform;
    const float w = m._14 * position.x + m._24 * position.y + m._34 * position.z + m._44;
    const float x = (m._11 * position.x + m._21 * position.y + m._31 * position.z + m._41) / w;
    const float y = (m._12 * position.x + m._22 * position.y + m._32 * position.z + m._42) / w;
    const float z = (m._13 * position.x + m._23 * position.y + m._33 * position.z + m._43) / w;
    if (!offscreen && (z < 0.f || w < 0.f || _abs(x) > 1.f || _abs(y) > 1.f)) return Fvector2().set(-9999.f, 0.f);
    return Fvector2().set((1.f + x) * .5f * UI_BASE_WIDTH, (1.f - y) * .5f * UI_BASE_HEIGHT);
}
static void pick(float x, float y, bool offscreen, Fvector& result, u16& id)
{
    using namespace DirectX;
    result.set(0, 0, 0);
    id = u16(-1);
    if (!offscreen && (x < 0.f || x > UI_BASE_WIDTH || y < 0.f || y > UI_BASE_HEIGHT)) return;
    const auto inverse = XMMatrixInverse(nullptr, XMLoadFloat4x4(reinterpret_cast<const XMFLOAT4X4*>(&Device.mFullTransform)));
    XMFLOAT3 far_;
    XMStoreFloat3(&far_, XMVector3TransformCoord(XMVectorSet(2.f * x / UI_BASE_WIDTH - 1.f, 1.f - 2.f * y / UI_BASE_HEIGHT, 1.f, 1.f), inverse));
    result.set(far_.x, far_.y, far_.z);
    Fvector start = Device.vCameraPosition, direction;
    direction.sub(result, start).normalize();
    start.mad(direction, VIEWPORT_NEAR);
    collide::rq_result hit;
    if (!Level().ObjectSpace.RayPick(start, direction, g_pGamePersistent->Environment().CurrentEnv->far_plane, collide::rqtBoth, hit, Actor())) return;
    result.mad(start, direction, hit.range);
    if (auto* object = smart_cast<CGameObject*>(hit.O)) id = object->ID();
}
static Fvector targetPosition()
{
    const auto& hit = HUD().GetCurrentRayQuery();
    return Fvector().mad(Device.vCameraPosition, Device.vCameraDirection, hit.range);
}
static CScriptGameObject* noObject(const luabind::object&)
{
    Msg("! GRE level.object_by_id called without an id");
    return nullptr;
}
static float cameraEffect(LPCSTR file, int id, bool cyclic, LPCSTR done, float fov, bool hud, float power)
{
    auto* effect = xr_new<CAnimatorCamEffectorScriptCB>(done);
    if (!fis_zero(fov)) { effect->m_bAbsolutePositioning = true; effect->m_fov = fov; }
    if (!fis_zero(power)) effect->gammaPower = power;
    effect->SetHudAffect(hud);
    effect->SetType(ECamEffectorType(id));
    effect->SetCyclic(cyclic);
    effect->Start(file);
    Actor()->Cameras().AddCamEffector(effect);
    return effect->GetAnimatorLength();
}
static float rainVolume()
{
    auto* rain = g_pGamePersistent->Environment().eff_Rain;
    return rain && rain->gammaAmbient()._feedback() ? rain->gammaAmbient().get_params()->volume : 0.f;
}
static void prefetchModel(LPCSTR name)
{
    // Keep one instance in the pool, as the renderer's own prefetch does.
    if (IRenderVisual* visual = ::Render->model_Create(name)) ::Render->model_Delete(visual, FALSE);
}
static LPCSTR resolutions()
{
    static xr_string result;
    result.clear();
    for (const xr_token* mode = vid_mode_token; mode; ++mode) {
        if (!mode->name) break;
        if (!result.empty()) result += ',';
        result += mode->name;
    }
    return result.c_str();
}

static void removeSpots(u16 id) { Level().MapManager().RemoveMapLocationByObjectID(id); }
static CUIStatic* spot(u16 id, LPCSTR type)
{
    auto* location = Level().MapManager().GetMapLocation(type, id);
    return location ? location->gammaLevelSpot() : nullptr;
}
static CUIStatic* minimapSpot(u16 id, LPCSTR type)
{
    auto* location = Level().MapManager().GetMapLocation(type, id);
    return location ? location->gammaMiniMapSpot() : nullptr;
}
static luabind::object spots(u16 id)
{
    auto* L = ai().script_engine().lua();
    auto result = luabind::newtable(L);
    int index = 0;
    for (auto& entry : Level().MapManager().Locations()) {
        if (entry.object_id != id) continue;
        auto row = luabind::newtable(L);
        row["spot_type"] = entry.spot_type.c_str();
        row["text"] = entry.location->GetHint();
        result[++index] = row;
    }
    return result;
}

static CEnvironment& environment() { return g_pGamePersistent->Environment(); }
template <typename Visit> static bool number(LPCSTR name, Visit visit)
{
    auto& e = *environment().CurrentEnv;
    const std::pair<LPCSTR, float*> values[] = {
        {"sky_rotation", &e.sky_rotation}, {"far_plane", &e.far_plane}, {"fog_density", &e.fog_density}, {"fog_distance", &e.fog_distance},
        {"rain_density", &e.rain_density}, {"thunderbolt_period", &e.bolt_period}, {"thunderbolt_duration", &e.bolt_duration},
        {"wind_velocity", &e.wind_velocity}, {"wind_direction", &e.wind_direction}, {"sun_shafts_intensity", &e.m_fSunShaftsIntensity},
        {"water_intensity", &e.m_fWaterIntensity}, {"tree_amplitude_intensity", &e.m_fTreeAmplitudeIntensity},
        {"bloom_threshold", &e.bloom_threshold}, {"bloom_exposure", &e.bloom_exposure}, {"bloom_sky_intensity", &e.bloom_sky_intensity}};
    for (const auto& value : values) if (!xr_strcmp(name, value.first)) { visit(*value.second); return true; }
    return false;
}
static float getNumber(LPCSTR name) { float result = 0.f; number(name, [&](float& value) { result = value; }); return result; }
static void setNumber(LPCSTR name, float value)
{
    auto& e = *environment().CurrentEnv;
    if (!xr_strcmp(name, "far_plane")) value *= psVisDistance;
    else if (!xr_strcmp(name, "wind_direction")) value = deg2rad(value);
    else if (!xr_strcmp(name, "bloom_threshold")) clamp(value, 1.f, 10.f);
    else if (!xr_strcmp(name, "fog_distance")) clamp(value, 1.f, e.far_plane - 10.f);
    else if (!xr_strcmp(name, "sun_shafts_intensity")) clamp(value, 0.f, 1.f);
    if (!number(name, [&](float& target) { target = value; })) {
        Msg("! GRE weather.set_value_numric: unknown value [%s]", name);
        return;
    }
    e.fog_near = (1.f - e.fog_density) * .85f * e.fog_distance;
    e.fog_far = .99f * e.fog_distance;
}
static Fvector3* color(LPCSTR name)
{
    auto& e = *environment().CurrentEnv;
    const std::pair<LPCSTR, Fvector3*> values[] = {
        {"sky_color", &e.sky_color}, {"fog_color", &e.fog_color}, {"rain_color", &e.rain_color}, {"ambient_color", &e.ambient},
        {"sun_color", &e.sun_color}, {"sun_dir", &e.sun_dir}};
    for (const auto& value : values) if (!xr_strcmp(name, value.first)) return value.second;
    return nullptr;
}
static Fvector4* wideColor(LPCSTR name)
{
    auto& e = *environment().CurrentEnv;
    return !xr_strcmp(name, "clouds_color") ? &e.clouds_color : !xr_strcmp(name, "hemisphere_color") ? &e.hemi_color : nullptr;
}
static Fvector3 getVector(LPCSTR name)
{
    if (const auto* value = color(name)) return *value;
    if (const auto* value = wideColor(name)) return Fvector3().set(value->x, value->y, value->z);
    return Fvector3().set(0, 0, 0);
}
static void setVector4(LPCSTR name, float x, float y, float z, float w)
{
    if (auto* value = color(name)) value->set(x, y, z);
    else if (auto* wide = wideColor(name)) wide->set(x, y, z, w);
    else Msg("! GRE weather.set_value_vector: unknown value [%s]", name);
}
static void setVector(LPCSTR name, float x, float y, float z) { setVector4(name, x, y, z, 0.f); }
static LPCSTR getString(LPCSTR name)
{
    auto& e = *environment().CurrentEnv;
    const std::pair<LPCSTR, const shared_str*> values[] = {{"clouds_texture", &e.clouds_texture_name}, {"sky_texture", &e.sky_texture_name},
        {"sun", &e.lens_flare_id}, {"thunderbolt_collection", &e.tb_id}};
    for (const auto& value : values) if (!xr_strcmp(name, value.first)) return value.second->c_str();
    if (!xr_strcmp(name, "ambient") && e.env_ambient) return e.env_ambient->name().c_str();
    return "";
}
static void setString(LPCSTR name, LPCSTR value)
{
    auto& env = environment();
    auto& e = *env.CurrentEnv;
    if (!xr_strcmp(name, "clouds_texture") || !xr_strcmp(name, "sky_texture")) {
        const bool sky = *name == 's';
        shared_str& texture = sky ? e.sky_texture_name : e.clouds_texture_name;
        if (texture == value) return;
        e.m_pDescriptor->OnDeviceDestroy();
        texture = value;
        if (sky) {
            string_path small_;
            strconcat(sizeof(small_), small_, value, "#small");
            e.sky_texture_env_name = small_;
        }
        e.m_pDescriptor->OnDeviceCreate(e);
    }
    else if (!xr_strcmp(name, "sun")) e.lens_flare_id = env.eff_LensFlare->AppendDef(env, env.m_suns_config, value);
    else if (!xr_strcmp(name, "thunderbolt_collection"))
        e.tb_id = env.eff_Thunderbolt->AppendDef(env, env.m_thunderbolt_collections_config, env.m_thunderbolts_config, value);
    else if (!xr_strcmp(name, "ambient")) e.env_ambient = env.AppendEnvAmb(value);
    else Msg("! GRE weather.set_value_string: unknown value [%s]", name);
}
static void pauseWeather(bool value) { environment().m_paused = value; }
static bool weatherPaused() { return environment().m_paused; }
static void boost(LPCSTR name, float value)
{
    const LPCSTR names[] = {"ambient_color", "hemisphere_color", "fog_color", "rain_color", "sky_color", "clouds_color", "sun_color"};
    for (u32 i = 0; i < 7; ++i) if (!xr_strcmp(name, names[i])) { GammaWeatherBoost[i].set(value, value, value, 0.f); return; }
    Msg("! GRE weather.boost_value: unknown value [%s]", name);
}
static void boostReset() { for (auto& value : GammaWeatherBoost) value.set(0, 0, 0, 0); }

static BOOL keyState(int key) { return pInput->iGetAsyncKeyState(key); }
static Fvector2 cursor() { return GetUICursor().GetCursorPosition(); }
static void setCursor(Fvector2& position) { GetUICursor().SetUICursorPosition(position); }
static bool fitInRect(CUIWindow* window, Frect bounds, float border, float dx) { return fit_in_rect(window, bounds, border, dx); }
static luabind::object stringTable()
{
    auto result = luabind::newtable(ai().script_engine().lua());
    if (const auto* data = CStringTable::gammaData())
        for (const auto& entry : data->m_StringTable) result[entry.first.c_str()] = entry.second.c_str();
    return result;
}
static void originalsLink()
{
    ShellExecuteA(nullptr, "open", "https://www.stalker-game.com/en/available-on", nullptr, nullptr, SW_SHOWNORMAL);
}
}
void gammaHudToWorld(Fvector& position)
{
    Fmatrix projection, inverse;
    projection.build_projection(psHUD_FOV, Device.fASPECT, HUD_VIEWPORT_NEAR, g_pGamePersistent->Environment().CurrentEnv->far_plane);
    // Move the point from the narrow HUD projection to the same screen place
    // and depth under the world projection.
    Device.mView.transform_tiny(position);
    position.x *= projection._11 / Device.mProject._11;
    position.y *= projection._22 / Device.mProject._22;
    inverse.invert(Device.mView);
    inverse.transform_tiny(position);
}
namespace GammaWorldLua {

static void expose(lua_State* L)
{
    module(L)[
        def("key_state", &keyState),
        def("GetCursorPosition", &cursor),
        def("SetCursorPosition", &setCursor),
        def("FitInRect", &fitInRect),
        def("get_string_table", &stringTable)
    ];
    GammaScriptLight::expose(L);
    module(L, "level")[
        def("get_target_pos", &targetPosition),
        def("object_by_id", &noObject),
        def("add_cam_effector", +[](LPCSTR file, int id, bool cyclic, LPCSTR done, float fov) { return cameraEffect(file, id, cyclic, done, fov, true, 0.f); }),
        def("add_cam_effector", +[](LPCSTR file, int id, bool cyclic, LPCSTR done, float fov, bool hud) { return cameraEffect(file, id, cyclic, done, fov, hud, 0.f); }),
        def("add_cam_effector", &cameraEffect),
        def("get_rain_volume", &rainVolume),
        def("map_remove_all_object_spots", &removeSpots),
        def("map_get_object_spot_static", &spot),
        def("map_get_object_minimap_spot_static", &minimapSpot),
        def("map_get_object_spots_by_id", &spots)
    ];
    module(L, "game")[
        def("world2ui", +[](Fvector position) { return toUi(position, false, false); }),
        def("world2ui", +[](Fvector position, bool hud) { return toUi(position, hud, false); }),
        def("world2ui", &toUi),
        def("ui2world", +[](Fvector2 at, Fvector& result, u16& id) { pick(at.x, at.y, false, result, id); }, pure_out_value<2>() + pure_out_value<3>()),
        def("ui2world", +[](Fvector& at, Fvector& result, u16& id) { pick(at.x, at.y, false, result, id); }, pure_out_value<2>() + pure_out_value<3>()),
        def("ui2world_offscreen", +[](Fvector2 at, Fvector& result, u16& id) { pick(at.x, at.y, true, result, id); }, pure_out_value<2>() + pure_out_value<3>()),
        def("ui2world_offscreen", +[](Fvector& at, Fvector& result, u16& id) { pick(at.x, at.y, true, result, id); }, pure_out_value<2>() + pure_out_value<3>()),
        def("prefetch_model", &prefetchModel),
        def("get_resolutions", &resolutions),
        def("open_originals_link", &originalsLink)
    ];
    module(L, "weather")[
        def("get_value_numric", &getNumber),
        def("get_value_vector", &getVector),
        def("get_value_string", &getString),
        def("set_value_numric", &setNumber),
        def("set_value_vector", &setVector),
        def("set_value_vector", &setVector4),
        def("set_value_string", &setString),
        def("pause", &pauseWeather),
        def("is_paused", &weatherPaused),
        def("boost_value", &boost),
        def("boost_reset", &boostReset)
    ];
}
}
