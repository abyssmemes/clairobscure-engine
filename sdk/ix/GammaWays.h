#pragma once
// A new location from nothing. A map that came with its places (GammaBsp.h) is put on the scene with the starts of its teams,
// and the ground where people walk is found anew from those starts. The game graph is made by GammaCook, mode "ways".
#include "GammaBsp.h"
#include "GammaCatalog.h"
#include "../LevelEditor/Editor/Tools/AIMap/ESceneAIMapTools.h"
#include "../LevelEditor/Editor/Entry/Sector/Sector.h"

namespace GammaSDK {
struct Ways {
    using Json=nlohmann::json;
    // Down to the ground below, false when there is none
    static bool land(Fvector& p) {
        // A pick with the mouse sees only what is on the screen, this one everything
        SPickQuery hits;
        ObjectList all;
        for (auto it=Scene->FirstObj(OBJCLASS_SCENEOBJECT);it!=Scene->LastObj(OBJCLASS_SCENEOBJECT);++it) all.push_back(*it);
        if (!Scene->RayQuery(hits,Fvector().set(p.x,p.y+.2f,p.z),Fvector().set(0,-1,0),6.f,CDB::OPT_ONLYNEAREST|CDB::OPT_CULL,&all)) return false;
        p.y+=.2f-hits.r_begin()->range;
        return true;
    }
    static std::vector<CSpawnPoint*> starts() {
        std::vector<CSpawnPoint*> list;
        for (auto it=Scene->FirstObj(OBJCLASS_SPAWNPOINT),end=Scene->LastObj(OBJCLASS_SPAWNPOINT);it!=end;++it)
            if (auto* s=smart_cast<CSpawnPoint*>(*it);s && s->m_Type==ptRPoint && s->m_RP_Type==rptActorSpawn) list.push_back(s);
        return list;
    }
    // The model of a map and the starts of its teams. Another map takes the place of the one that stands there
    static bool place(const std::string& ref,const std::filesystem::path& places,Json& reply,std::string& error) {
        for (auto it=Scene->FirstObj(OBJCLASS_SCENEOBJECT);it!=Scene->LastObj(OBJCLASS_SCENEOBJECT);++it)
            if (auto* o=*it;o->RefName() && !_stricmp(o->RefName(),ref.c_str())) { error="The map stands in the scene already"; return false; }
        string256 name;
        Scene->GenObjectName(OBJCLASS_SCENEOBJECT,name,"map");
        auto* map=new CSceneObject(nullptr,name);
        if (!map->SetReference(ref.c_str())) { xr_delete(map); error="The model of the map could not be read"; return false; }
        map->SetLoadedState();
        Scene->AppendObject(map,false);
        map->UpdateTransform();
        int teams[3]={0,0,0};
        std::ifstream in(places);
        const auto list=Json::parse(in,nullptr,false);
        if (list.is_array()) for (auto& one:list) {
            const auto kind=one.value("kind","");
            const int team=kind=="info_player_start"?1:kind=="info_player_deathmatch"?2:0;
            if (!team || !one.contains("position")) continue;
            const auto &p=one["position"],&d=one["direction"];
            Fvector at={p[0].get<float>(),p[1].get<float>(),p[2].get<float>()};
            if (!land(at)) continue;
            Scene->GenObjectName(OBJCLASS_SPAWNPOINT,name,team==1?"start_one":"start_two");
            auto* start=smart_cast<CSpawnPoint*>(Scene->GetOTool(OBJCLASS_SPAWNPOINT)->CreateObject((void*)RPOINT_CHOOSE_NAME,name));
            if (!start) continue;
            start->m_RP_TeamID=u8(team);
            start->SetLoadedState();
            Scene->AppendObject(start,false);
            static_cast<CCustomObject*>(start)->SetPosition(at);
            Fvector look={d[0].get<float>(),0,d[2].get<float>()};
            static_cast<CCustomObject*>(start)->SetRotation(Fvector().set(0,look.getH(),0));
            start->UpdateTransform();
            ++teams[team];
        }
        for (auto it=Scene->FirstObj(OBJCLASS_SECTOR);it!=Scene->LastObj(OBJCLASS_SECTOR);++it)
            if (auto* s=smart_cast<CSector*>(*it);s && s->IsDefault()) { s->CaptureAllUnusedMeshes(); break; }
        Scene->UndoSave();
        reply={{"map",ref},{"starts",{teams[1],teams[2]}}};
        return true;
    }
    // Ground to walk on, spread from every start point over the walls and floors of the scene
    static bool find(Json& reply,std::string& error) {
        auto* map=smart_cast<ESceneAIMapTool*>(Scene->GetTool(OBJCLASS_AIMAP));
        const auto from=starts();
        if (!map) { error="There is no walking map in this scene"; return false; }
        if (from.empty()) { error="Put a start point of players into the scene first"; return false; }
        auto* ground=map->GetSnapList();
        ground->clear();
        for (auto it=Scene->FirstObj(OBJCLASS_SCENEOBJECT);it!=Scene->LastObj(OBJCLASS_SCENEOBJECT);++it) ground->push_back(*it);
        if (ground->empty()) { error="There is no ground in the scene"; return false; }
        map->Clear(true);
        map->IsLoaded=true;
        map->UpdateSnapList();
        map->OnFrame();
        int seeds=0;
        for (auto* s:from) { Fvector p=s->GetPosition(); if (land(p) && map->AddNode(p,false,false,1)>0) ++seeds; }
        if (!seeds) { error="People can not stand on any start point"; return false; }
        if (!map->GenerateMap(false)) { error="The walking map was not made"; return false; }
        const size_t cells=map->Nodes().size();
        std::error_code ec;
        std::filesystem::create_directories("cache",ec);
        const auto p=from.front()->GetPosition();
        std::ofstream("cache/start.txt",std::ios::trunc)<<p.x<<' '<<p.y<<' '<<p.z<<' '<<-from.front()->GetRotation().y<<'\n';
        UI->RedrawScene();
        reply={{"cells",cells},{"starts",from.size()}};
        Msg("GRE ways: %u cells from %u starts",u32(cells),u32(seeds));
        return true;
    }
};
}
