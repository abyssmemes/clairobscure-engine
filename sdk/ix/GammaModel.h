#pragma once
#include "../xrECore/Editor/Library.h"
#include "GammaAsset.h"
#include "GammaObjectCatalog.h"

namespace GammaSDK {
// Own the property tree, not a second mesh. Both renderer and inspector use
// the viewport's CEditableObject. Release bindings before destroying it.
class Model final : public Asset {
    CEditableObject& object;
    std::filesystem::path file;
    std::filesystem::file_time_type loaded;
    UIPropertiesForm properties;

    using Surface=std::tuple<shared_str,shared_str,shared_str,shared_str,u32>;
    using State=std::vector<Surface>;
    State saved;
    State capture() {
        State result;
        for (auto* s:object.Surfaces())
            result.emplace_back(s->m_Texture,s->m_ShaderName,s->m_ShaderXRLCName,s->m_GameMtlName,s->m_Flags.flags);
        return result;
    }
    void record(const State& before) {
        auto after=capture();
        if (before==after) return;
        history.edit(this,0,before,after,[this](const State& state){
            object.OnDeviceDestroy();
            size_t i=0;
            for (auto* s:object.Surfaces())
                std::tie(s->m_Texture,s->m_ShaderName,s->m_ShaderXRLCName,s->m_GameMtlName,s->m_Flags.flags)=state[i++];
            object.bOnModified=state!=saved;
            properties.setModified(state!=saved);
            UI->RedrawScene();
        },ImGui::IsAnyItemActive());
    }
    bool encode(CMemoryWriter& bytes) {
        bytes.open_chunk(EOBJ_CHUNK_OBJECT_BODY);
        GUID id;
        if (!GammaObjectId::identify(file,id)) return false;
        bytes.w_chunk(GammaObjectId::chunk,&id,sizeof(id));
        object.Save(bytes);
        bytes.close_chunk();
        // IX clears its flag when serialized. Keep this document dirty until
        // the replacement reaches disk, including on validation failure.
        object.Modified();
        IReader storage(bytes.pointer(),bytes.size());
        auto* body=storage.open_chunk(EOBJ_CHUNK_OBJECT_BODY);
        if (!body) return false;
        CEditableObject check(object.GetName());
        const bool valid=check.Load(*body);
        body->close();
        if (!valid || check.SurfaceCount()!=object.SurfaceCount() ||
            check.GetFaceCount()!=object.GetFaceCount() ||
            check.GetVertexCount()!=object.GetVertexCount()) return false;
        for (int i=0; i<object.SurfaceCount(); ++i) {
            const auto* a=object.Surfaces()[i];
            const auto* b=check.Surfaces()[i];
            if (a->m_Name!=b->m_Name || a->m_Texture!=b->m_Texture ||
                a->m_ShaderName!=b->m_ShaderName || a->m_ShaderXRLCName!=b->m_ShaderXRLCName ||
                a->m_GameMtlName!=b->m_GameMtlName || a->m_Flags.flags!=b->m_Flags.flags) return false;
        }
        return true;
    }

public:
    explicit Model(CEditableObject& mesh): object(mesh),file(mesh.m_LoadName.c_str()) {
        std::error_code ec;
        loaded=std::filesystem::last_write_time(file,ec);
        PropItemVec items;
        for (auto* surface:object.Surfaces()) {
            xr_string prefix=xr_string("Surfaces\\")+surface->_Name();
            PHelper().CreateCaption(items,prefix.c_str(),"");
            object.FillSurfaceProps(surface,prefix.c_str(),items);
        }
        properties.AssignItems(items);
        saved=capture();
    }
    bool dirty() override { return properties.IsModified() || object.IsModified(); }
    bool save() override {
        if (!dirty()) return true;
        std::error_code ec;
        CMemoryWriter bytes;
        if (!encode(bytes)) return false;
        if (!publish(file,bytes.pointer(),bytes.size(),&loaded)) return false;
        loaded=std::filesystem::last_write_time(file,ec);
        properties.setModified(false);
        object.bOnModified=false;
        saved=capture();
        Models::invalidate();
        Lib.ReloadObject(object.GetName());
        UI->RedrawScene();
        return true;
    }
    void unbind() override { properties.ClearProperties(); }
    auto& surfaces() { return object.Surfaces(); }
    const char* compilerShader() const override {
        return object.SurfaceCount() ? object.Surfaces().front()->_ShaderXRLCName() : nullptr;
    }
    void tools() override {
        if (ImGui::Button("Frame model")) UI->CurrentView().m_Camera.ZoomExtents(object.GetBox());
    }
    void inspect() override { auto before=capture(); properties.Draw(); record(before); }
    bool verifyEdit() override {
        if (!object.SurfaceCount() || properties.Empty()) return false;
        auto* surface=object.Surfaces().front();
        const bool prior=surface->m_Flags.test(CSurface::sf2Sided);
        auto before=capture();
        surface->m_Flags.set(CSurface::sf2Sided,!prior);
        record(before);
        Msg("GRE reload model=%d expected=%d",int(prior),int(!prior));
        properties.setModified(true);
        CMemoryWriter bytes;
        return encode(bytes) && dirty();
    }
};
}
