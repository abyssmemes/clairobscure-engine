#pragma once
// The game starts from the scene. It reads the things of a level from the common file of GAMMA, which the editor does not
// rebuild, so the editor compares the open scene with what that file holds and gives the game the difference: at the
// start as a list, later at every change. Sounds, particles and still models that the last build of the level does not have
// come the same way. Terrain and lights, and still models that the build has, need a build to change.
#include <filesystem>
#include <fstream>
#include <map>
#include "GammaGame.h"
#include "GammaHistory.h"
#include "GammaSceneModel.h"
#include "../xrServerEntities/xrServer_Objects_Abstract.h"
#include "../xrServerEntities/xrServer_Objects.h"

namespace GammaSDK {
class SceneSync {
    struct One {
        std::string section,visual,motion;
        Fvector p{},a{};
        bool same(const One& o) const { return section==o.section && visual==o.visual && (motion.empty() || o.motion.empty() || motion==o.motion); }
        std::string look() const { return motion.empty()?visual:visual+"@"+motion; } // as the game gets it
        bool stands(const One& o) const { return p.distance_to(o.p)<.02f && (!placed || a.distance_to(o.a)<.02f); }
        bool placed=false; // not in the file of the game: the game knows it only from here
    };
    using List=std::map<std::string,One>;
    List shipped,sent;
    // Sounds, particles and still models: the bytes that the game reads, for a model its name and place
    struct Extra { const char* kind; std::string bytes; Fvector p{}; };
    using Extras=std::map<std::string,Extra>;
    Extras built,given,compiled;
    bool compiling=false;
    std::string inside; // what the game calls the level
    std::filesystem::path output; // the list of the game that runs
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
            if (auto* v=point->m_SpawnData.m_Visual) if (const char* name=v->source->get_visual()) {
                one.visual=name;
                if (v->source->startup_animation.size() && *v->source->startup_animation.c_str()!='$') one.motion=v->source->startup_animation.c_str();
            }
            one.p=point->GetPosition();
            one.a=point->GetRotation();
            list.emplace(point->GetName(),std::move(one));
        }
        return list;
    }
    static const char* kind(const std::string& s) { return s=="sound"?"sound":s=="effect"?"effect":"model"; }
    static Extras extras() {
        Extras list;
        auto bytes=[](CMemoryWriter& from,size_t skip) { return std::string(reinterpret_cast<const char*>(from.pointer())+skip,from.size()-skip); };
        for (auto* object:Scene->ListObj(OBJCLASS_SOUND_SRC)) {
            SExportStreams out;
            if (object->ExportGame(&out)) list["sound "+std::string(object->GetName())]={"sound",bytes(out.sound_static.stream,8),object->GetPosition()};
        }
        for (auto* object:Scene->ListObj(OBJCLASS_PS)) {
            SExportStreams out; // the version comes first
            if (object->ExportGame(&out)) list["effect "+std::string(object->GetName())]={"effect",bytes(out.pe_static.stream,20),object->GetPosition()};
        }
        for (auto* object:Scene->ListObj(OBJCLASS_SCENEOBJECT)) {
            auto* model=static_cast<CSceneObject*>(object);
            if (!model->GetReference()) continue;
            std::string data=model->RefName();
            data.push_back(0);
            data.append(reinterpret_cast<const char*>(&model->_Transform()),sizeof(Fmatrix));
            list["model "+std::string(object->GetName())]={"model",std::move(data),object->GetPosition()};
        }
        return list;
    }
    static std::string hex(const std::string& s) {
        std::string out;
        out.reserve(s.size()*2);
        for (u8 c:s) { out+="0123456789abcdef"[c>>4]; out+="0123456789abcdef"[c&15]; }
        return out;
    }
    static std::string unhex(const std::string& s) {
        std::string out;
        for (size_t i=0;i+1<s.size();i+=2) out+=char(strtoul(s.substr(i,2).c_str(),nullptr,16));
        return out;
    }
    static std::string text(std::string s) { for (char& c:s) if (c=='"' || c=='\\' || c==',' || c==' ') c='_'; return s; }
    // The game gets a file for a model, made anew when the source is newer
    bool saving=false;
    std::string ready(const Extra& e) const {
        if (strcmp(e.kind,"model")) return hex(e.bytes);
        namespace fs=std::filesystem;
        const std::string ref=e.bytes.c_str();
        std::error_code error;
        string_path source;
        FS.update_path(source,_objects_,(ref+".object").c_str());
        std::string name=ref;
        std::replace_if(name.begin(),name.end(),[](char c) { return !isalnum(u8(c)) && c!='_'; },'_');
        const auto stamp=fs::last_write_time(source,error).time_since_epoch().count();
        // The scene of the world goes into the finished game, so its models lie among the files of the project
        const bool own=Project::get().world();
        const auto home=own?fs::current_path()/"gamedata"/"meshes"/"clair"/"scene":fs::current_path()/"cache"/"scene";
        const auto file=name+"_"+std::to_string(error?0:stamp)+".ogf";
        const auto made=home/file;
        if (!fs::exists(made,error)) {
            auto* object=Lib.CreateEditObject(ref.c_str());
            const bool done=object && SceneModel::write(*object,made);
            if (object) Lib.RemoveEditObject(object);
            if (!done) { Msg("! GRE scene: %s can not be given to the game before a build",ref.c_str()); return {}; }
        }
        std::string data=own && saving?"clair\\scene\\"+file:made.string();
        data.push_back(0);
        return hex(data+e.bytes.substr(ref.size()+1));
    }
    template<class F> void compare(const Extras& was,const Extras& is,F&& tell) {
        for (auto& [name,one]:was) {
            const auto now=is.find(name);
            if (now!=is.end() && now->second.bytes==one.bytes) continue;
            const auto old=built.find(name);
            if (old!=built.end() && old->second.bytes==one.bytes) { // it stands in the built level without a name
                if (!strcmp(one.kind,"model")) { Msg("! GRE scene: %s stands in the built level, the change is seen after a build",name.c_str()); continue; }
                tell(("-"+std::string(one.kind)).c_str(),name,hex(std::string(reinterpret_cast<const char*>(&one.p),sizeof(one.p))));
            } else if (now==is.end()) tell(one.kind,name,"");
        }
        for (auto& [name,one]:is) {
            const auto old=was.find(name);
            const auto there=std::as_const(built).find(name);
            if (old!=was.end() && old->second.bytes==one.bytes) continue;
            if (there!=built.end() && there->second.bytes==one.bytes && !strcmp(one.kind,"model")) continue;
            if (there!=built.end() && !strcmp(one.kind,"model")) continue;
            const auto data=ready(one);
            if (!data.empty()) tell(one.kind,name,data);
        }
    }
    void keep(const Extras& list) {
        built=list;
        std::error_code error;
        const auto to=file(level,"game_extras.txt");
        std::filesystem::create_directories(to.parent_path(),error);
        std::ofstream out(to,std::ios::trunc);
        for (auto& [name,e]:list) out<<name<<'\t'<<e.kind<<'\t'<<hex(e.bytes)<<'\t'<<hex(std::string(reinterpret_cast<const char*>(&e.p),sizeof(e.p)))<<'\n';
        Msg("GRE scene: %d sounds, particles and models of the built level",int(list.size()));
    }
    void learnExtras() {
        built.clear();
        if (Project::get().world()) return;
        std::ifstream in(file(level,"game_extras.txt"));
        if (!in) { keep(extras()); return; }
        for (std::string line;std::getline(in,line);) {
            const auto a=line.find('\t'),b=line.find('\t',a+1),c=line.find('\t',b+1);
            if (c==std::string::npos) continue;
            Extra e{kind(line.substr(a+1,b-a-1)),unhex(line.substr(b+1,c-b-1))};
            const auto p=unhex(line.substr(c+1));
            if (p.size()==sizeof(e.p)) memcpy(&e.p,p.data(),sizeof(e.p));
            built.emplace(line.substr(0,a),std::move(e));
        }
    }
    static std::filesystem::path file(const std::string& level,const char* name="game_things.txt") {
        std::filesystem::path p(level);
        return p.replace_extension()/name;
    }
    void learn(const std::string& path) {
        level=path;
        shipped.clear();
        if (Project::get().world()) return; // nothing of the scene is in the files of the world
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
        if (path!=level) { if (!Scene->IsUnsaved()) { learn(path); learnExtras(); } return; }
        // A build takes the scene as it is at its beginning
        if (LTools->IsCompilerRunning()!=compiling) {
            compiling=!compiling;
            if (compiling) compiled=extras();
            else if (!LTools->GammaStatus && std::filesystem::exists(std::filesystem::path("gamedata/levels")/std::filesystem::path(path).stem()/"level")) keep(compiled);
        }
        if (busy || !GameView::live() || stage.level!=path || seen==history.revision || GetTickCount64()<next || ImGui::IsMouseDown(0)) return;
        next=GetTickCount64()+200;
        seen=history.revision;
        auto list=now();
        mark(list);
        compare(sent,list,[](const char* what,const std::string& name,const One& one) {
            char numbers[160];
            snprintf(numbers,sizeof(numbers),"%.3f,%.3f,%.3f,%.4f,%.4f,%.4f",one.p.x,one.p.y,one.p.z,one.a.x,one.a.y,one.a.z);
            std::string visual;
            for (char c:one.look()) { if (c=='\\') visual+='\\'; visual+=c; }
            GameView::tell("gre_edits.scene(\""+std::string(what)+"\",\""+name+"\",\""+one.section+"\",\""+visual+"\","+numbers+")");
        });
        auto more=extras();
        compare(given,more,[](const char* what,const std::string& name,const std::string& data) {
            GameView::tell("live.scene(\""+std::string(what)+"\",\""+text(name)+"\",\""+data+"\")");
        });
        const bool other=given.size()!=more.size() || !std::equal(given.begin(),given.end(),more.begin(),
            [](auto& a,auto& b) { return a.first==b.first && a.second.bytes==b.second.bytes; });
        given=std::move(more);
        sent=std::move(list);
        if (other) write(); // the game reads it again when it loads
    }
    // The model has changed on the disk: the running game takes it anew
    void again(const std::string& ref) {
        for (auto it=given.begin();it!=given.end();) it=!strcmp(it->second.kind,"model") && ref==it->second.bytes.c_str()?given.erase(it):std::next(it);
        for (auto& [name,one]:sent) if (one.visual==ref) one.visual.clear();
        seen=0;
    }
    // The list for a game that starts now
    bool begin(const std::filesystem::path& to,const std::string& name={}) {
        output=to;
        inside=name;
        sent=now();
        mark(sent);
        given=extras();
        seen=history.revision;
        return write();
    }
private:
    bool write() {
        std::ofstream out(output,std::ios::trunc);
        if (!inside.empty()) out<<"[about]\nlevel = "<<inside<<"\n";
        out<<"[scene]\n";
        int count=0;
        compare(shipped,sent,[&](const char* what,const std::string& name,const One& one) {
            char line[512];
            snprintf(line,sizeof(line),"%05d = %s, %s, %s, %s, %.3f, %.3f, %.3f, %.4f, %.4f, %.4f\n",++count,what,name.c_str(),one.section.c_str(),
                one.visual.empty()?"-":one.look().c_str(),one.p.x,one.p.y,one.p.z,one.a.x,one.a.y,one.a.z);
            out<<line;
        });
        out<<"[extras]\n";
        saving=true;
        compare(built,given,[&](const char* what,const std::string& name,const std::string& data) {
            char number[16];
            snprintf(number,sizeof(number),"%05d",++count);
            out<<number<<" = "<<what<<", "<<text(name)<<", "<<data<<"\n";
        });
        saving=false;
        Msg("GRE scene: the game gets %d changes of the scene",count);
        out.close();
        return bool(out);
    }
};
inline SceneSync sceneSync;
}
