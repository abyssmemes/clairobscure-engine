// Included in xrGame/level_script.cpp before CLevel::script_register.
// Project scripts use the same actor, HUD, input and object space as AXR.
#include "xr_level_controller.h"
namespace GammaLevelLua {
static int physicalKey(int key)
{
    if ((key == MOUSE_1 || key == MOUSE_2) && GetSystemMetrics(SM_SWAPBUTTON))
        return key == MOUSE_1 ? MOUSE_2 : MOUSE_1;
    return key;
}
static void press(int key) { send_event_key_press(physicalKey(key)); }
static void release(int key) { send_event_key_release(physicalKey(key)); }
static u32 movement()
{
    auto* actor = Actor();
    return actor ? actor->MovingState() : 0;
}
static float radiation()
{
    auto* ui = CurrentGameUI();
    return ui ? ui->get_main_sensor_value() : 0.f;
}
static u32 motion(u8 hand, LPCSTR item, LPCSTR name, bool blend, float speed)
{
    return PlayHudMotion(hand, item, name, blend, speed);
}
static void nearest(const Fvector& center, float radius, const luabind::functor<bool>& visit)
{
    if (!_valid(center) || !_valid(radius) || radius <= 0.f) return;
    xr_vector<CObject*> objects;
    Level().ObjectSpace.GetNearest(objects, center, radius, nullptr);
    // Script callbacks can remove other candidates. Snapshot identities and
    // revalidate each before dispatch rather than dereferencing stale pointers.
    struct Candidate { float distance; u16 id; CGameObject* object; };
    xr_vector<Candidate> ordered;
    ordered.reserve(objects.size());
    for (auto* object : objects) {
        auto* game = smart_cast<CGameObject*>(object);
        if (game && !game->getDestroy())
            ordered.push_back({game->Position().distance_to_sqr(center), game->ID(), game});
    }
    std::sort(ordered.begin(), ordered.end(), [](const Candidate& a, const Candidate& b) {
        return a.distance == b.distance ? a.id < b.id : a.distance < b.distance;
    });
    for (const auto& entry : ordered) {
        if (Level().Objects.net_Find(entry.id) != entry.object || entry.object->getDestroy()) continue;
        if (visit(entry.object->lua_game_object())) break;
    }
}
}
