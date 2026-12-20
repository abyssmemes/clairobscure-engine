// These are live R4 references. Their clients can release them before the
// first compatibility frame. No D3D11 shader, pass or buffer is needed to
// register an effect with the simulation.
#include "GammaRasterStreams.h"
#include <map>
#include <mutex>

namespace GammaRaster {
struct Material {
    shared_str shader,textures,constants,matrices;
    int skin;
};
static std::mutex lock;
static std::map<Shader*,Material> materials;
static std::map<SGeometry*,Indices> layouts;

static Shader* describe(LPCSTR shader,LPCSTR textures,LPCSTR constants,LPCSTR matrices){
    auto* slot=xr_new<Shader>();
    std::lock_guard<std::mutex> guard(lock);
    materials.emplace(slot,Material{shader,textures,constants,matrices,::Render->m_skinning});
    return slot;
}
static void forget(const Shader* shader){
    std::lock_guard<std::mutex> guard(lock);
    materials.erase(const_cast<Shader*>(shader));
}
void remember(SGeometry* geom,Indices indices){
    std::lock_guard<std::mutex> guard(lock);
    layouts.emplace(geom,indices);
}
void forget(const SGeometry* geom){
    std::lock_guard<std::mutex> guard(lock);
    layouts.erase(const_cast<SGeometry*>(geom));
}

void activate(){
    // Activation runs on the render thread between world submissions.
    // Release the registry lock before invoking the shader compiler, which
    // can itself create and release temporary references.
    decltype(materials) pending;
    unsigned count=0;
    {
        std::lock_guard<std::mutex> guard(lock);
        for(auto& item:layouts){
            item.first->vb=RCache.Vertex.Buffer();
            item.first->ib=indexBuffer(item.second);
        }
        count=unsigned(layouts.size());
        layouts.clear();
        pending.swap(materials);
    }
    const auto skin=::Render->m_skinning;
    for(auto& item:pending){
        auto& recipe=item.second;
        ::Render->shader_option_skinning(recipe.skin);
        ref_shader compiled;
        compiled.create(*recipe.shader,*recipe.textures,*recipe.constants,*recipe.matrices);
        R_ASSERT2(compiled,"GRE cannot compile deferred R4 shader");
        for(unsigned i=0;i<6;++i)item.first->E[i]=compiled->E[i];
    }
    ::Render->shader_option_skinning(skin);
    Msg("* GRE raster: activated layouts=%u materials=%u",count,unsigned(pending.size()));
}
}
