#pragma once
#include "GammaLibrary.h"
#include "../xrECore/Engine/XrGameMaterialLibraryEditors.h"

namespace GammaSDK {
class GameMaterials final : public Asset {
    LibraryFile file;
    std::vector<SGameMtlEditor> draft;
    UIPropertiesForm properties;
    ImGuiTextFilter filter;
    bool reveal=false;
    int index=-1;

    static auto& live(int i) { return *GameMaterialLibraryEditors->GetMaterialByIdx(u16(i)); }
    static bool equal(const SGameMtl& a,const SGameMtl& b) {
        return a.ID==b.ID && a.m_Name==b.m_Name && a.m_Desc==b.m_Desc &&
            a.Flags.get()==b.Flags.get() && a.fPHFriction==b.fPHFriction &&
            a.fPHDamping==b.fPHDamping && a.fPHSpring==b.fPHSpring &&
            a.fPHBounceStartVelocity==b.fPHBounceStartVelocity && a.fPHBouncing==b.fPHBouncing &&
            a.fFlotationFactor==b.fFlotationFactor && a.fShootFactor==b.fShootFactor &&
            a.fShootFactorMP==b.fShootFactorMP && a.fBounceDamageFactor==b.fBounceDamageFactor &&
            a.fInjuriousSpeed==b.fInjuriousSpeed && a.fVisTransparencyFactor==b.fVisTransparencyFactor &&
            a.fSndOcclusionFactor==b.fSndOcclusionFactor && a.fDensityFactor==b.fDensityFactor;
    }
    bool changed(int i) const { return !equal(draft[i],live(i)); }
    void select(int next) {
        if (index==next) return;
        properties.ClearProperties();
        index=next;
        PropItemVec items;
        draft[index].FillProp(items,nullptr);
        properties.AssignItems(items);
    }
    bool encode(CMemoryWriter& out) {
        if (draft.size()!=GameMaterialLibraryEditors->CountMaterial()) return false;
        auto src=file.reader();
        unsigned count=0;
        auto write=[&](unsigned i,IReader& row,CMemoryWriter& dst) {
            if (i>=draft.size()) return false;
            auto& item=draft[i];
            const auto& current=live(i);
            if (item.ID!=current.ID || item.m_Name!=current.m_Name) return false;
            ++count;
            if (!changed(i)) {
                dst.w(row.pointer(),row.length());
                return true;
            }
            // Do not downgrade custom records, optional chunks or extensions.
            // Only replace a record which the stock serializer can round-trip.
            SGameMtlEditor before;
            static_cast<SGameMtl&>(before)=current;
            CMemoryWriter prior;
            before.Save(prior);
            if (row.length()!=prior.size() || memcmp(row.pointer(),prior.pointer(),prior.size())) return false;
            CMemoryWriter updated;
            auto next=item;
            next.Save(updated);
            IReader check(updated.pointer(),updated.size());
            SGameMtl readback;
            readback.Load(check);
            if (!equal(next,readback)) return false;
            dst.w(updated.pointer(),updated.size());
            return true;
        };
        return rewriteTable(src,out,GAMEMTLS_CHUNK_MTLS,write) && count==draft.size();
    }
public:
    bool initialize() {
        if (!GameMaterialLibraryEditors || !file.open(GAMEMTL_FILENAME)) return false;
        const auto count=GameMaterialLibraryEditors->CountMaterial();
        if (!count || count>=65535) return false;
        draft.resize(count);
        for (unsigned i=0;i<count;++i) static_cast<SGameMtl&>(draft[i])=live(i);
        select(0);
        return true;
    }
    void focus(const char* name) {
        if (!name || !*name) return;
        for (int i=0;i<int(draft.size());++i) if (!_stricmp(*draft[i].m_Name,name)) {
            filter.Clear();
            reveal=true;
            select(i);
            break;
        }
    }
    bool dirty() override {
        if (draft.size()!=GameMaterialLibraryEditors->CountMaterial()) return true;
        for (int i=0;i<int(draft.size());++i) if (changed(i)) return true;
        return false;
    }
    bool save() override {
        if (!dirty()) return true;
        CMemoryWriter encoded;
        if (!encode(encoded) || !file.commit(encoded)) return false;
        for (int i=0;i<int(draft.size());++i) if (changed(i)) {
            CMemoryWriter record;
            draft[i].Save(record); // IX derives gameplay flags from the edited factors.
            live(i)=draft[i];
        }
        properties.setModified(false);
        UI->RedrawScene();
        return true;
    }
    void record(const SGameMtl& prior) {
        if (!equal(prior,draft[index])) {
            const auto row=index;
            history.edit<SGameMtl>(this,row,prior,draft[row],[this,row](const SGameMtl& value){
                static_cast<SGameMtl&>(draft[row])=value;
                index=-1;
                select(row);
                reveal=true;
            },ImGui::IsAnyItemActive());
        }
    }
    void tools() override {
        ImGui::BeginDisabled(!changed(index));
        if (ImGui::Button("Reset material")) {
            const SGameMtl prior=draft[index];
            static_cast<SGameMtl&>(draft[index])=live(index);
            record(prior);
            properties.setModified(false);
        }
        ImGui::EndDisabled();
    }
    void center() override {
        filter.Draw("Filter materials",280);
        if (!ImGui::BeginTable("GameMaterials",5,ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY |
            ImGuiTableFlags_Resizable | ImGuiTableFlags_SizingStretchProp)) return;
        ImGui::TableSetupScrollFreeze(0,1);
        ImGui::TableSetupColumn("Material",0,3.f);
        for (auto title:{"Friction","Bounce","Passable","Liquid"}) ImGui::TableSetupColumn(title,0,1.f);
        ImGui::TableHeadersRow();
        for (int i=0;i<int(draft.size());++i) {
            auto& item=draft[i];
            if (!filter.PassFilter(*item.m_Name)) continue;
            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(0);
            ImGui::PushID(i);
            const auto label=std::string(*item.m_Name)+(changed(i) ? " *" : "")+"###material";
            if (ImGui::Selectable(label.c_str(),i==index,ImGuiSelectableFlags_SpanAllColumns)) select(i);
            if (reveal && i==index) {
                ImGui::SetScrollHereY(0.35f);
                reveal=false;
            }
            ImGui::PopID();
            ImGui::TableSetColumnIndex(1); ImGui::Text("%.3f",item.fPHFriction);
            ImGui::TableSetColumnIndex(2); ImGui::Text("%.3f",item.fPHBouncing);
            ImGui::TableSetColumnIndex(3); ImGui::TextUnformatted(item.Flags.test(SGameMtl::flPassable)?"Yes":"No");
            ImGui::TableSetColumnIndex(4); ImGui::TextUnformatted(item.Flags.test(SGameMtl::flLiquid)?"Yes":"No");
        }
        ImGui::EndTable();
    }
    void inspect() override {
        ImGui::TextUnformatted(*draft[index].m_Name);
        const SGameMtl prior=draft[index];
        properties.Draw();
        record(prior);
    }
    void unbind() override { properties.ClearProperties(); }
    bool verifyEdit() override {
        auto& item=draft[index];
        Msg("GRE game materials: entries=%u selected=%s",unsigned(draft.size()),*item.m_Name);
        const float prior=item.fPHFriction;
        item.fPHFriction+=0.125f;
        Msg("GRE reload friction=%.5f expected=%.5f",prior,item.fPHFriction);
        CMemoryWriter encoded;
        return !properties.Empty() && dirty() && encode(encoded) && live(index).fPHFriction==prior;
    }
};
}
