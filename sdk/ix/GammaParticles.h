#pragma once
#include "GammaAsset.h"
#include "Viewports/ViewportParticle.h"
#include <fstream>

namespace GammaSDK {
// IX Save() upgrades the entire library to Extended. AXR reads Original.
// Retain the original container and all action lists, including editor data
// from other tools. Only replace existing fixed-size properties by name.
class Particles final : public Asset {
    CViewportParticle& viewport;
    PS::CPEDef* effect;
    PS::CPGDef* group;
    PS::CPEDef draft;
    PS::CPGDef sequence;

    bool limited() const { return effect && effect->m_Flags.is(PS::CPEDef::dfTimeLimit); }
    void replay() {
        viewport.restart(effect ? &draft : nullptr,group ? &sequence : nullptr);
    }
    template<typename Field, typename Value>
    static bool change(IReader& entry, Field field, Value before, Value after) {
        bool packed=false;
        if (entry.find_chunk(field,&packed)!=sizeof(Value) || packed) return false;
        auto* data=entry.pointer();
        if (memcmp(data,&before,sizeof(Value))) return false;
        memcpy(data,&after,sizeof(Value));
        return true;
    }
    bool encode(std::vector<u8>& bytes) {
        IReader library(bytes.data(),bytes.size());
        if (library.find_chunk(PS::Chunks::VERSION)!=sizeof(u16)) return false;
        const auto version=library.r_enum<PS::Version>();
        if (version!=PS::Version::Original && version!=PS::Version::Extended) return false;
        const auto block=version==PS::Version::Original ?
            (effect ? PS::Chunks::ORIGINAL_SECONDGEN : PS::Chunks::ORIGINAL_THIRDGEN) :
            (effect ? PS::Chunks::EXTENDED_PE : PS::Chunks::EXTENDED_PG);
        bool packed=false;
        const auto size=library.find_chunk(block,&packed);
        if (size<=0 || packed || size>library.elapsed()) return false;
        IReader entries(library.pointer(),size);
        const char* name=effect ? effect->Name() : *group->m_Name;
        while (entries.elapsed()>=8) {
            const u32 id=entries.r_u32();
            const u32 length=entries.r_u32();
            if (length>entries.elapsed() || (id&0x80000000u)) return false;
            IReader entry(entries.pointer(),length);
            entries.advance(length);
            const auto n=entry.find_chunk(effect ? u32(PS::PE::Chunks::NAME) : u32(PS::PG::Chunks::NAME),&packed);
            if (packed || n<1 || n>entry.elapsed()) return false;
            if (n!=strlen(name)+1 || memcmp(entry.pointer(),name,n)) continue;
            if (effect) {
                if (!change(entry,PS::PE::Chunks::EFFECTDATA,effect->m_MaxParticles,draft.m_MaxParticles)) return false;
                if (limited() && !change(entry,PS::PE::Chunks::TIMELIMIT,effect->m_fTimeLimit,draft.m_fTimeLimit)) return false;
                PS::CPEDef readback;
                entry.seek(0);
                return readback.LoadOriginal(entry) && readback.m_MaxParticles==draft.m_MaxParticles &&
                    (!limited() || readback.m_fTimeLimit==draft.m_fTimeLimit) &&
                    readback.m_Actions.size()==effect->m_Actions.size() &&
                    !memcmp(readback.m_Actions.pointer(),effect->m_Actions.pointer(),effect->m_Actions.size());
            }
            if (!change(entry,PS::PG::Chunks::TIME_LIMIT,group->m_fTimeLimit,sequence.m_fTimeLimit)) return false;
            PS::CPGDef readback;
            entry.seek(0);
            return readback.LoadOriginal(entry) && readback.m_fTimeLimit==sequence.m_fTimeLimit &&
                readback.m_Effects.size()==group->m_Effects.size();
        }
        return false;
    }
    bool write(bool publishChanges) {
        string_path fn;
        FS.update_path(fn,"$game_data$","particles.xr");
        const fs::path file(fn);
        std::error_code ec;
        const bool loose=fs::exists(file,ec);
        if (ec) return false;
        std::vector<u8> bytes;
        fs::file_time_type time;
        if (loose) {
            time=fs::last_write_time(file,ec);
            std::ifstream input(file,std::ios::binary|std::ios::ate);
            if (ec || !input || input.tellg()<=0 || input.tellg()>256*1024*1024) return false;
            bytes.resize(static_cast<size_t>(input.tellg()));
            input.seekg(0);
            if (!input.read(reinterpret_cast<char*>(bytes.data()),bytes.size())) return false;
        } else {
            auto* input=FS.r_open(fn);
            if (!input) return false;
            const auto* first=static_cast<const u8*>(input->pointer());
            bytes.assign(first,first+input->length());
            FS.r_close(input);
        }
        if (!encode(bytes)) return false;
        if (!publishChanges) return true;
        if (!publish(file,bytes.data(),bytes.size(),loose ? &time : nullptr)) return false;
        if (effect) {
            effect->m_MaxParticles=draft.m_MaxParticles;
            if (limited()) effect->m_fTimeLimit=draft.m_fTimeLimit;
        } else group->m_fTimeLimit=sequence.m_fTimeLimit;
        return true;
    }

public:
    Particles(CViewportParticle& view,PS::CPEDef* pe,PS::CPGDef* pg):
        viewport(view),effect(pe),group(pg) {}
    bool initialize() {
        CMemoryWriter source;
        if (effect) effect->Save(source);
        else group->Save(source);
        IReader input(source.pointer(),source.size());
        if (effect) {
            if (!draft.LoadOriginal(input)) return false;
            draft.CreateShader();
            viewport.OpenModel(&draft);
        } else {
            if (!sequence.LoadOriginal(input)) return false;
            viewport.OpenModel(&sequence);
        }
        return true;
    }
    ~Particles() override { if (effect) draft.DestroyShader(); }
    bool dirty() override {
        return effect ? draft.m_MaxParticles!=effect->m_MaxParticles ||
            (limited() && draft.m_fTimeLimit!=effect->m_fTimeLimit) : sequence.m_fTimeLimit!=group->m_fTimeLimit;
    }
    bool save() override { return !dirty() || write(true); }
    void tools() override {
        if (ImGui::Button("Replay")) replay();
    }
    void inspect() override {
        const auto state=[this](){return std::make_pair(effect?draft.m_MaxParticles:0,
            group?sequence.m_fTimeLimit:draft.m_fTimeLimit);};
        const auto before=state();
        if (effect) {
            ImGui::DragInt("Max particles",&draft.m_MaxParticles,1,1,100000,"%d",ImGuiSliderFlags_AlwaysClamp);
            if (ImGui::IsItemDeactivatedAfterEdit()) replay();
        }
        if (group || limited()) {
            float* seconds=group ? &sequence.m_fTimeLimit : &draft.m_fTimeLimit;
            ImGui::DragFloat("Duration (s)",seconds,0.05f,0.01f,10000.f,"%.2f",ImGuiSliderFlags_AlwaysClamp);
            if (ImGui::IsItemDeactivatedAfterEdit()) replay();
        }
        if (before!=state()) history.edit(this,0,before,state(),[this](const auto& value){
            if (effect) draft.m_MaxParticles=value.first;
            (group?sequence.m_fTimeLimit:draft.m_fTimeLimit)=value.second;
            replay();
        },ImGui::IsAnyItemActive());
    }
    bool verifyEdit() override {
        if (effect) draft.m_MaxParticles=effect->m_MaxParticles>1 ? effect->m_MaxParticles-1 : 2;
        else sequence.m_fTimeLimit+=0.25f;
        if (effect) Msg("GRE reload effect=%d expected=%d",effect->m_MaxParticles,draft.m_MaxParticles);
        else Msg("GRE reload group=%.5f expected=%.5f",group->m_fTimeLimit,sequence.m_fTimeLimit);
        replay();
        return dirty() && write(false);
    }
};
}
