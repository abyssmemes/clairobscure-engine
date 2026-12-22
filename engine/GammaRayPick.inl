// Included in xrGame/level_script.cpp. Monolith's ray_pick query object over
// the existing CObjectSpace.
#include "../xrEngine/GameMtlLib.h"
struct GammaRayResult {
    CScriptGameObject* object = nullptr;
    float range = 0.f;
    int element = 0;
    LPCSTR material = nullptr;
    u32 flags = 0;
    float friction = 0.f, damping = 0.f, spring = 0.f, bounceStart = 0.f, bouncing = 0.f;
    float flotation = 0.f, shoot = 0.f, shootMP = 0.f, bounceDamage = 0.f, injurious = 0.f;
    float transparency = 0.f, occlusion = 0.f, density = 0.f;
    void set(const collide::rq_result& hit)
    {
        *this = GammaRayResult();
        range = hit.range;
        element = hit.element;
        if (hit.O) {
            // For an object, element is a bone, not a static triangle.
            if (auto* game = smart_cast<CGameObject*>(hit.O)) object = game->lua_game_object();
            return;
        }
        if (hit.element < 0) return;
        const SGameMtl* mtl = GMLib.GetMaterialByIdx((Level().ObjectSpace.GetStaticTris() + hit.element)->material);
        if (!mtl) return;
        material = mtl->m_Name.c_str();
        flags = mtl->Flags.flags;
        friction = mtl->fPHFriction; damping = mtl->fPHDamping; spring = mtl->fPHSpring;
        bounceStart = mtl->fPHBounceStartVelocity; bouncing = mtl->fPHBouncing;
        flotation = mtl->fFlotationFactor; shoot = mtl->fShootFactor; shootMP = mtl->fShootFactorMP;
        bounceDamage = mtl->fBounceDamageFactor; injurious = mtl->fInjuriousSpeed;
        transparency = mtl->fVisTransparencyFactor; occlusion = mtl->fSndOcclusionFactor; density = mtl->fDensityFactor;
    }
};
struct GammaRayPick {
    Fvector start{}, dir{};
    float range = 0.f;
    collide::rq_target flags = collide::rqtNone;
    CObject* ignore = nullptr;
    GammaRayResult result;
    GammaRayPick() {}
    GammaRayPick(Fvector& p, Fvector& d, float r, collide::rq_target f, CScriptGameObject* skip)
        : start(p), dir(d), range(r), flags(f) { setIgnore(skip); }
    void setPosition(Fvector& p) { start = p; }
    void setDirection(Fvector& d) { dir = d; }
    void setRange(float r) { range = r; }
    void setFlags(collide::rq_target f) { flags = f; }
    void setIgnore(CScriptGameObject* skip) { ignore = skip ? smart_cast<CObject*>(&skip->object()) : nullptr; }
    bool query()
    {
        result = GammaRayResult();
        collide::rq_result hit;
        if (!Level().ObjectSpace.RayPick(start, dir, range, flags, hit, ignore)) return false;
        result.set(hit);
        return true;
    }
    GammaRayResult getResult() const { return result; }
    CScriptGameObject* getObject() const { return result.object; }
    float getDistance() const { return result.range; }
    int getElement() const { return result.element; }
};
static void GammaRegisterRayPick(lua_State* L)
{
    using namespace luabind;
    module(L)[
        class_<GammaRayResult>("rq_result")
            .def(constructor<>())
            .def_readonly("object", &GammaRayResult::object)
            .def_readonly("range", &GammaRayResult::range)
            .def_readonly("element", &GammaRayResult::element)
            .def_readonly("material_name", &GammaRayResult::material)
            .def_readonly("material_flags", &GammaRayResult::flags)
            .def_readonly("material_phfriction", &GammaRayResult::friction)
            .def_readonly("material_phdamping", &GammaRayResult::damping)
            .def_readonly("material_phspring", &GammaRayResult::spring)
            .def_readonly("material_phbounce_start_velocity", &GammaRayResult::bounceStart)
            .def_readonly("material_phbouncing", &GammaRayResult::bouncing)
            .def_readonly("material_flotation_factor", &GammaRayResult::flotation)
            .def_readonly("material_shoot_factor", &GammaRayResult::shoot)
            .def_readonly("material_shoot_factor_mp", &GammaRayResult::shootMP)
            .def_readonly("material_bounce_damage_factor", &GammaRayResult::bounceDamage)
            .def_readonly("material_injurious_speed", &GammaRayResult::injurious)
            .def_readonly("material_vis_transparency_factor", &GammaRayResult::transparency)
            .def_readonly("material_snd_occlusion_factor", &GammaRayResult::occlusion)
            .def_readonly("material_density_factor", &GammaRayResult::density),
        class_<enum_exporter<collide::rq_target> >("rq_target")
            .enum_("targets")[
                value("rqtNone", int(collide::rqtNone)),
                value("rqtObject", int(collide::rqtObject)),
                value("rqtStatic", int(collide::rqtStatic)),
                value("rqtShape", int(collide::rqtShape)),
                value("rqtObstacle", int(collide::rqtObstacle)),
                value("rqtBoth", int(collide::rqtBoth)),
                value("rqtDyn", int(collide::rqtDyn))
            ],
        class_<GammaRayPick>("ray_pick")
            .def(constructor<>())
            .def(constructor<Fvector&, Fvector&, float, collide::rq_target, CScriptGameObject*>())
            .def("set_position", &GammaRayPick::setPosition)
            .def("set_direction", &GammaRayPick::setDirection)
            .def("set_range", &GammaRayPick::setRange)
            .def("set_flags", &GammaRayPick::setFlags)
            .def("set_ignore_object", &GammaRayPick::setIgnore)
            .def("query", &GammaRayPick::query)
            .def("get_result", &GammaRayPick::getResult)
            .def("get_object", &GammaRayPick::getObject)
            .def("get_distance", &GammaRayPick::getDistance)
            .def("get_element", &GammaRayPick::getElement)
    ];
}
