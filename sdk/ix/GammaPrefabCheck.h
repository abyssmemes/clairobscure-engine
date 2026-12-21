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
        if (update) Scene->UndoSave();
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
    ObjectList banks;
    CGroupObject* parent=nullptr;
    for (auto* item:Scene->ListObj(OBJCLASS_GROUP)) {
        if (!strcmp(item->GetName(),"marsh")) parent=static_cast<CGroupObject*>(item);
        if (!strcmp(item->GetName(),"left_bank")) banks.push_front(item);
        if (!strcmp(item->GetName(),"right_bank")) banks.push_back(item);
    }
    if (banks.size()!=2) return false;
    if (first) {
        if (parent) return false;
        parent=static_cast<CGroupObject*>(groups->CreateObject(nullptr,"marsh"));
        parent->GroupObjects(banks);
        Scene->AppendObject(parent,false);
        if (parent->ObjectInGroupCount()!=2 || parent->GammaCanContain(parent) ||
            static_cast<CGroupObject*>(banks.front())->GammaCanContain(parent) ||
            parent->GammaSaveTemplate(path.string().c_str()) ||
            !parent->GammaSaveTemplate((Prefab::library()/"marsh.group").string().c_str())) return false;
        ObjectList leaves;
        static_cast<CGroupObject*>(banks.front())->GetObjects(leaves);
        auto pos=parent->GetPosition(),before=leaves.front()->GetPosition();
        auto moved=pos;
        moved.x+=3.f;
        before.x+=3.f;
        parent->NumSetPosition(moved);
        if (!leaves.front()->GetPosition().similar(before,0.002f)) return false;
        parent->NumSetPosition(pos);
        if (!parent->UpdateReference(true)) return false;
    }
    if (!parent || parent->GetObjects(banks)!=2 || banks.front()->GetOwner()!=parent ||
        banks.back()->GetOwner()!=parent || !parent->RefCompare("marsh")) return false;
    ObjectList leaves;
    for (auto* bank:banks) {
        if (bank->FClassID!=OBJCLASS_GROUP || static_cast<CGroupObject*>(bank)->GetObjects(leaves)!=2 ||
            leaves.front()->GetOwner()!=bank || leaves.back()->GetOwner()!=bank) return false;
    }
    char treeId[40];
    Msg("GRE nested scene %s",generate_guid(parent->GammaId,treeId,sizeof(treeId)));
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
    if (update) {
        const auto total=Scene->ObjCount();
        const auto rootId=parent->GammaId;
        const auto leafId=leaves.front()->GammaId;
        auto matches=[&](float expected) {
            if (Scene->ObjCount()!=total || Scene->ListObj(OBJCLASS_SECTOR).size()!=118 ||
                Scene->ListObj(OBJCLASS_PORTAL).size()!=495 || Scene->ListObj(OBJCLASS_SPAWNPOINT).size()!=2138)
                return false;
            for (auto* item:Scene->ListObj(OBJCLASS_GROUP)) {
                if (item->GammaId!=rootId) continue;
                ObjectList nested,children;
                if (static_cast<CGroupObject*>(item)->GetObjects(nested)!=2 ||
                    static_cast<CGroupObject*>(nested.back())->GetObjects(children)!=2) return false;
                return children.front()->GammaId==leafId && children.front()->GetOwner()==nested.back() &&
                    std::abs(children.front()->GetScale().y-expected)<0.001f;
            }
            return false;
        };
        if (!history.command || !history.command(false) || !matches(scale.y)) return false;
        if (!history.command(true) || !matches(scale.y+0.5f)) return false;
        Msg("GRE history: nested template refresh undo/redo verified");
    }
    if (writing) {
        groups->SetChanged(true);
        Scene->Modified();
    }
    return true;
}
}
