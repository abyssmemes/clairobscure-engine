#pragma once
// Light sources created by Lua scripts, as in Monolith's script_light.h.
#include "../xrEngine/LightAnimLibrary.h"
namespace GammaScriptLight {
template <typename Source> class Animated {
protected:
    Source source;
    CLAItem* animation = nullptr;
    shared_str textureName;
    Fcolor tint;
    float distance = 10.f, brightness = 0.f;
public:
    void enable(bool value) { source->set_active(value); }
    bool enabled() const { return source->get_active(); }
    void position(Fvector value) { source->set_position(value); }
    void positionXyz(float x, float y, float z) { source->set_position(Fvector().set(x, y, z)); }
    float range() const { return distance; }
    LPCSTR texture() const { return textureName.c_str(); }
    void setTexture(LPCSTR name) { textureName = name; source->set_texture(name); }
    Fcolor color() const { return tint; }
    void setColor(Fcolor value) { animation = nullptr; tint = value; source->set_color(value); }
    LPCSTR lanim() const { return animation ? animation->cName.c_str() : nullptr; }
    void setLanim(LPCSTR name) { animation = name && *name ? LALib.FindItem(name) : nullptr; }
    float lanimBrightness() const { return brightness; }
    void setLanimBrightness(float value) { brightness = value; }
    void update()
    {
        if (!animation) return;
        int frame;
        const u32 value = animation->CalculateBGR(Device.fTimeGlobal, frame);
        Fcolor result;
        result.set(float(color_get_B(value)), float(color_get_G(value)), float(color_get_R(value)), 1.f);
        source->set_color(result.mul_rgb(brightness));
    }
};
class Light : public Animated<ref_light> {
    bool castsShadow = false, isVolumetric = false;
    int kind = IRender_Light::POINT;
    float quality = .5f, volumeDistance = .5f, intensity = .5f;
public:
    Light()
    {
        source = ::Render->light_create();
        setType(IRender_Light::POINT);
        setShadow(false);
        setRange(10.f);
        setColor(Fcolor().set(1, 1, 1, 1));
        setHud(false);
        enable(true);
        setVolumetric(false);
        setVolumeDistance(.5f);
        setIntensity(.5f);
        setQuality(.5f);
    }
    ~Light() { source.destroy(); }
    void setRange(float value) { distance = value; source->set_range(value); }
    void direction(Fvector value) { source->set_rotation(value, Fvector().set(1, 0, 0)); }
    void directionXyz(float x, float y, float z) { direction(Fvector().set(x, y, z)); }
    void directionRight(Fvector value, Fvector right) { source->set_rotation(value, right); }
    void cone(float value) { source->set_cone(value); }
    int type() const { return kind; }
    void setType(int value) { kind = value; source->set_type(IRender_Light::LT(value)); }
    bool shadow() const { return castsShadow; }
    void setShadow(bool value) { castsShadow = value; source->set_shadow(value); }
    bool hud() const { return source->get_hud_mode(); }
    void setHud(bool value) { source->set_hud_mode(value); }
    bool volumetric() const { return isVolumetric; }
    void setVolumetric(bool value) { isVolumetric = value; source->set_volumetric(value); if (value) setShadow(true); }
    float volumeQuality() const { return quality; }
    void setQuality(float value) { quality = value; source->set_volumetric_quality(value); }
    float volumetricDistance() const { return volumeDistance; }
    void setVolumeDistance(float value) { volumeDistance = value; source->set_volumetric_distance(value); }
    float volumetricIntensity() const { return intensity; }
    void setIntensity(float value) { intensity = value; source->set_volumetric_intensity(value); }
};
class Glow : public Animated<ref_glow> {
public:
    Glow()
    {
        source = ::Render->glow_create();
        setRange(10.f);
        setColor(Fcolor().set(1, 1, 1, 1));
        enable(true);
    }
    ~Glow() { source.destroy(); }
    void setRange(float value) { distance = value; source->set_radius(value); }
    void direction(Fvector value) { source->set_direction(value); }
    void directionXyz(float x, float y, float z) { source->set_direction(Fvector().set(x, y, z)); }
};
static void expose(lua_State* L)
{
    module(L)[
        class_<Light>("script_light")
            .def(constructor<>())
            .def("set_position", &Light::position)
            .def("set_position", &Light::positionXyz)
            .def("set_direction", &Light::direction)
            .def("set_direction", &Light::directionXyz)
            .def("set_direction", &Light::directionRight)
            .def("set_cone", &Light::cone)
            .def("update", &Light::update)
            .property("color", &Light::color, &Light::setColor)
            .property("texture", &Light::texture, &Light::setTexture)
            .property("enabled", &Light::enabled, &Light::enable)
            .property("type", &Light::type, &Light::setType)
            .property("range", &Light::range, &Light::setRange)
            .property("shadow", &Light::shadow, &Light::setShadow)
            .property("lanim", &Light::lanim, &Light::setLanim)
            .property("lanim_brightness", &Light::lanimBrightness, &Light::setLanimBrightness)
            .property("volumetric", &Light::volumetric, &Light::setVolumetric)
            .property("volumetric_quality", &Light::volumeQuality, &Light::setQuality)
            .property("volumetric_distance", &Light::volumetricDistance, &Light::setVolumeDistance)
            .property("volumetric_intensity", &Light::volumetricIntensity, &Light::setIntensity)
            .property("hud_mode", &Light::hud, &Light::setHud),
        class_<Glow>("script_glow")
            .def(constructor<>())
            .def("set_position", &Glow::position)
            .def("set_position", &Glow::positionXyz)
            .def("set_direction", &Glow::direction)
            .def("set_direction", &Glow::directionXyz)
            .def("update", &Glow::update)
            .property("enabled", &Glow::enabled, &Glow::enable)
            .property("texture", &Glow::texture, &Glow::setTexture)
            .property("range", &Glow::range, &Glow::setRange)
            .property("color", &Glow::color, &Glow::setColor)
            .property("lanim", &Glow::lanim, &Glow::setLanim)
            .property("lanim_brightness", &Glow::lanimBrightness, &Glow::setLanimBrightness)
    ];
}
}
