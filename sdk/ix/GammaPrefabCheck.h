#pragma once
#include "GammaGroupResource.h"

namespace GammaSDK {
// Only reached under check-editor-project's private import and write guards.
inline bool checkPrefabFiles(bool writing) {
    const bool first=strstr(Core.Params,"-gamma-create-group")!=nullptr;
    const bool update=strstr(Core.Params,"-gamma-update-group")!=nullptr;
    const bool reopen=strstr(Core.Params,"-gamma-reopen-group")!=nullptr;
    if (!first && !update && !reopen) return true;
    if (writing==reopen) return false;
    const char* ref=first?"grove":"bank";
    const auto path=Prefab::library()/(std::string(ref)+".group");
    auto* groups=Scene->GetOTool(OBJCLASS_GROUP);
    ObjectList members;
    for (auto* item:Scene->ListObj(OBJCLASS_SCENEOBJECT)) {
        if (item->GetOwner()) continue;
        if (!strcmp(item->GetName(),"zaton_tree_0_0000")) members.push_front(item);
        if (!strcmp(item->GetName(),"zaton_tree_0_0001")) members.push_back(item);
        if (members.size()==2) break;
    }
    if (members.size()!=2) return false;
    auto* a=members.front();
    const Fvector scale=a->GetScale();
    if (writing) {
        if (first==fs::exists(path)) return false;
        CGroupObject source(nullptr,ref);
        source.FParentTools=groups;
        source.GroupObjects(members);
        auto changed=scale;
        if (update) changed.y+=0.5f;
        a->SetScale(changed);
        const bool saved=source.GammaSaveTemplate(path.string().c_str());
        a->SetScale(scale);
        source.UngroupObjects();
        if (!saved) return false;
        if (update && (!reimport.waitForPublication(path) ||
            reimport.drain(true,[](const fs::path&,fs::file_time_type){})!=2)) return false;
    }
    auto id=Prefab::identity(path);
    if (id==xrGUID{}) return false;
    for (int i=0;i<2;++i) {
        const char* name=i?"right_bank":"left_bank";
        CGroupObject* instance=nullptr;
        if (first) {
            instance=static_cast<CGroupObject*>(groups->CreateObject(nullptr,name));
            if (!instance->SetReference(ref)) {
                xr_delete(instance);
                return false;
            }
            Fvector pos=a->GetPosition();
            pos.x+=float(4+i*4);
            instance->NumSetPosition(pos);
            Scene->AppendObject(instance,false);
        } else {
            for (auto* object:Scene->ListObj(OBJCLASS_GROUP))
                if (!strcmp(object->GetName(),name)) instance=static_cast<CGroupObject*>(object);
            if (!instance || instance->GammaSource!=id ||
                !instance->RefCompare("bank")) return false;
        }
        ObjectList children;
        if (!instance->RefCompare(ref) || instance->GammaSource!=id ||
            instance->GetObjects(children)!=2) return false;
        auto* child=children.front();
        const auto expectedRef=first?"levels\\zaton\\zaton_tree_0":"levels\\zaton\\swamp_tree";
        for (auto* member:children)
            if (!member->RefName() || _stricmp(member->RefName(),expectedRef)) return false;
        auto expected=scale;
        if (i==0) {
            expected.x+=0.25f;
            if (first) {
                child->m_CO_Flags.set(Prefab::keepScale,true);
                child->SetScale(expected);
            }
            if (!child->m_CO_Flags.test(Prefab::keepScale)) return false;
        } else if (!first) expected.y+=0.5f;
        char parent[40],one[40],two[40],asset[40];
        Msg("GRE group file %s %s %s %s %s scale %.5f %.5f",name,
            generate_guid(id,asset,sizeof(asset)),generate_guid(instance->GammaId,parent,sizeof(parent)),
            generate_guid(child->GammaId,one,sizeof(one)),generate_guid(children.back()->GammaId,two,sizeof(two)),
            child->GetScale().x,child->GetScale().y);
        if (!child->GetScale().similar(expected,0.001f)) return false;
    }
    if (first) {
        const auto dir=fs::current_path()/"rawdata"/"objects"/"levels"/"zaton";
        std::error_code ec;
        for (const auto* suffix:{".object.xrf.json",".object"}) {
            fs::rename(dir/(std::string("zaton_tree_1")+suffix),dir/(std::string("wet_tree")+suffix),ec);
            if (ec) return false;
        }
        if (!reimport.waitForPublication(dir/"wet_tree.object")) return false;
        reimport.drain(true,[](const fs::path&,fs::file_time_type){});
    }
    if (writing) {
        groups->SetChanged(true);
        Scene->Modified();
    }
    return true;
}
}
