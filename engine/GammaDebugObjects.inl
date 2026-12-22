// Included in xrGame/level_script.cpp. Monolith's debug_render Lua objects,
// drawn by the existing CDebugRenderer. Nothing is drawn unless a script adds
// an object, which GAMMA does only with a mod's own debug setting.
#include "debug_renderer.h"
class GammaDebugSphere;
class GammaDebugBox;
class GammaDebugLine;
enum GammaDebugType { gammaDebugLine = 0, gammaDebugSphere, gammaDebugBox };
class GammaDebugObject
{
public:
    Fcolor color;
    bool visible = true, hud = false;
    GammaDebugObject() { color.set(1.f, 0.f, 0.f, 1.f); }
    virtual ~GammaDebugObject() {}
    virtual GammaDebugSphere* sphere() { return nullptr; }
    virtual GammaDebugBox* box() { return nullptr; }
    virtual GammaDebugLine* line() { return nullptr; }
    virtual void draw(CDebugRenderer&) const = 0;
};
class GammaDebugSphere : public GammaDebugObject
{
public:
    Fmatrix matrix = Fidentity;
    virtual GammaDebugSphere* sphere() { return this; }
    virtual void draw(CDebugRenderer& out) const { out.draw_ellipse(matrix, color.get(), hud); }
};
class GammaDebugBox : public GammaDebugObject
{
public:
    Fmatrix matrix = Fidentity;
    Fvector size;
    GammaDebugBox() { size.set(1.f, 1.f, 1.f); }
    virtual GammaDebugBox* box() { return this; }
    virtual void draw(CDebugRenderer& out) const { out.draw_obb(matrix, size, color.get(), hud); }
};
class GammaDebugLine : public GammaDebugObject
{
public:
    Fvector a, b;
    GammaDebugLine() { a.set(0.f, 0.f, 0.f); b.set(0.f, 0.f, 0.f); }
    virtual GammaDebugLine* line() { return this; }
    virtual void draw(CDebugRenderer& out) const { out.draw_line(Fidentity, a, b, color.get(), hud); }
};
static xr_map<u16, GammaDebugObject*> gammaDebugObjects;
static u32 gammaDebugFlags = 0;

void GammaDrawDebugObjects(CDebugRenderer& out)
{
    for (const auto& item : gammaDebugObjects)
        if (item.second->visible) item.second->draw(out);
}
void GammaClearDebugObjects()
{
    for (auto& item : gammaDebugObjects) xr_delete(item.second);
    gammaDebugObjects.clear();
}
static GammaDebugObject* GammaGetDebugObject(u16 id)
{
    const auto it = gammaDebugObjects.find(id);
    return it == gammaDebugObjects.end() ? nullptr : it->second;
}
static void GammaRemoveDebugObject(u16 id)
{
    const auto it = gammaDebugObjects.find(id);
    if (it == gammaDebugObjects.end()) return;
    xr_delete(it->second);
    gammaDebugObjects.erase(it);
}
static GammaDebugObject* GammaAddDebugObject(u16 id, GammaDebugType type)
{
    GammaRemoveDebugObject(id);
    GammaDebugObject* object = nullptr;
    switch (type) {
    case gammaDebugLine: object = xr_new<GammaDebugLine>(); break;
    case gammaDebugSphere: object = xr_new<GammaDebugSphere>(); break;
    case gammaDebugBox: object = xr_new<GammaDebugBox>(); break;
    default: Msg("! debug_render.add_object: unknown type %d", int(type)); return nullptr;
    }
    gammaDebugObjects[id] = object;
    return object;
}
static u32 GammaGetDebugFlags() { return gammaDebugFlags; }
static void GammaSetDebugFlags(u32 flags) { gammaDebugFlags = flags; }
static void GammaRegisterDebugObjects(lua_State* L)
{
    using namespace luabind;
    module(L)[
        class_<GammaDebugObject>("DBG_ScriptObject")
            .enum_("dbg_type")[
                value("line", int(gammaDebugLine)),
                value("sphere", int(gammaDebugSphere)),
                value("box", int(gammaDebugBox))
            ]
            .def("cast_dbg_sphere", &GammaDebugObject::sphere)
            .def("cast_dbg_box", &GammaDebugObject::box)
            .def("cast_dbg_line", &GammaDebugObject::line)
            .def_readwrite("color", &GammaDebugObject::color)
            .def_readwrite("hud", &GammaDebugObject::hud)
            .def_readwrite("visible", &GammaDebugObject::visible),
        class_<GammaDebugSphere, GammaDebugObject>("DBG_ScriptSphere")
            .def_readwrite("matrix", &GammaDebugSphere::matrix),
        class_<GammaDebugBox, GammaDebugObject>("DBG_ScriptBox")
            .def_readwrite("matrix", &GammaDebugBox::matrix)
            .def_readwrite("size", &GammaDebugBox::size),
        class_<GammaDebugLine, GammaDebugObject>("DBG_ScriptLine")
            .def_readwrite("point_a", &GammaDebugLine::a)
            .def_readwrite("point_b", &GammaDebugLine::b)
    ];
    module(L, "debug_render")[
        def("add_object", &GammaAddDebugObject),
        def("remove_object", &GammaRemoveDebugObject),
        def("get_object", &GammaGetDebugObject),
        def("get_flags", &GammaGetDebugFlags),
        def("set_flags", &GammaSetDebugFlags)
    ];
}
