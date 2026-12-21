#pragma once
#include "GammaAsset.h"
#include <fstream>

namespace GammaSDK {
// Compile materials belong to the device's Shader_xrLC_LIB. Keep one editable
// draft of its fixed-size records; the builder and the scene use stable indices.
class CompilerMaterials final : public Asset {
    Shader_xrLCVec draft;
    UIPropertiesForm properties;
    ImGuiTextFilter filter;
    bool reveal=false;
    int index=-1;
    fs::path file;
    fs::file_time_type loaded;
    bool loose=false;
    static_assert(sizeof(Shader_xrLC)==144,"Unexpected compiler material format");
    static Shader_xrLCVec& library() { return EDevice->ShaderXRLC.Library(); }
    bool valid() const {
        if (draft.empty() || draft.size()!=library().size()) return false;
        for (size_t i=0;i<draft.size();++i) {
            const auto& entry=draft[i];
            if (!memchr(entry.Name,0,sizeof(entry.Name)) || !entry.Name[0] ||
                memcmp(entry.Name,library()[i].Name,sizeof(entry.Name)) ||
                !std::isfinite(entry.vert_translucency) || !std::isfinite(entry.vert_ambient) ||
                !std::isfinite(entry.lm_density)) return false;
        }
        return true;
    }
    void select(int next) {
        if (index==next) return;
        properties.ClearProperties();
        index=next;
        Shader_xrLC& L=draft[index];
        PropItemVec items;
        // Same native property types and ranges as CSHCompilerTools.
        PHelper().CreateFloat(items,"Translucency",&L.vert_translucency);
        PHelper().CreateFloat(items,"Ambient",&L.vert_ambient);
        PHelper().CreateFloat(items,"LM density",&L.lm_density,0.01f,20.f);
        PHelper().CreateFlag32(items,"Flags\\Collision",&L.m_Flags,Shader_xrLC::flCollision);
        PHelper().CreateFlag32(items,"Flags\\Rendering",&L.m_Flags,Shader_xrLC::flRendering);
        PHelper().CreateFlag32(items,"Flags\\Optimize UV",&L.m_Flags,Shader_xrLC::flOptimizeUV);
        PHelper().CreateFlag32(items,"Flags\\Vertex light",&L.m_Flags,Shader_xrLC::flLIGHT_Vertex);
        PHelper().CreateFlag32(items,"Flags\\Cast shadow",&L.m_Flags,Shader_xrLC::flLIGHT_CastShadow);
        properties.AssignItems(items);
    }
    bool changed(int i) const {
        return memcmp(&draft[i],&library()[i],sizeof(Shader_xrLC))!=0;
    }
    bool encode(CMemoryWriter& out) {
        if (!valid()) return false;
        out.w(draft.data(),u32(draft.size()*sizeof(Shader_xrLC)));
        IReader reader(out.pointer(),out.size());
        for (const auto& expected:draft) {
            Shader_xrLC item;
            reader.r(&item,sizeof(item));
            if (memcmp(&expected,&item,sizeof(item))) return false;
        }
        return !reader.elapsed();
    }
public:
    bool initialize() {
        draft=library();
        if (!valid()) return false;
        string_path path;
        FS.update_path(path,"$game_data$","shaders_xrlc.xr");
        file=path;
        std::error_code ec;
        loose=fs::exists(file,ec);
        if (ec) return false;
        if (loose) {
            loaded=fs::last_write_time(file,ec);
            std::ifstream src(file,std::ios::binary|std::ios::ate);
            const auto size=draft.size()*sizeof(Shader_xrLC);
            if (ec || !src || src.tellg()!=std::streamoff(size)) return false;
            std::vector<char> disk(size);
            src.seekg(0);
            if (!src.read(disk.data(),size) || memcmp(disk.data(),draft.data(),size)) return false;
        }
        select(0);
        return true;
    }
    void focus(const char* shader) {
        if (!shader || !*shader) return;
        const auto id=EDevice->ShaderXRLC.GetID(shader);
        if (id>=draft.size()) return;
        filter.Clear();
        reveal=true;
        select(int(id));
    }
    bool dirty() override {
        if (library().size()!=draft.size()) return true;
        return memcmp(draft.data(),library().data(),draft.size()*sizeof(Shader_xrLC))!=0;
    }
    bool save() override {
        if (!dirty()) return true;
        CMemoryWriter data;
        if (!encode(data)) return false;
        if (!publish(file,data.pointer(),data.size(),loose ? &loaded : nullptr)) return false;
        // Preserve all pointers into the shared native collection.
        std::copy(draft.begin(),draft.end(),library().begin());
        std::error_code ec;
        loose=true;
        loaded=fs::last_write_time(file,ec);
        UI->RedrawScene();
        return true;
    }
    void record(const Shader_xrLC& prior) {
        if (memcmp(&prior,&draft[index],sizeof(prior))) {
            const auto row=index;
            history.edit<Shader_xrLC>(this,row,prior,draft[row],[this,row](const Shader_xrLC& value){
                static_cast<Shader_xrLC&>(draft[row])=value;
                index=-1;
                select(row);
                reveal=true;
            },ImGui::IsAnyItemActive());
        }
    }
    void tools() override {
        ImGui::BeginDisabled(!changed(index));
        if (ImGui::Button("Reset material")) {
            const Shader_xrLC prior=draft[index];
            draft[index]=library()[index];
            record(prior);
            const auto current=index;
            index=-1;
            select(current);
        }
        ImGui::EndDisabled();
    }
    void center() override {
        filter.Draw("Filter materials",280);
        if (!ImGui::BeginTable("CompileMaterials",6,ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY |
            ImGuiTableFlags_Resizable | ImGuiTableFlags_SizingStretchProp)) return;
        ImGui::TableSetupScrollFreeze(0,1);
        ImGui::TableSetupColumn("Material",0,3.f);
        for (auto label: {"Collision","Rendering","Cast shadow","Vertex light","LM density"})
            ImGui::TableSetupColumn(label,0,1.f);
        ImGui::TableHeadersRow();
        for (int i=0;i<int(draft.size());++i) {
            const auto& item=draft[i];
            if (!filter.PassFilter(item.Name)) continue;
            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(0);
            ImGui::PushID(i);
            const std::string label=std::string(item.Name)+(changed(i) ? " *" : "")+"###row";
            if (ImGui::Selectable(label.c_str(),i==index,ImGuiSelectableFlags_SpanAllColumns)) select(i);
            if (reveal && i==index) {
                ImGui::SetScrollHereY(0.35f);
                reveal=false;
            }
            ImGui::PopID();
            int col=1;
            for (auto flag:{Shader_xrLC::flCollision,Shader_xrLC::flRendering,Shader_xrLC::flLIGHT_CastShadow,Shader_xrLC::flLIGHT_Vertex}) {
                ImGui::TableSetColumnIndex(col++);
                ImGui::TextUnformatted(item.m_Flags.test(flag) ? "Yes" : "No");
            }
            ImGui::TableSetColumnIndex(5);
            ImGui::Text("%.2f",item.lm_density);
        }
        ImGui::EndTable();
    }
    void inspect() override {
        ImGui::TextUnformatted(draft[index].Name);
        const Shader_xrLC prior=draft[index];
        properties.Draw();
        record(prior);
    }
    void unbind() override { properties.ClearProperties(); }
    bool verifyEdit() override {
        auto& flags=draft[index].m_Flags;
        const auto prior=library()[index].m_Flags.flags;
        const auto before=draft[index];
        flags.flags^=Shader_xrLC::flLIGHT_CastShadow;
        record(before);
        Msg("GRE reload compiler=%u expected=%u",unsigned(prior),unsigned(flags.flags));
        CMemoryWriter bytes;
        const int edited=index;
        select((index+1)%draft.size());
        select(edited);
        Msg("GRE compiler materials: entries=%u selected=%s",unsigned(draft.size()),draft[index].Name);
        return !properties.Empty() && dirty() && encode(bytes) && prior==library()[index].m_Flags.flags;
    }
};
}
