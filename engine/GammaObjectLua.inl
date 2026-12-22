// Included in script_game_object_script3.cpp before script_register_game_object2.
// Port of the Monolith game_object methods used by GAMMA scripts.
#include "player_hud.h"
#include "HudItem.h"
#include "Torch.h"
#include "GammaDevices.h"
#include "inventory_item.h"
#include "ActorHelmet.h"
#include "Inventory.h"
#include "InventoryOwner.h"
#include "trade_parameters.h"
#include "ActorCondition.h"
#include "xr_level_controller.h"
#include "ai_space.h"
#include "script_engine.h"
#include "../Include/xrRender/Kinematics.h"
#include "../Include/xrRender/KinematicsAnimated.h"
#include "../Include/xrRender/RenderVisual.h"
namespace GammaObjectLua {
static void wrongType(CScriptGameObject* self, LPCSTR method)
{
    ai().script_engine().script_log(ScriptStorage::eLuaMessageTypeError, "%s: wrong object %s", method, self->object().cName().c_str());
}
template <typename T> static T* cast(CScriptGameObject* self, LPCSTR method)
{
    T* result = smart_cast<T*>(&self->object());
    if (!result) wrongType(self, method);
    return result;
}

// Bones by name or index, in the world model or in the first-person model.
struct Skeleton { IKinematics* model = nullptr; const Fmatrix* transform = nullptr; };
static Skeleton skeleton(CScriptGameObject* self, bool hud, u16 bone = BI_NONE)
{
    CGameObject& object = self->object();
    if (!hud) return {object.Visual() ? object.Visual()->dcast_PKinematics() : nullptr, &object.XFORM()};
    if (auto* item = smart_cast<CHudItem*>(&object)) {
        auto* data = item->HudItemData();
        return data ? Skeleton{data->m_model, &data->m_item_transform} : Skeleton{};
    }
    if (smart_cast<CActor*>(&object) && g_player_hud) {
        // The left hand has its own model; its bones are the first twenty.
        const bool left = bone != BI_NONE && bone <= 20;
        auto* hands = g_player_hud->gammaHands(left);
        return {hands ? hands->dcast_PKinematics() : nullptr, &g_player_hud->gammaTransform(left)};
    }
    return {};
}
static u16 boneId(CScriptGameObject* self, LPCSTR name, bool hud)
{
    auto* model = skeleton(self, hud).model;
    return model && name && *name ? model->LL_BoneID(name) : BI_NONE;
}
static Fmatrix transformById(CScriptGameObject* self, u16 bone, bool hud)
{
    const auto source = skeleton(self, hud, bone);
    Fmatrix result;
    if (!source.model) return result.identity();
    if (bone == BI_NONE || bone >= source.model->LL_BoneCount()) bone = source.model->LL_GetBoneRoot();
    return result.mul_43(*source.transform, source.model->LL_GetTransform(bone));
}
static Fmatrix transformByName(CScriptGameObject* self, LPCSTR name, bool hud) { return transformById(self, boneId(self, name, hud), hud); }
static Fvector direction(const Fmatrix& matrix) { Fvector result; matrix.getHPB(result); return result; }
static bool visibleById(CScriptGameObject* self, u16 bone, bool hud)
{
    auto* model = skeleton(self, hud, bone).model;
    return model && bone < model->LL_BoneCount() && model->LL_GetBoneVisible(bone);
}
static void setVisibleById(CScriptGameObject* self, u16 bone, bool visible, bool recursive, bool hud)
{
    auto* model = skeleton(self, hud, bone).model;
    if (model && bone < model->LL_BoneCount() && visible != !!model->LL_GetBoneVisible(bone))
        model->LL_SetBoneVisible(bone, visible, recursive);
}
static LPCSTR nameById(CScriptGameObject* self, u16 bone)
{
    auto* model = skeleton(self, false).model;
    return model && bone < model->LL_BoneCount() ? model->LL_BoneName_dbg(bone) : "";
}
static luabind::object listBones(CScriptGameObject* self, bool hud)
{
    auto result = luabind::newtable(ai().script_engine().lua());
    if (auto* model = skeleton(self, hud).model)
        for (u16 i = 0, count = model->LL_BoneCount(); i < count; ++i) result[i] = model->LL_BoneName_dbg(i);
    return result;
}
static Fmatrix xform(CScriptGameObject* self, bool hud)
{
    const auto source = skeleton(self, hud);
    return source.transform ? *source.transform : Fmatrix().identity();
}

static CScriptGameObject* objectById(CScriptGameObject* self, u16 id)
{
    CGameObject* found = nullptr;
    if (auto* owner = smart_cast<CInventoryOwner*>(&self->object())) {
        for (auto* item : owner->inventory().m_all)
            if (item && item->object().ID() == id) { found = &item->object(); break; }
    }
    else if (auto* box = smart_cast<CInventoryBox*>(&self->object())) {
        if (std::find(box->m_items.begin(), box->m_items.end(), id) != box->m_items.end())
            found = smart_cast<CGameObject*>(Level().Objects.net_Find(id));
    }
    else wrongType(self, "object_id");
    return found ? found->lua_game_object() : nullptr;
}
static float powerCritical(CScriptGameObject* self)
{
    auto* item = cast<CInventoryItem>(self, "power_critical");
    return item ? READ_IF_EXISTS(pSettings, r_float, item->object().cNameSect().c_str(), "power_critical", .03f) : 0.f;
}
static void reloadWeapon(CScriptGameObject* self)
{
    auto* actor = smart_cast<CActor*>(&self->object());
    auto* item = actor ? actor->inventory().ActiveItem() : nullptr;
    if (auto* weapon = item ? item->cast_weapon() : nullptr) weapon->Action(kWPN_RELOAD, CMD_START);
}
static void unloadMagazine(CScriptGameObject* self, bool keepAmmo)
{
    if (auto* weapon = cast<CWeaponMagazined>(self, "force_unload_magazine")) weapon->UnloadMagazine(keepAmmo);
}
static void setReputation(CScriptGameObject* self, int value)
{
    if (auto* owner = cast<CInventoryOwner>(self, "set_character_reputation")) owner->SetReputation(value);
}
static void changeRank(CScriptGameObject* self, int delta)
{
    if (auto* owner = cast<CInventoryOwner>(self, "change_character_rank")) owner->ChangeRank(delta);
}
static void setCanBeHarmed(CScriptGameObject* self, bool value)
{
    if (auto* entity = cast<CEntityAlive>(self, "set_can_be_harmed")) entity->conditions().SetCanBeHarmedState(value);
}
static CScriptGameObject* lookingAt(CScriptGameObject* self)
{
    auto* actor = cast<CActor>(self, "get_actor_object_looking_at");
    auto* object = actor ? actor->ObjectWeLookingAt() : nullptr;
    return object ? object->lua_game_object() : nullptr;
}
static void buyExponent(CScriptGameObject* self, float value)
{
    if (auto* owner = cast<CInventoryOwner>(self, "buy_item_exponent")) owner->trade_parameters().buy_item_exponent = value;
}
static void sellExponent(CScriptGameObject* self, float value)
{
    if (auto* owner = cast<CInventoryOwner>(self, "sell_item_exponent")) owner->trade_parameters().sell_item_exponent = value;
}
static void setColorAnimator(CScriptGameObject* self, LPCSTR name, bool flicker, int chance, float delay, int framerate)
{
    if (auto* torch = smart_cast<CTorch*>(&self->object())) torch->GammaSetLanim(name, flicker, chance, delay, float(framerate));
    else if (auto* lamp = smart_cast<CFlashlight*>(&self->object())) lamp->setAnimator(name, flicker, chance, delay, float(framerate));
}
static void resetColorAnimator(CScriptGameObject* self)
{
    if (auto* torch = smart_cast<CTorch*>(&self->object())) torch->GammaResetLanim();
    else if (auto* lamp = smart_cast<CFlashlight*>(&self->object())) lamp->resetAnimator();
}

static Fvector angle(CScriptGameObject* self) { return direction(self->object().XFORM()); }
static u32 playMotion(CScriptGameObject* self, LPCSTR name, bool blend, u32 state, float speed, float end)
{
    auto* item = smart_cast<CHudItem*>(&self->object());
    if (!item || !item->HudItemData() || !item->isHUDAnimationExist(name)) return 0;
    if (!fis_zero(end)) Msg("! GRE play_hud_motion %s: end trim %.2f is not supported", name, end);
    return item->PlayHUDMotion(name, blend, item, state, fis_zero(speed) ? 1.f : speed);
}

static void kill(CScriptGameObject* self, CScriptGameObject* who, bool bypass)
{
    if (auto* entity = smart_cast<CEntity*>(&self->object()))
        if (!entity->AlreadyDie()) entity->KillEntity(who ? who->ID() : self->ID(), bypass);
}

template <typename Class> static Class extend(Class&& type)
{
    using Self = CScriptGameObject*;
    return std::move(type)
        .def("change_health", &CScriptGameObject::SetHealth)
        .def("change_power", &CScriptGameObject::SetPower)
        .def("change_satiety", &CScriptGameObject::ChangeSatiety)
        .def("change_radiation", &CScriptGameObject::SetRadiation)
        .def("xform", &xform)
        .def("object_id", &objectById)
        .def("power_critical", &powerCritical)
        .def("reload_weapon", &reloadWeapon)
        .def("force_unload_magazine", &unloadMagazine)
        .def("set_character_reputation", &setReputation)
        .def("change_character_rank", &changeRank)
        .def("set_can_be_harmed", &setCanBeHarmed)
        .def("get_actor_object_looking_at", &lookingAt)
        .def("buy_item_exponent", &buyExponent)
        .def("sell_item_exponent", &sellExponent)
        .def("set_color_animator", &setColorAnimator)
        .def("reset_color_animator", &resetColorAnimator)
        .def("angle", &angle)
        .def("kill", &kill)
        .def("play_hud_motion", &playMotion)
        .def("cast_Helmet", &objectCast<CHelmet>)
        .def("cast_ZoneCampfire", &objectCast<CZoneCampfire>)
        .def("list_bones", &listBones)
        .def("bone_id", +[](Self self, LPCSTR name) { return boneId(self, name, false); })
        .def("bone_id", &boneId)
        .def("get_bone_id", &boneId)
        .def("bone_name", &nameById)
        .def("bone_transform", +[](Self self, u16 bone) { return transformById(self, bone, false); })
        .def("bone_transform", &transformById)
        .def("bone_transform", +[](Self self, LPCSTR name) { return transformByName(self, name, false); })
        .def("bone_transform", &transformByName)
        .def("bone_position", +[](Self self, u16 bone) { return Fvector(transformById(self, bone, false).c); })
        .def("bone_position", +[](Self self, u16 bone, bool hud) { return Fvector(transformById(self, bone, hud).c); })
        .def("bone_position", +[](Self self, LPCSTR name) { return Fvector(transformByName(self, name, false).c); })
        .def("bone_direction", +[](Self self, u16 bone) { return direction(transformById(self, bone, false)); })
        .def("bone_direction", +[](Self self, u16 bone, bool hud) { return direction(transformById(self, bone, hud)); })
        .def("bone_direction", +[](Self self, LPCSTR name) { return direction(transformByName(self, name, false)); })
        .def("bone_visible", +[](Self self, u16 bone) { return visibleById(self, bone, false); })
        .def("bone_visible", &visibleById)
        .def("bone_visible", +[](Self self, LPCSTR name, bool hud) { return visibleById(self, boneId(self, name, hud), hud); })
        .def("set_bone_visible", +[](Self self, u16 bone, bool visible, bool recursive) { setVisibleById(self, bone, visible, recursive, false); })
        .def("set_bone_visible", &setVisibleById)
        .def("set_bone_visible", +[](Self self, LPCSTR name, bool visible, bool recursive, bool hud) {
            setVisibleById(self, boneId(self, name, hud), visible, recursive, hud); });
}
}
