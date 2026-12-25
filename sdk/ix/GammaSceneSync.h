#pragma once
// The game starts from the scene. It reads the things of a level from the common file of GAMMA, which the editor does not
// rebuild, so the editor compares the open scene with what that file holds and gives the game the difference: at the
// start as a list, later at every change. Terrain, walls, lights and sounds still need a build of the level.
#include <filesystem>
#include <fstream>
#include <map>
#include "GammaGame.h"
#include "GammaHistory.h"
#include "../xrServerEntities/xrServer_Objects_Abstract.h"
#include "../xrServerEntities/xrServer_Objects.h"

namespace GammaSDK {
class SceneSync {
    struct One {
        std::string section,visual;
        Fvector p{},a{};
        bool same(const One& o) const { return section==o.section && visual==o.visual; }
        bool stands(const One& o) const { return p.distance_to(o.p)<.02f && (!placed || a.distance_to(o.a)<.02f); }
        bool placed=false; // not in the file of the game: the game knows it only from here
    };
    using List=std::map<std::string,One>;
    List shipped,sent;
    std::string level;
    unsigned long long seen=0;
    ULONGLONG next=0;

    // Zones without a body, points of the level and the player are not things: their settings live in the built level
    static bool thing(const char* section) {
        if (!pSettings->section_exist(section) || !pSettings->line_exist(section,"class")) return false;
        const char* type=pSettings->r_string(section,"class");
        for (auto* with:{"SPC_RS","SCRIPTZN","SCRPTOBJ","SMRT","LVL_CHNG","O_ACTOR","S_ACTOR","O_CLMBL","Z_TEAMBS","AI_GRAPH","SPECT","EVENT","ON_OFF"})
            if (!strncmp(type,with,strlen(with))) return false;
        return true;
    }
    static List now() {
        List list;
        for (auto* object:Scene->ListObj(OBJCLASS_SPAWNPOINT)) {
            auto* point=smart_cast<CSpawnPoint*>(object);
            if (!point || !point->m_SpawnData.Valid()) continue;
            const char* section=point->m_SpawnData.m_Data->name();
            if (!thing(section)) continue;
            One one;
            one.section=section;
            if (auto* v=point->m_SpawnData.m_Visual) if (const char* name=v->source->get_visual()) one.visual=name;
            one.p=point->GetPosition();
            one.a=point->GetRotation();
            list.emplace(point->GetName(),std::move(one));
        }
        return list;
    }
    static std::filesystem::path file(const std::string& level) {
        std::filesystem::path p(level);
        return p.replace_extension()/"game_things.txt";
    }
    void learn(const std::string& path) {
        level=path;
        shipped.clear();
        std::ifstream in(file(path));
        if (in) {
            for (std::string line;std::getline(in,line);) {
                One one;
                std::vector<std::string> v;
                for (size_t at=0,end;;at=end+1) { end=line.find('\t',at); v.push_back(line.substr(at,end-at)); if (end==std::string::npos) break; }
                if (v.size()<6 || !thing(v[1].c_str())) continue;
                one.section=v[1]; one.visual=v[2];
                one.p.set(float(atof(v[3].c_str())),float(atof(v[4].c_str())),float(atof(v[5].c_str())));
                shipped.emplace(v[0],std::move(one));
            }
            return;
        }
        // The first meeting with an imported level: its things are the things of the game
        shipped=now();
        std::error_code error;
        std::filesystem::create_directories(file(path).parent_path(),error);
        std::ofstream out(file(path),std::ios::trunc);
        for (auto& [name,one]:shipped)
            out<<name<<'\t'<<one.section<<'\t'<<one.visual<<'\t'<<one.p.x<<'\t'<<one.p.y<<'\t'<<one.p.z<<'\n';
        Msg("GRE scene: %d things of the game in %s",int(shipped.size()),file(path).string().c_str());
    }
    template<class F> void compare(const List& was,const List& is,F&& tell) {
        for (auto& [name,one]:was) if (!is.count(name)) tell("take",name,one);
        for (auto& [name,one]:is) {
            const auto old=was.find(name);
            if (old==was.end()) tell("put",name,one);
            else if (!old->second.same(one)) { tell("take",name,old->second); tell("put",name,one); }
            else if (!old->second.stands(one)) tell("move",name,one);
        }
    }
    void mark(List& list) { for (auto& [name,one]:list) one.placed=!shipped.count(name); }
public:
    // Every frame of the editor. busy: a thing is under the mouse, it is not in its place yet
    void tick(bool busy) {
        const std::string path=LTools->m_LastFileName.c_str();
        if (path.empty() || UI->IsPlayInEditor() || Scene->locked()) return;
        if (path!=level) { if (!Scene->IsUnsaved()) learn(path); return; }
        if (busy || !GameView::live() || stage.level!=path || seen==history.revision || GetTickCount64()<next || ImGui::IsMouseDown(0)) return;
        next=GetTickCount64()+200;
        seen=history.revision;
        auto list=now();
        mark(list);
        compare(sent,list,[](const char* what,const std::string& name,const One& one) {
            char numbers[160];
            snprintf(numbers,sizeof(numbers),"%.3f,%.3f,%.3f,%.4f,%.4f,%.4f",one.p.x,one.p.y,one.p.z,one.a.x,one.a.y,one.a.z);
            std::string visual;
            for (char c:one.visual) { if (c=='\\') visual+='\\'; visual+=c; }
            GameView::tell("gre_edits.scene(\""+std::string(what)+"\",\""+name+"\",\""+one.section+"\",\""+visual+"\","+numbers+")");
        });
        sent=std::move(list);
    }
    // The list for a game that starts now
    bool begin(const std::filesystem::path& to) {
        sent=now();
        mark(sent);
        seen=history.revision;
        std::ofstream out(to,std::ios::trunc);
        out<<"[scene]\n";
        int count=0;
        compare(shipped,sent,[&](const char* what,const std::string& name,const One& one) {
            char line[512];
            snprintf(line,sizeof(line),"%05d = %s, %s, %s, %s, %.3f, %.3f, %.3f, %.4f, %.4f, %.4f\n",++count,what,name.c_str(),one.section.c_str(),
                one.visual.empty()?"-":one.visual.c_str(),one.p.x,one.p.y,one.p.z,one.a.x,one.a.y,one.a.z);
            out<<line;
        });
        Msg("GRE scene: the game gets %d changes of the scene",count);
        out.close();
        return bool(out);
    }
};
inline SceneSync sceneSync;
}
