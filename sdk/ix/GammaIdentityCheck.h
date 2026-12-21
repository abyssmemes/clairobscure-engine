#pragma once
#include "GammaIdentity.h"
#include <fstream>
#include <set>

namespace GammaSDK {
// Opt-in round trip inside the real editor, before window/device startup.
// Read only the base properties of static placements. No model library needed.
inline int checkPlacements() {
    std::ifstream in("scene_object.part", std::ios::binary | std::ios::ate);
    if (!in || in.tellg()<=0 || in.tellg()>128*1024*1024) return 10;
    std::string bytes(static_cast<size_t>(in.tellg()), '\0');
    in.seekg(0);
    if (!in.read(bytes.data(), bytes.size())) return 11;
    IReader reader(bytes.data(), bytes.size());
    CInifile source(&reader);
    if (!source.line_exist("main","objects_count")) return 12;
    const u32 count = source.r_u32("main","objects_count");
    if (!count || count > 1000000) return 13;
    CInifile saved("",false,false,false);
    for (u32 i=0; i<count; ++i) {
        string64 key;
        xr_sprintf(key, "object_%u", i);
        if (!source.line_exist(key, "name")) return 14;
        CSceneObject item(nullptr,nullptr);
        if (!item.CCustomObject::LoadLTX(source,key)) return 15;
        if (i == 0) {
            item.SetName("gre_renamed");
            item.FPosition.x += 1.25f;
        }
        item.CCustomObject::SaveLTX(saved,key);
    }
    CMemoryWriter initial;
    saved.save_as(initial);
    IReader first(initial.pointer(),initial.size());
    CInifile roundOne(&first);
    CInifile next("",false,false,false);
    for (u32 i=0; i<count; ++i) {
        string64 key, dst;
        xr_sprintf(key,"object_%u",i);
        xr_sprintf(dst,"moved_%u",count-i);
        CSceneObject item(nullptr,nullptr);
        if (!item.CCustomObject::LoadLTX(roundOne,key)) return 16;
        CMemoryWriter stream;
        item.CCustomObject::SaveStream(stream);
        IReader undo(stream.pointer(),stream.size());
        CSceneObject restored(nullptr,nullptr);
        if (!restored.CCustomObject::LoadStream(undo) || restored.GammaId!=item.GammaId) return 17;
        restored.CCustomObject::SaveLTX(next,dst);
        Instantiate asCopy;
        IReader clip(stream.pointer(),stream.size());
        CSceneObject copy(nullptr,nullptr);
        if (!copy.CCustomObject::LoadStream(clip) || copy.GammaId==item.GammaId) return 18;
    }
    CMemoryWriter finalData;
    next.save_as(finalData);
    IReader second(finalData.pointer(),finalData.size());
    CInifile roundTwo(&second);
    std::set<std::string> unique;
    for (u32 i=0; i<count; ++i) {
        string64 key, dst;
        xr_sprintf(key,"object_%u",i);
        xr_sprintf(dst,"moved_%u",count-i);
        CSceneObject item(nullptr,nullptr);
        if (!item.CCustomObject::LoadLTX(roundTwo,dst)) return 19;
        char uuid[40];
        generate_guid(item.GammaId,uuid,sizeof(uuid));
        if (strcmp(saved.r_string(key,"gamma_id"),uuid) || !unique.insert(uuid).second) return 20;
        auto pos=source.r_fvector3(key,"position");
        if (i==0) pos.x+=1.25f;
        if (!item.FPosition.similar(pos,0.0001f) ||
            !item.FRotation.similar(source.r_fvector3(key,"rotation"),0.0001f) ||
            !item.FScale.similar(source.r_fvector3(key,"scale"),0.0001f)) return 21;
        if (i==0 && strcmp(item.GetName(),"gre_renamed")) return 22;
    }
    return 0;
}
}
