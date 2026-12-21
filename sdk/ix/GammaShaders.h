#pragma once
#include "GammaLibrary.h"

namespace GammaSDK {
// The native shader editor normally serializes the entire IX palette.
// Keep CoP's versions, private descriptors and unused records intact.
// Bind the IX property controls to aligned copies of the xrP values.
// Defer surface invalidation until ImGui has finished the submitted frame.
inline std::set<std::string> changedShaders;
class EngineShaders final : public Asset {
    struct Field {
        u32 type=0,offset=0;
        xr_string key;
        xrP_Integer integer;
        xrP_Float real;
        xrP_BOOL toggle;
        xrP_TOKEN token;
        std::vector<TokenValueSH::Item> choices;
        string64 name{};
        std::vector<u8> initial;
        void* value() {
            switch (type) {
            case xrPID_TOKEN:return &token.IDselected;
            case xrPID_INTEGER:return &integer.value;
            case xrPID_FLOAT:return &real.value;
            case xrPID_BOOL:return &toggle.value;
            default:return name;
            }
        }
        bool changed() { return memcmp(value(),initial.data(),initial.size())!=0; }
        void accept() { memcpy(initial.data(),value(),initial.size()); }
        void bind(PropItemVec& items) {
            auto& p=PHelper();
            auto label=key.c_str();
            switch(type) {
            case xrPID_INTEGER:p.CreateS32(items,label,&integer.value,integer.min,integer.max,1);break;
            case xrPID_FLOAT:p.CreateFloat(items,label,&real.value,real.min,real.max,0.01f,2);break;
            case xrPID_BOOL:p.CreateBOOL(items,label,&toggle.value);break;
            case xrPID_TOKEN:p.CreateTokenSH(items,label,&token.IDselected,choices.data(),token.Count);break;
            case xrPID_TEXTURE:p.CreateTexture(items,label,name,sizeof(name));break;
            default:p.CreateCaption(items,label,name);break;
            }
        }
    };
    struct Record {
        CBlender_DESC desc;
        std::vector<Field> fields;
        bool changed() {
            for (auto& f:fields) if (f.changed()) return true;
            return false;
        }
        bool parse(IReader& row) {
            if (row.elapsed()<sizeof(desc)) return false;
            row.r(&desc,sizeof(desc));
            if (!memchr(desc.cName,0,sizeof(desc.cName)) || !desc.cName[0]) return false;
            xr_string group;
            while (row.elapsed()) {
                if (row.elapsed()<5) return false;
                const auto type=row.r_u32();
                auto* key=static_cast<const char*>(row.pointer());
                auto* end=static_cast<const char*>(memchr(key,0,row.elapsed()));
                if (!end || end-key>255) return false;
                row.advance(u32(end-key+1));
                if (type==xrPID_MARKER) {group=key;continue;}
                auto& f=fields.emplace_back();
                f.type=type;
                f.key=group.empty()?xr_string(key):group+"\\"+key;
                f.offset=row.tell();
                auto take=[&](auto& v) {
                    if (row.elapsed()<sizeof(v)) return false;
                    row.r(&v,sizeof(v));
                    return true;
                };
                switch(type) {
                case xrPID_INTEGER:
                    if (!take(f.integer) || f.integer.max<f.integer.min) return false;
                    break;
                case xrPID_FLOAT:
                    if (!take(f.real) || !std::isfinite(f.real.value) || !std::isfinite(f.real.min) ||
                        !std::isfinite(f.real.max) || f.real.max<f.real.min) return false;
                    break;
                case xrPID_BOOL:if (!take(f.toggle)) return false;break;
                case xrPID_TOKEN:{
                    if (!take(f.token) || !f.token.Count || f.token.Count>1024) return false;
                    f.choices.resize(f.token.Count);
                    bool valid=false;
                    for (auto& item:f.choices) {
                        if (!take(item) || !memchr(item.str,0,sizeof(item.str))) return false;
                        valid|=item.ID==f.token.IDselected;
                    }
                    if (!valid) return false;
                    break;
                }
                case xrPID_TEXTURE:case xrPID_CONSTANT:case xrPID_MATRIX:
                    if (!take(f.name) || !memchr(f.name,0,sizeof(f.name))) return false;
                    break;
                default:return false;
                }
                f.initial.resize(type<=xrPID_TEXTURE ? sizeof(f.name) : sizeof(u32));
                f.accept();
            }
            return true;
        }
    };
    LibraryFile file;
    std::vector<Record> records;
    UIPropertiesForm properties;
    ImGuiTextFilter filter;
    bool reveal=false;
    int index=-1;
    void select(int next) {
        if (next==index) return;
        properties.ClearProperties();
        index=next;
        PropItemVec items;
        for (auto& f:records[index].fields) f.bind(items);
        properties.AssignItems(items);
    }
    bool encode(CMemoryWriter& out) {
        auto src=file.reader();
        unsigned count=0;
        auto write=[&](unsigned i,IReader& row,CMemoryWriter& dst) {
            if (i>=records.size()) return false;
            ++count;
            auto& record=records[i];
            auto* input=static_cast<const u8*>(row.pointer());
            if (!record.changed()) {dst.w(input,row.length()); return true;}
            std::vector<u8> bytes(input,input+row.length());
            for (auto& f:record.fields) if (f.changed()) {
                if (f.offset+f.initial.size()>bytes.size() ||
                    memcmp(input+f.offset,f.initial.data(),f.initial.size())) return false;
                memcpy(bytes.data()+f.offset,f.value(),f.initial.size());
            }
            IReader check(bytes.data(),u32(bytes.size()));
            Record decoded;
            if (!decoded.parse(check) || decoded.fields.size()!=record.fields.size()) return false;
            for (size_t n=0;n<record.fields.size();++n) {
                auto& field=record.fields[n];
                if (memcmp(decoded.fields[n].value(),field.value(),field.initial.size())) return false;
            }
            dst.w(bytes.data(),u32(bytes.size()));
            return true;
        };
        return rewriteTable(src,out,2,write) && count==records.size();
    }
public:
    bool initialize() {
        if (!file.open("shaders.xr")) return false;
        auto src=file.reader();
        auto* all=src.open_chunk(2);
        if (!all) return false;
        while (auto* row=all->open_chunk(u32(records.size()))) {
            auto& record=records.emplace_back();
            if (!record.parse(*row)) {
                Msg("! GRE shader: unsupported record %u",unsigned(records.size()-1));
                row->close();
                all->close();
                return false;
            }
            row->close();
        }
        all->close();
        if (records.empty()) return false;
        select(0);
        return true;
    }
    void focus(const char* name) {
        if (!name || !*name) return;
        for (int i=0;i<int(records.size());++i) if (!_stricmp(name,records[i].desc.cName)) {
            filter.Clear();
            reveal=true;
            select(i);
            break;
        }
    }
    bool dirty() override {
        for (auto& r:records) if (r.changed()) return true;
        return false;
    }
    bool save() override {
        if (!dirty()) return true;
        CMemoryWriter bytes;
        if (!encode(bytes) || !file.commit(bytes)) return false;
        auto src=file.reader();
        auto* all=src.open_chunk(2);
        for (u32 i=0;i<records.size();++i) {
            auto& record=records[i];
            if (!record.changed()) continue;
            auto* live=EDevice->Resources->_FindBlender(record.desc.cName);
            if (live && live->getDescription().CLS==record.desc.CLS) {
                auto* row=all->open_chunk(i);
                live->Load(*row,record.desc.version);
                changedShaders.emplace(record.desc.cName);
                row->close();
            }
            for (auto& f:record.fields) f.accept();
        }
        all->close();
        properties.setModified(false);
        UI->RedrawScene();
        return true;
    }
    std::vector<u8> values() {
        std::vector<u8> data;
        for (auto& field:records[index].fields) {
            const auto* p=static_cast<const u8*>(field.value());
            data.insert(data.end(),p,p+field.initial.size());
        }
        return data;
    }
    void record(const std::vector<u8>& before) {
        const auto after=values();
        if (before==after) return;
        const auto row=index;
        history.edit(this,row,before,after,[this,row](const auto& data){
            auto* bytes=data.data();
            for (auto& f:records[row].fields) {
                memcpy(f.value(),bytes,f.initial.size());
                bytes+=f.initial.size();
            }
            index=-1;
            select(row);
            reveal=true;
        },ImGui::IsAnyItemActive());
    }
    void tools() override {
        ImGui::BeginDisabled(!records[index].changed());
        if (ImGui::Button("Reset shader")) {
            const auto before=values();
            for (auto& f:records[index].fields) memcpy(f.value(),f.initial.data(),f.initial.size());
            properties.setModified(false);
            record(before);
        }
        ImGui::EndDisabled();
    }
    void center() override {
        filter.Draw("Filter shaders",280);
        if (!ImGui::BeginTable("EngineShaders",2,ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY |
            ImGuiTableFlags_Resizable)) return;
        ImGui::TableSetupScrollFreeze(0,1);
        ImGui::TableSetupColumn("Shader");
        ImGui::TableSetupColumn("Base texture");
        ImGui::TableHeadersRow();
        for (int i=0;i<int(records.size());++i) {
            auto& record=records[i];
            if (!filter.PassFilter(record.desc.cName)) continue;
            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(0);
            ImGui::PushID(i);
            const auto label=std::string(record.desc.cName)+(record.changed()?" *":"")+"###shader";
            if (ImGui::Selectable(label.c_str(),i==index,ImGuiSelectableFlags_SpanAllColumns)) select(i);
            if (reveal && i==index) {
                ImGui::SetScrollHereY(0.35f);
                reveal=false;
            }
            ImGui::PopID();
            ImGui::TableSetColumnIndex(1);
            for (auto& f:record.fields) if (f.type==xrPID_TEXTURE) {
                ImGui::TextUnformatted(f.name);
                break;
            }
        }
        ImGui::EndTable();
    }
    void inspect() override {
        ImGui::TextUnformatted(records[index].desc.cName);
        const auto before=values();
        properties.Draw();
        record(before);
    }
    void unbind() override { properties.ClearProperties(); }
    bool verifyEdit() override {
        auto& record=records[index];
        Msg("GRE engine shaders: entries=%u selected=%s",unsigned(records.size()),record.desc.cName);
        for (auto& f:record.fields) if (f.type==xrPID_INTEGER && f.integer.min<f.integer.max) {
            const auto prior=f.integer.value;
            f.integer.value=prior==f.integer.max?f.integer.min:prior+1;
            Msg("GRE reload priority=%d expected=%d",prior,f.integer.value);
            CMemoryWriter bytes;
            return !properties.Empty() && dirty() && encode(bytes);
        }
        return false;
    }
};
}
