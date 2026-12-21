#pragma once
#include "GammaLibrary.h"
#include <map>

namespace GammaSDK {
// An OMF may be shared by many visuals. Keep edits private to the actor
// until Save. Apply only scalar values in the existing motion definition,
// retaining the key stream, bone remapping, motion marks and extra chunks.
class MotionSettings {
    struct Change { u16 original,edited; };
    std::map<u16,Change> changes;
    int slot=-1;
    static bool locate(CKinematicsAnimated* rig,int slot,fs::path& relative) {
        const char* name=*rig->LL_MotionsSlot(u16(slot)).id();
        if (!name || !*name) return false;
        fs::path path(name);
        if (path.has_root_path() || _stricmp(path.extension().string().c_str(),".omf") ||
            path.string().find_first_of(":|*?")!=std::string::npos) return false;
        relative="meshes";
        for (auto& part:path) {
            if (part==".." || part=="." || part.empty()) return false;
            relative/=part;
        }
        return true;
    }
    bool edit(IReader& source,CKinematicsAnimated* rig,CMemoryWriter& bytes) {
        bytes.w(source.pointer(),source.length());
        IReader copy(bytes.pointer(),bytes.size());
        const u32 length=copy.find_chunk(OGF_S_SMPARAMS);
        if (length<6 || length>copy.elapsed()) return false;
        IReader params(copy.pointer(),length);
        const auto version=params.r_u16();
        if (version<3 || version>xrOGF_SMParamsVersion) return false;
        // The IX runtime already loaded and validated this slot. Use its
        // variable-length definition reader so version 4 marks stay intact.
        string128 name;
        for (u16 n=params.r_u16();n;--n) {
            params.r_stringZ(name,sizeof(name));
            for (u16 bones=params.r_u16();bones;--bones) {
                params.r_stringZ(name,sizeof(name));
                params.r_u32();
            }
        }
        const auto count=params.r_u16();
        size_t applied=0;
        for (unsigned i=0;i<count;++i) {
            params.r_stringZ(name,sizeof(name));
            const u32 flags=params.r_u32();
            if (params.elapsed()<20) return false;
            const auto pos=params.tell();
            CMotionDef def;
            def.Load(&params,flags,version);
            const auto found=changes.find(u16(i));
            if (found==changes.end()) continue;
            auto* motions=rig->LL_Motions(slot);
            xr_strlwr(name);
            const auto item=motions->find(shared_str(name));
            if (item==motions->end() || item->second!=i) return false;
            auto* current=rig->LL_GetMotionDef(MotionID(u16(slot),u16(i)));
            const auto& change=found->second;
            if (def.speed!=change.original || current->speed!=def.speed ||
                current->motion!=def.motion || current->bone_or_part!=def.bone_or_part) return false;
            params.seek(pos);
            const float speed=def.Dequantize(change.edited)+0.0001f;
            memcpy(static_cast<u8*>(params.pointer())+4,&speed,sizeof(speed));
            CMotionDef check;
            check.Load(&params,flags,version);
            if (check.speed!=change.edited || check.marks.size()!=def.marks.size()) return false;
            ++applied;
        }
        return applied==changes.size();
    }
public:
    bool dirty() const { return !changes.empty(); }
    bool editable(CKinematicsAnimated* rig,MotionID id) const {
        fs::path path;
        return (!dirty() || slot==id.slot) && locate(rig,id.slot,path);
    }
    float speed(CKinematicsAnimated* rig,MotionID id) const {
        auto* current=rig->LL_GetMotionDef(id);
        const auto it=changes.find(id.idx);
        return slot==id.slot && it!=changes.end()?current->Dequantize(it->second.edited):current->Speed();
    }
    void set(CKinematicsAnimated* rig,MotionID id,float value) {
        if (!editable(rig,id) || !std::isfinite(value)) return;
        auto* current=rig->LL_GetMotionDef(id);
        slot=id.slot;
        const auto next=current->Quantize(std::clamp(value,0.05f,10.f));
        if (next==current->speed) changes.erase(id.idx);
        else {
            auto& change=changes.try_emplace(id.idx,Change{current->speed,next}).first->second;
            change.edited=next;
        }
    }
    void reset(MotionID id) {
        if (slot==id.slot) changes.erase(id.idx);
    }
    bool write(CKinematicsAnimated* rig,bool save) {
        if (!dirty()) return true;
        fs::path path;
        if (!locate(rig,slot,path)) return false;
        LibraryFile file;
        if (!file.open(path.string().c_str(),true)) return false;
        auto src=file.reader();
        CMemoryWriter bytes;
        if (!edit(src,rig,bytes)) return false;
        if (!save) return true;
        if (!file.commit(bytes)) return false;
        for (auto& [idx,change]:changes)
            rig->LL_GetMotionDef(MotionID(u16(slot),idx))->speed=change.edited;
        changes.clear();
        return true;
    }
};
}
