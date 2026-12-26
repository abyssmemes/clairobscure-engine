#pragma once
// Places of a world: camps, lairs and fields of anomalies, with their inhabitants, a stash and what happens there. Like a
// population layer of the editors of Bethesda and World Partition of Unreal: points on the map with properties, many can be
// scattered at once and then corrected by hand. The file is gamedata/configs/clair/places.ltx, the game makes the places
// itself (sdk/world/scripts/clair_places.script), so a change is seen at once in the running scene and nothing is built.
// Only ground to walk on away from the roads of the world is calculated, tools/world-life.mjs does it.
#include "GammaMixer.h"
#include "GammaInterface.h"

namespace GammaSDK {
class Places {
    using Json=nlohmann::json;
    struct Place {
        int id=0,squads=1,danger=1,anomalies=0,seed=1;
        std::string name,level,kind="camp",who,matter;
        float x=0,y=0,z=0,radius=45,back=24;
        bool high=true; // the height is known
        bool fire=true,things=true,stash=true,events=true;
    };
    struct Told { bool stands=false; int alive=0,squads=0,things=0; std::string why; };
    struct Rule { const char *group,*key,*title,*tip; float low,high; const char* format; bool flag; };
    static const std::vector<Rule>& rules() {
        static const std::vector<Rule> all={
            {"events","on","Something happens near the player","Fights, hunts, robbers and swarms at the places the player comes near to",0,1,"",true},
            {"events","chance","Chance","Otherwise the place stays quiet",0,100,"%.0f %%",false},
            {"events","rest","Pause between them","In game hours",0,48,"%.1f h",false},
            {"events","same","The same place again after","In game hours",0,240,"%.0f h",false},
            {"events","near","Not nearer than","The player must not see how they appear",50,1000,"%.0f m",false},
            {"events","far","Not farther than","",60,2000,"%.0f m",false},
            {"events","fight","Fights","How often against the others, 0 is never",0,10,"%.0f",false},
            {"events","hunt","Hunts","How often against the others, 0 is never",0,10,"%.0f",false},
            {"events","robbers","Robbers","How often against the others, 0 is never",0,10,"%.0f",false},
            {"events","swarm","Swarms","How often against the others, 0 is never",0,10,"%.0f",false},
            {"population","on","Kinds that die out are born again","The usual numbers are learned in the first hours of a new world",0,1,"",true},
            {"population","floor","Too few is less than","Of the usual number of squads of a kind",5,100,"%.0f %%",false},
            {"population","far","Born not nearer than","Nobody sees a birth",150,3000,"%.0f m",false},
            {"population","births","Births in a game hour","For all kinds together",0,40,"%.0f",false},
            {"home","least","They stay at home at least","After birth, in game hours. Then they walk the world",0,72,"%.0f h",false},
            {"home","most","And at most","",0,168,"%.0f h",false}};
        return all;
    }
    static constexpr const char* kinds[]={"camp","lair","anomalies"};
    static constexpr const char* titles[]={"Camp","Lair","Anomalies"};
    static constexpr const char* matters[]={"","electric","gravitational","thermal","acidic"};
    std::vector<Place> all;
    std::map<std::string,std::map<std::string,std::string>> common; // the sections that are not places
    std::map<int,Told> told;
    std::string note,before,levelName;
    int chosen=-1; // number of a place, not its position
    bool loaded=false,changed=false,front=false,shownNow=false,fresh=false,late=false,asking=false,fitted=false;
    ULONGLONG sent=0,asked=0;
    DWORD knows=0;
    // the map
    float scale=.12f,cx=0,cz=0;
    int moving=0;
    float menuX=0,menuZ=0;
    // scattering
    int count=10,shares[3]={2,2,1};
    float apart=250,within=0;
    // the calculation
    HANDLE process=nullptr;
    fs::path report,found;
    bool looking=false,good=false;
    std::string step;
    float part=0;

    static fs::path file() { std::error_code ec; return fs::current_path(ec)/"gamedata"/"configs"/"clair"/"places.ltx"; }
    static fs::path base() { return Project::get().world() && worldFolder()?fs::path(worldFolder())/".."/"gamedata"/"configs"/"clair"/"places.ltx":fs::path(); }
    static fs::path tools() { string_path root; FS.update_path(root,"$gre_nodes$",""); return fs::weakly_canonical(fs::path(root)/".."/".."/"tools"); }
    static std::string native(const std::string& s) { return Platform::UTF8_to_CP1251(xr_string(s.c_str())).c_str(); }
    static std::string trim(std::string s) { s.erase(0,s.find_first_not_of(" \t\r\n")); s.erase(s.find_last_not_of(" \t\r\n")+1); return s; }
    static std::vector<std::string> list(const std::string& s) {
        std::vector<std::string> out;
        std::istringstream in(s);
        for (std::string one;std::getline(in,one,',');) if (one=trim(one);!one.empty()) out.push_back(one);
        return out;
    }
    static std::string join(const std::vector<std::string>& v) { std::string s; for (auto& one:v) s+=(s.empty()?"":", ")+one; return s; }
    static std::string clean(std::string s) { for (char& c:s) if (u8(c)<32 || c==';' || c=='[' || c==']' || c=='=') c=' '; return trim(s); }
    static int kindOf(const std::string& s) { for (int i=0;i<3;++i) if (s==kinds[i]) return i; return -1; }
    static std::string n(float v) { char b[32]; snprintf(b,sizeof(b),"%.6g",v); return b; }
    Place* find(int id) { for (auto& p:all) if (p.id==id) return &p; return nullptr; }
    int next() const { int id=0; for (auto& p:all) id=std::max(id,p.id); return id+1; }
    std::string level() const {
        if (Project::get().world()) return "l01_escape";
        const auto* open=Project::get().currentRegion();
        return open?open:"";
    }

    std::string pack() const {
        std::string out="; Places of the world and the rules of its life. The editor writes this file (window Places), clair_places.script reads it\r\n";
        for (auto& [name,keys]:common) {
            out+="\r\n["+name+"]\r\n";
            for (auto& [key,value]:keys) out+=key+" = "+value+"\r\n";
        }
        for (auto& p:all) {
            auto line=[&](const char* key,const std::string& v) { if (!v.empty()) out+=std::string(key)+" = "+v+"\r\n"; };
            auto flag=[&](const char* key,bool v) { line(key,v?"true":"false"); };
            char at[96];
            if (p.high) snprintf(at,sizeof(at),"%.2f, %.2f, %.2f",p.x,p.y,p.z); else snprintf(at,sizeof(at),"%.2f, auto, %.2f",p.x,p.z);
            out+="\r\n[place_"+std::to_string(p.id)+"]\r\n";
            line("name",native(p.name)); line("level",p.level); line("kind",p.kind); line("position",at); line("radius",n(p.radius));
            line("danger",std::to_string(p.danger)); line("who",p.who); line("squads",std::to_string(p.squads)); line("back",n(p.back));
            flag("fire",p.fire); flag("things",p.things); flag("stash",p.stash);
            line("anomalies",std::to_string(p.anomalies)); line("matter",p.matter); flag("events",p.events); line("seed",std::to_string(p.seed));
        }
        return out;
    }
    void unpack(const std::string& text) {
        std::vector<Place> read;
        std::map<std::string,std::map<std::string,std::string>> rest;
        std::map<std::string,std::string> now;
        std::string section;
        auto close=[&] {
            int id=0;
            if (section.empty()) return;
            if (sscanf_s(section.c_str(),"place_%d",&id)!=1) { rest[section]=now; return; }
            Place p;
            auto flag=[&](const char* key,bool otherwise) { const auto it=now.find(key); return it==now.end()?otherwise:it->second=="true" || it->second=="on" || it->second=="1"; };
            auto number=[&](const char* key,float otherwise,float low,float high) { const auto it=now.find(key); return it==now.end()?otherwise:std::clamp(float(atof(it->second.c_str())),low,high); };
            p.id=id; p.name=Bridge::utf8(now["name"].c_str()); p.level=now["level"];
            if (kindOf(now["kind"])>=0) p.kind=now["kind"];
            const auto at=list(now["position"]);
            if (at.size()==3) { p.x=float(atof(at[0].c_str())); p.high=at[1]!="auto"; p.y=p.high?float(atof(at[1].c_str())):0; p.z=float(atof(at[2].c_str())); }
            p.radius=number("radius",45,8,120); p.danger=int(number("danger",1,1,3)); p.who=now["who"];
            p.squads=int(number("squads",1,0,10)); p.back=number("back",24,0,2400);
            p.fire=flag("fire",p.kind=="camp"); p.things=flag("things",p.kind=="camp"); p.stash=flag("stash",true); p.events=flag("events",true);
            p.anomalies=int(number("anomalies",0,0,40)); p.matter=now["matter"]; p.seed=int(number("seed",float(id),0,1e6f));
            read.push_back(std::move(p));
        };
        std::istringstream in(text);
        for (std::string line;std::getline(in,line);) {
            line=trim(line.substr(0,line.find(';')));
            if (line.empty()) continue;
            if (line[0]=='[') { close(); section=line.substr(1,line.find(']')-1); now.clear(); continue; }
            const auto eq=line.find('=');
            if (eq!=std::string::npos) now[trim(line.substr(0,eq))]=trim(line.substr(eq+1));
        }
        close();
        all=std::move(read);
        common=std::move(rest);
        if (!find(chosen)) chosen=-1;
    }
    void load() {
        if (loaded) return;
        loaded=true;
        auto text=BP::contents(file());
        if (text.empty() && !base().empty()) text=BP::contents(base());
        if (!text.empty()) unpack(text);
    }
    static bool put(const fs::path& to,const std::string& text) {
        std::error_code ec;
        fs::create_directories(to.parent_path(),ec);
        CMemoryWriter out;
        out.w(text.data(),u32(text.size()));
        out.save_to(to.string().c_str());
        return BP::contents(to)==text;
    }
    void write() {
        if (!put(file(),pack())) { note="places.ltx can not be written"; return; }
        // The names that the player sees in the PDA and in tasks
        std::string words="<?xml version=\"1.0\" encoding=\"windows-1251\"?>\r\n<string_table>\r\n";
        for (auto& p:all) {
            std::string safe;
            for (char c:native(p.name)) safe+=c=='&'?"&amp;":c=='<'?"&lt;":c=='>'?"&gt;":std::string(1,c);
            words+="\t<string id=\"clair_place_"+std::to_string(p.id)+"_name\"><text>"+safe+"</text></string>\r\n";
        }
        words+="</string_table>\r\n";
        for (auto* tongue:{"eng","rus"}) put(file().parent_path()/".."/"text"/tongue/"st_clair_places.xml",words);
    }
    void record(const std::string& old) {
        const auto text=pack();
        if (text==old) return;
        note.clear();
        changed=fresh=true;
        history.edit(this,0,old,text,[this](const std::string& t) { unpack(t); write(); changed=true; front=true; },false,History::Kind::Property);
        write();
    }
    void watch(bool edited) { // a drag of a value is one step of undo
        static std::string first;
        static bool moved;
        if (ImGui::IsItemActivated()) { first=before; moved=false; }
        if (edited) moved=true;
        if (ImGui::IsItemDeactivated() && moved) { moved=false; record(first); }
    }

    // Who lives there, when the author has said nothing: as in the nearest place of this kind, else by the danger
    std::string residents(const std::string& kind,int danger,float x,float z) const {
        if (kind=="anomalies") return {};
        const Place* best=nullptr;
        float away=0;
        for (auto& p:all) if (p.kind==kind && p.danger==danger && !p.who.empty()) { const float d=hypotf(p.x-x,p.z-z); if (!best || d<away) { best=&p; away=d; } }
        if (best) return best->who;
        static const char* people[]={"stalker_sim_squad_novice, bandit_sim_squad_novice","stalker_sim_squad_advanced, bandit_sim_squad_advanced","stalker_sim_squad_veteran, bandit_sim_squad_veteran"};
        static const char* beasts[]={"simulation_dog, simulation_flesh, simulation_boar","simulation_pseudodog, simulation_snork, simulation_boar","simulation_bloodsucker, simulation_pseudodog, simulation_chimera"};
        return kind=="camp"?people[danger-1]:beasts[danger-1];
    }
    int dangerAt(float x,float z) const { const Place* best=nullptr; float away=0; for (auto& p:all) { const float d=hypotf(p.x-x,p.z-z); if (!best || d<away) { best=&p; away=d; } } return best?best->danger:1; }
    Place fill(const std::string& kind,float x,float z,int id,int danger=0) const {
        Place p;
        p.id=p.seed=id; p.kind=kind; p.level=level(); p.x=x; p.z=z; p.high=false;
        p.danger=danger?danger:dangerAt(x,z);
        p.name=kind=="camp"?"Camp":kind=="lair"?"Lair":"Anomalies";
        p.who=residents(kind,p.danger,x,z);
        p.fire=p.things=kind=="camp";
        p.squads=kind=="anomalies"?0:1;
        p.back=kind=="camp"?36.f:24.f;
        p.anomalies=kind=="anomalies"?6:0;
        return p;
    }
    int add(const std::string& kind,float x,float z,const float* y=nullptr) {
        const auto old=pack();
        auto p=fill(kind,x,z,next());
        if (y) { p.y=*y; p.high=true; }
        all.push_back(p);
        chosen=p.id;
        late=true;
        record(old);
        return p.id;
    }
    void remove(int id) {
        const auto old=pack();
        std::erase_if(all,[&](auto& p){ return p.id==id; });
        chosen=-1;
        record(old);
    }
    void many(const Json& at) { // positions, the kinds go by their shares
        const auto old=pack();
        float given[3]{};
        const int sum=std::max(1,shares[0]+shares[1]+shares[2]);
        int added=0;
        for (auto& a:at) {
            float x,z,y=0;
            bool high=true;
            if (a.is_array() && a.size()==3) { x=a[0].get<float>(); y=a[1].get<float>(); z=a[2].get<float>(); }
            else if (a.is_object() && a.contains("x") && a.contains("z")) { x=a["x"].get<float>(); z=a["z"].get<float>(); high=a.contains("y"); if (high) y=a["y"].get<float>(); }
            else continue;
            int k=0;
            float least=1e9f;
            for (int i=0;i<3;++i) if (shares[i]>0) { const float s=(given[i]+1)*sum/shares[i]; if (s<least) { least=s; k=i; } }
            given[k]+=1;
            auto p=fill(kinds[k],x,z,next());
            p.y=y; p.high=high;
            all.push_back(p);
            ++added;
        }
        record(old);
        note=added?std::to_string(added)+" places are added":"No free place was found, let them stand closer to each other";
    }

    // The running game -------------------------------------------------------------------------------------------------
    void hear(const std::string& answer) {
        const auto reply=Json::parse(answer,nullptr,false);
        if (!reply.is_array()) return;
        told.clear();
        bool learned=false;
        for (auto& one:reply) {
            const int id=one.value("id",0);
            Told t;
            t.stands=one.value("stands",false); t.alive=one.value("alive",0); t.squads=one.value("squads",0); t.things=one.value("things",0);
            t.why=one.contains("why") && one["why"].is_string()?one["why"].get<std::string>():"";
            told[id]=t;
            if (auto* p=find(id);p && !p->high && one.contains("y") && one["y"].is_number()) { p->y=one["y"].get<float>(); p->high=learned=true; }
        }
        if (learned) write(); // the height is not a decision of the author, so it is no step of undo
    }
    void talk() {
        if (!GameView::live()) { knows=0; asking=false; told.clear(); if (changed) changed=false; return; }
        const auto t=GetTickCount64();
        if (asking && t-asked<8000) return;
        const bool news=changed && !moving && t-sent>=120;
        if (!news && (!shownNow || t-asked<1500)) return;
        asking=true;
        asked=t;
        std::string code="return clair_places and clair_places.state() or ''";
        if (news) { changed=false; sent=t; code="return clair_places and clair_places.take([==["+pack()+"]==],true) or ''"; }
        stage.link.run(code,[this,game=stage.process](bool ok,const std::string& answer) {
            asking=false;
            if (!ok) { note=answer.substr(0,200); return; }
            knows=game;
            hear(answer);
        });
    }
    void go(int id) {
        if (find(id) && GameView::live()) GameView::tell("clair_places.visit("+std::to_string(id)+")");
    }

    // The calculation of the ground --------------------------------------------------------------------------------------
    bool launch(const std::wstring& what,bool search) {
        if (process) { note="It is calculated already"; return false; }
        if (!Project::get().world()) { note="Only the whole world needs this. A level of its own gets its ground in the scene"; return false; }
        if (!search && playing()) { note="Stop the game first, it holds the world"; return false; }
        if (!fs::exists(file()) && !put(file(),pack())) { note="places.ltx can not be written"; return false; }
        const auto tool=tools()/"world-life.mjs";
        std::error_code ec;
        if (!fs::exists(tool,ec)) { note="tools/world-life.mjs is missing"; return false; }
        report=fs::temp_directory_path(ec)/("clair-places-"+std::to_string(GetCurrentProcessId())+".txt");
        SECURITY_ATTRIBUTES inherit{sizeof(inherit),nullptr,TRUE};
        const HANDLE log=CreateFileW(report.c_str(),GENERIC_WRITE,FILE_SHARE_READ|FILE_SHARE_WRITE,&inherit,CREATE_ALWAYS,0,nullptr);
        STARTUPINFOW si{sizeof(si)};
        si.dwFlags=STARTF_USESTDHANDLES;
        si.hStdOutput=si.hStdError=log;
        PROCESS_INFORMATION pi{};
        auto line=L"node \""+tool.wstring()+L"\" \""+file().wstring()+L"\" "+what;
        const BOOL begun=CreateProcessW(nullptr,line.data(),nullptr,nullptr,TRUE,CREATE_NO_WINDOW|BELOW_NORMAL_PRIORITY_CLASS,nullptr,nullptr,&si,&pi);
        if (log!=INVALID_HANDLE_VALUE) CloseHandle(log);
        if (!begun) { note="Node did not start, it has to be installed"; return false; }
        CloseHandle(pi.hThread);
        process=pi.hProcess;
        looking=search; good=false; step="Starting"; part=0;
        note.clear();
        return true;
    }
    bool ground() { return launch(L"ground",false); }
    bool search(int how,float away) {
        std::error_code ec;
        found=fs::temp_directory_path(ec)/("clair-found-"+std::to_string(GetCurrentProcessId())+".json");
        fs::remove(found,ec);
        return launch(L"find "+std::to_wstring(how)+L" "+std::to_wstring(int(away))+L" \""+found.wstring()+L"\"",true);
    }
    void wait() {
        if (!process) return;
        static ULONGLONG looked=0;
        const bool over=WaitForSingleObject(process,0)==WAIT_OBJECT_0;
        if (!over && GetTickCount64()-looked<300) return;
        looked=GetTickCount64();
        std::istringstream in(BP::contents(report));
        std::string bad,why;
        bool done=false;
        for (std::string l;std::getline(in,l);) {
            l=trim(l);
            int a=0,b=0,at=0;
            if (sscanf_s(l.c_str(),"step %d/%d %n",&a,&b,&at)==2 && b) { step=l.substr(at); part=float(a-1)/b; }
            else if (l=="done") done=true;
            else if (l.rfind("failed",0)==0) bad=l.substr(7);
            else if (l.rfind("! ",0)==0) why+=(why.empty()?"":"; ")+l.substr(2);
        }
        if (!over) return;
        CloseHandle(process);
        process=nullptr;
        good=done;
        if (!done) { note="Not calculated: "+(bad.empty()?std::string("Node has stopped"):bad); return; }
        if (looking) {
            const auto at=Json::parse(BP::contents(found),nullptr,false);
            many(at.is_array()?at:Json::array());
            late=true;
        } else { late=false; note=why.empty()?"The ground is ready. Begin a new game: the old saves know the old ground":why; }
    }
    void scatter(int how,float away,const float* around,float circle,std::function<void(const std::string&)> then={}) {
        if (!GameView::live()) { note="Start the game: it knows where one can walk"; if (then) then(note); return; }
        char code[256];
        if (around && circle>0) snprintf(code,sizeof(code),"return clair_places.free(%d,%g,%g,%g,%g,%u)",how,away,around[0],around[1],circle,unsigned(GetTickCount()));
        else snprintf(code,sizeof(code),"return clair_places.free(%d,%g,nil,nil,nil,%u)",how,away,unsigned(GetTickCount()));
        stage.link.run(code,[this,then](bool ok,const std::string& answer) {
            const auto at=Json::parse(answer,nullptr,false);
            if (!ok || !at.is_array()) note=answer.substr(0,200); else many(at);
            if (then) then(ok?"":note);
        });
    }

    // The window ---------------------------------------------------------------------------------------------------------
    static ImU32 color(const std::string& kind) { const int k=kindOf(kind); return k==0?IM_COL32(240,176,84,255):k==1?IM_COL32(214,92,84,255):IM_COL32(110,190,214,255); }
    const std::string& value(const std::string& group,const std::string& key) { return common[group][key]; }
    // Routes stand among the common sections: route_1 with a name and points x:z or x:y:z (the game drops spaces) ----------------------------
    struct Spot { float x=0,z=0; std::string high; };
    std::string way,ways; // the chosen route; and the one whose point is dragged
    int wayPoint=-1;
    static bool isWay(const std::string& s) { return !s.compare(0,6,"route_"); }
    static std::vector<Spot> spots(const std::string& s) {
        std::vector<Spot> out;
        for (auto one:list(s)) { std::replace(one.begin(),one.end(),':',' '); std::istringstream in(one); std::vector<std::string> v; for (std::string w;in>>w;) v.push_back(w); if (v.size()==2 || v.size()==3) out.push_back({float(atof(v[0].c_str())),float(atof(v.back().c_str())),v.size()==3?v[1]:""}); }
        return out;
    }
    static std::string text(const std::vector<Spot>& v) { std::string s; for (auto& p:v) s+=(s.empty()?"":", ")+n(p.x)+":"+(p.high.empty()?"":p.high+":")+n(p.z); return s; }
    std::string addWay(const std::string& name,const std::vector<Spot>& at) {
        const auto old=pack();
        int i=1;
        while (common.count("route_"+std::to_string(i))) ++i;
        way="route_"+std::to_string(i);
        common[way]={{"name",name.empty()?"route "+std::to_string(i):clean(name)},{"points",text(at)},{"round","true"}};
        record(old);
        return way;
    }
    void routes() {
        if (ImGui::Button("New route")) { Fvector eye,look; std::vector<Spot> at; if (GameView::camera(eye,look)) at.push_back({eye.x,eye.z,n(eye.y-1.6f)}); else at.push_back({cx,cz}); addWay("",at); }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Its points are put with the right button on the map or where the camera stands. A blueprint sends people along it: Walk a route");
        for (auto& [key,r]:common) if (isWay(key)) if (ImGui::Selectable((r["name"]+"##"+key).c_str(),way==key)) { way=key; wayPoint=-1; if (const auto v=spots(r["points"]);!v.empty()) { cx=v[0].x; cz=v[0].z; } }
        const auto it=common.find(way);
        if (it==common.end()) return;
        auto& r=it->second;
        ImGui::SeparatorText("Route");
        static char name[64];
        static std::string of;
        if (of!=way) { of=way; strncpy_s(name,r["name"].c_str(),_TRUNCATE); }
        ImGui::SetNextItemWidth(200);
        ImGui::InputText("name",name,sizeof(name));
        if (ImGui::IsItemDeactivatedAfterEdit() && !clean(name).empty()) { const auto old=pack(); r["name"]=clean(name); record(old); }
        bool round=r["round"]!="false";
        if (ImGui::Checkbox("Round and round",&round)) { const auto old=pack(); r["round"]=round?"true":"false"; record(old); }
        auto v=spots(r["points"]);
        ImGui::Text("%d points",int(v.size()));
        Fvector eye,look;
        if (GameView::camera(eye,look) && ImGui::Button("Point where the camera stands")) { const auto old=pack(); v.push_back({eye.x,eye.z,n(eye.y-1.6f)}); r["points"]=text(v); record(old); }
        if (wayPoint>=0 && wayPoint<int(v.size()) && ImGui::Button("Delete the point")) { const auto old=pack(); v.erase(v.begin()+wayPoint); wayPoint=-1; r["points"]=text(v); record(old); }
        if (ImGui::Button("Delete the route")) { const auto old=pack(); common.erase(way); way.clear(); record(old); }
    }
    void chart() {
        const auto from=ImGui::GetCursorScreenPos();
        const auto size=ImGui::GetContentRegionAvail();
        if (size.x<40 || size.y<40) return;
        auto& io=ImGui::GetIO();
        auto* draw=ImGui::GetWindowDrawList();
        if (!fitted && !all.empty()) {
            fitted=true;
            float x0=1e9f,x1=-1e9f,z0=1e9f,z1=-1e9f;
            for (auto& p:all) { x0=std::min(x0,p.x); x1=std::max(x1,p.x); z0=std::min(z0,p.z); z1=std::max(z1,p.z); }
            cx=(x0+x1)/2; cz=(z0+z1)/2;
            scale=std::clamp(std::min(size.x/(x1-x0+400),size.y/(z1-z0+400)),.01f,4.f);
        }
        const ImVec2 mid(from.x+size.x/2,from.y+size.y/2);
        auto screen=[&](float x,float z) { return ImVec2(mid.x+(x-cx)*scale,mid.y-(z-cz)*scale); };
        ImGui::InvisibleButton("##map",size,ImGuiButtonFlags_MouseButtonLeft|ImGuiButtonFlags_MouseButtonRight|ImGuiButtonFlags_MouseButtonMiddle);
        const bool over=ImGui::IsItemHovered();
        const float mx=cx+(io.MousePos.x-mid.x)/scale,mz=cz-(io.MousePos.y-mid.y)/scale;
        draw->PushClipRect(from,ImVec2(from.x+size.x,from.y+size.y),true);
        draw->AddRectFilled(from,ImVec2(from.x+size.x,from.y+size.y),ImGui::GetColorU32(ImGuiCol_FrameBg));
        if (const auto m=common.find("map");m!=common.end()) {
            auto get=[&](const char* k) { const auto it=m->second.find(k); return it==m->second.end()?0.f:float(atof(it->second.c_str())); };
            const auto picture=m->second.find("picture");
            string_path there;
            if (picture!=m->second.end() && FS.exist(there,_game_textures_,(picture->second+".dds").c_str()))
                if (auto* t=Atlas::get().texture(picture->second);t && t->get_SRView())
                    draw->AddImage(t->get_SRView()->GetRawSRV(),screen(get("left"),get("top")),screen(get("right"),get("bottom")),ImVec2(0,0),ImVec2(1,1),IM_COL32(190,190,190,255));
        }
        const float grid=scale>.5f?100.f:scale>.1f?500.f:1000.f;
        for (float x=ceilf((cx-size.x/2/scale)/grid)*grid;x<cx+size.x/2/scale;x+=grid) { const auto a=screen(x,0); draw->AddLine(ImVec2(a.x,from.y),ImVec2(a.x,from.y+size.y),ink(IM_COL32(255,255,255,16))); }
        for (float z=ceilf((cz-size.y/2/scale)/grid)*grid;z<cz+size.y/2/scale;z+=grid) { const auto a=screen(0,z); draw->AddLine(ImVec2(from.x,a.y),ImVec2(from.x+size.x,a.y),ink(IM_COL32(255,255,255,16))); }
        int under=-1;
        float best=12;
        for (auto& p:all) { const auto s=screen(p.x,p.z); const float d=hypotf(s.x-io.MousePos.x,s.y-io.MousePos.y); if (over && d<best) { best=d; under=p.id; } }
        bool overWay=false;
        for (auto& [key,r]:common) if (isWay(key)) {
            const auto v=spots(r["points"]);
            const auto c=key==way?IM_COL32(255,206,96,255):IM_COL32(255,206,96,120);
            for (size_t i=0;i<v.size();++i) {
                const auto s=screen(v[i].x,v[i].z);
                if (i || (r["round"]!="false" && v.size()>2)) { const auto& b=v[i?i-1:v.size()-1]; draw->AddLine(screen(b.x,b.z),s,c,2); }
                draw->AddCircleFilled(s,key==way && int(i)==wayPoint?6.f:4.f,c);
                if (over && hypotf(s.x-io.MousePos.x,s.y-io.MousePos.y)<8) { overWay=true; ImGui::SetTooltip("%s, %d",r["name"].c_str(),int(i)+1); if (ImGui::IsMouseClicked(0)) { way=ways=key; wayPoint=int(i); before=pack(); held=before; dragged=false; } }
            }
        }
        for (auto& p:all) {
            const auto s=screen(p.x,p.z);
            if (s.x<from.x-60 || s.y<from.y-60 || s.x>from.x+size.x+60 || s.y>from.y+size.y+60) continue;
            const auto c=color(p.kind);
            const float r=5+p.danger*1.2f;
            if (p.radius*scale>r+2) draw->AddCircle(s,p.radius*scale,(c&0xffffff)|0x60000000,0,1.5f);
            draw->AddCircleFilled(s,r+1.5f,IM_COL32(20,20,22,230));
            const auto t=told.find(p.id);
            if (t!=told.end() && (!t->second.stands || !t->second.why.empty())) draw->AddCircle(s,r,c,0,2); else draw->AddCircleFilled(s,r,c);
            if (p.id==chosen) draw->AddCircle(s,r+4,ImGui::GetColorU32(ImGuiCol_Text),0,2);
            if ((p.id==chosen || p.id==under || scale>.45f) && !p.name.empty()) {
                const auto w=ImGui::CalcTextSize(p.name.c_str());
                const ImVec2 a(s.x+r+6,s.y-w.y/2);
                draw->AddRectFilled(ImVec2(a.x-3,a.y-1),ImVec2(a.x+w.x+3,a.y+w.y+1),IM_COL32(20,20,22,190),3);
                draw->AddText(a,IM_COL32(232,232,232,255),p.name.c_str());
            }
        }
        Fvector eye,look;
        if (GameView::camera(eye,look)) {
            const auto s=screen(eye.x,eye.z);
            const float l=std::max(.001f,hypotf(look.x,look.z)),dx=look.x/l,dy=-look.z/l;
            draw->AddTriangleFilled(ImVec2(s.x+dx*11,s.y+dy*11),ImVec2(s.x-dy*6-dx*6,s.y+dx*6-dy*6),ImVec2(s.x+dy*6-dx*6,s.y-dx*6-dy*6),IM_COL32(96,220,130,255));
        }
        draw->PopClipRect();
        if (over && io.MouseWheel!=0) {
            const float was=scale;
            scale=std::clamp(scale*powf(1.25f,io.MouseWheel),.01f,6.f);
            cx=mx-(mx-cx)*was/scale; cz=mz-(mz-cz)*was/scale;
        }
        if (!ways.empty()) {
            if (auto r=common.find(ways);r!=common.end() && ImGui::IsMouseDragging(0,5)) { auto v=spots(r->second["points"]); if (wayPoint<int(v.size())) { v[wayPoint]={mx,mz}; r->second["points"]=text(v); dragged=true; } }
            if (!ImGui::IsMouseDown(0)) { ways.clear(); if (dragged) record(held); }
        } else if (over && !overWay && ImGui::IsMouseClicked(0)) { chosen=under; if (under>=0) { moving=under; before=pack(); held=before; dragged=false; } }
        if (!ways.empty()) {} else if (moving) {
            auto* p=find(moving);
            if (p && ImGui::IsMouseDragging(0,5)) { p->x=mx; p->z=mz; p->high=false; dragged=true; }
            if (!ImGui::IsMouseDown(0)) { moving=0; if (dragged) { late=true; record(held); } }
        } else if (ImGui::IsItemActive() && (ImGui::IsMouseDragging(1) || ImGui::IsMouseDragging(2) || ImGui::IsMouseDragging(0))) { cx-=io.MouseDelta.x/scale; cz+=io.MouseDelta.y/scale; }
        if (over && under>=0 && ImGui::IsMouseDoubleClicked(0)) go(under);
        if (over && ImGui::IsMouseReleased(1) && io.MouseDragMaxDistanceSqr[1]<25) { menuX=mx; menuZ=mz; if (under>=0) chosen=under; onPlace=under>=0; ImGui::OpenPopup("##here"); }
        if (ImGui::BeginPopup("##here")) {
            if (onPlace && find(chosen)) {
                if (ImGui::MenuItem("Go there",nullptr,false,GameView::live())) go(chosen);
                if (ImGui::MenuItem("Copy")) copy(chosen);
                if (ImGui::MenuItem("Delete")) remove(chosen);
            } else {
                for (int i=0;i<3;++i) if (ImGui::MenuItem((std::string(titles[i])+" here").c_str())) add(kinds[i],menuX,menuZ);
                ImGui::Separator();
                if (auto r=common.find(way);r!=common.end() && ImGui::MenuItem(("Next point of "+r->second["name"]).c_str())) { const auto old=pack(); auto v=spots(r->second["points"]); v.push_back({menuX,menuZ}); r->second["points"]=text(v); record(old); }
                if (ImGui::MenuItem("New route from here")) addWay("",{{menuX,menuZ}});
            }
            ImGui::EndPopup();
        }
    }
    std::string held;
    bool dragged=false,onPlace=false;
    void copy(int id) {
        const auto* p=find(id);
        if (!p) return;
        const auto old=pack();
        Place c=*p;
        c.id=c.seed=next();
        c.x+=c.radius*2; c.high=false;
        all.push_back(c);
        chosen=c.id;
        late=true;
        record(old);
    }
    void bar() {
        if (ImGui::Button("Add")) ImGui::OpenPopup("##add");
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("In front of the camera of the running scene. A right click on the map puts it there");
        if (ImGui::BeginPopup("##add")) {
            Fvector eye,look;
            const bool live=GameView::camera(eye,look);
            for (int i=0;i<3;++i) if (ImGui::MenuItem(titles[i])) { if (live) add(kinds[i],eye.x+look.x*15,eye.z+look.z*15); else add(kinds[i],cx,cz); }
            ImGui::EndPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("Scatter")) ImGui::OpenPopup("##scatter");
        if (ImGui::BeginPopup("##scatter")) {
            ImGui::SetNextItemWidth(170); ImGui::SliderInt("places",&count,1,100);
            ImGui::SetNextItemWidth(170); ImGui::SliderFloat("apart",&apart,40,1000,"%.0f m");
            ImGui::SetNextItemWidth(170); ImGui::SliderInt("camps",&shares[0],0,10);
            ImGui::SetNextItemWidth(170); ImGui::SliderInt("lairs",&shares[1],0,10);
            ImGui::SetNextItemWidth(170); ImGui::SliderInt("anomalies",&shares[2],0,10);
            ImGui::SetNextItemWidth(170); ImGui::SliderFloat("around the camera",&within,0,2000,within<=0?"whole level":"%.0f m");
            ImGui::BeginDisabled(!GameView::live());
            if (ImGui::Button("Where one walks already")) {
                Fvector eye,look;
                const bool live=GameView::camera(eye,look);
                const float at[2]={eye.x,eye.z};
                scatter(count,apart,live?at:nullptr,within);
                ImGui::CloseCurrentPopup();
            }
            ImGui::EndDisabled();
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("The running game knows the ground, the places stand at once");
            if (Project::get().world()) {
                ImGui::SameLine();
                if (ImGui::Button("In new clearings")) { search(count,apart); ImGui::CloseCurrentPopup(); }
                if (ImGui::IsItemHovered()) ImGui::SetTooltip("Free clearings beside the roads of the world. They need new ground after that");
            }
            ImGui::EndPopup();
        }
        if (Project::get().world()) {
            ImGui::SameLine();
            ImGui::BeginDisabled(process!=nullptr || playing());
            if (ImGui::Button("Calculate the ground")) ground();
            ImGui::EndDisabled();
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("Paths for people and beasts to the places that stand away from the roads.\nTakes about half a minute, the game has to be stopped");
        }
        ImGui::SameLine();
        ImGui::AlignTextToFramePadding();
        if (process) ImGui::ProgressBar(part,ImVec2(-1,0),step.c_str());
        else if (!note.empty()) ImGui::TextColored(ink(ImVec4(1,.72f,.4f,1)),"%s",note.c_str());
        else if (late && Project::get().world()) ImGui::TextDisabled("Places that stand away from the ground need a calculation");
        else ImGui::TextDisabled(GameView::live()?"The world changes at once":"Changes come with the next start of the game");
    }
    static const std::vector<std::string>& squadNames() {
        static const std::vector<std::string> names=[] {
            std::vector<std::string> out;
            for (auto& s:pSettings->sections()) if (Things::begins(Things::value(s,"class"),"ON_OFF") && (Things::has(s,"npc") || Things::has(s,"npc_random"))) out.push_back(s.Name.c_str());
            std::sort(out.begin(),out.end());
            return out;
        }();
        return names;
    }
    void details() {
        auto* p=find(chosen);
        if (!p) {
            ImGui::TextWrapped("%d places. Choose one on the map, right click for a new one.",int(all.size()));
            for (auto& one:all) { ImGui::PushID(one.id); ImGui::PushStyleColor(ImGuiCol_Text,color(one.kind)); ImGui::Bullet(); ImGui::PopStyleColor(); ImGui::SameLine(); if (ImGui::Selectable((one.name+"##one").c_str())) { chosen=one.id; cx=one.x; cz=one.z; } ImGui::PopID(); }
            return;
        }
        ImGui::PushID(p->id);
        const float side=ImGui::GetContentRegionAvail().x-118;
        auto row=[&](const char* title) { ImGui::AlignTextToFramePadding(); ImGui::TextUnformatted(title); ImGui::SameLine(110); ImGui::SetNextItemWidth(side); };
        static char name[128];
        static int whose=-1;
        static bool typing=false;
        if (!typing || whose!=p->id) { whose=p->id; strncpy_s(name,p->name.c_str(),_TRUNCATE); }
        row("Name");
        ImGui::InputText("##name",name,sizeof(name));
        typing=ImGui::IsItemActive();
        if (ImGui::IsItemDeactivatedAfterEdit()) { const auto old=pack(); p->name=clean(name); record(old); }
        row("Kind");
        if (ImGui::BeginCombo("##kind",titles[std::max(0,kindOf(p->kind))])) {
            for (int i=0;i<3;++i) if (ImGui::Selectable(titles[i],p->kind==kinds[i]) && p->kind!=kinds[i]) {
                const auto old=pack();
                const auto fresh_=fill(kinds[i],p->x,p->z,p->id,p->danger);
                p->kind=fresh_.kind; p->who=fresh_.who; p->squads=fresh_.squads; p->fire=fresh_.fire; p->things=fresh_.things; p->anomalies=fresh_.anomalies; p->back=fresh_.back;
                if (p->name=="Camp" || p->name=="Lair" || p->name=="Anomalies") p->name=fresh_.name;
                record(old);
            }
            ImGui::EndCombo();
        }
        static const char* dangers[]={"Quiet","Middle","Dangerous"};
        row("Danger");
        if (ImGui::BeginCombo("##danger",dangers[p->danger-1])) {
            for (int i=0;i<3;++i) if (ImGui::Selectable(dangers[i],p->danger==i+1)) { const auto old=pack(); p->danger=i+1; record(old); }
            ImGui::EndCombo();
        }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Strength of the anomalies, who is drawn here and who comes in the events");
        row("Radius"); watch(ImGui::SliderFloat("##radius",&p->radius,8,120,"%.0f m"));
        ImGui::SeparatorText("Who lives here");
        auto who=list(p->who);
        int gone=-1;
        for (int i=0;i<int(who.size());++i) {
            ImGui::PushID(i);
            if (ImGui::SmallButton("x")) gone=i;
            ImGui::SameLine();
            const bool known=pSettings->section_exist(who[i].c_str());
            if (known) ImGui::TextUnformatted(who[i].c_str()); else ImGui::TextColored(ink(ImVec4(1,.45f,.4f,1)),"%s, there is no such squad",who[i].c_str());
            ImGui::PopID();
        }
        if (gone>=0) { const auto old=pack(); who.erase(who.begin()+gone); p->who=join(who); record(old); }
        static char seek[64];
        ImGui::SetNextItemWidth(-1);
        if (ImGui::BeginCombo("##add","Add a squad",ImGuiComboFlags_HeightLarge)) {
            if (ImGui::IsWindowAppearing()) { seek[0]=0; ImGui::SetKeyboardFocusHere(); }
            ImGui::SetNextItemWidth(-1);
            ImGui::InputTextWithHint("##seek","find, for example bandit",seek,sizeof(seek));
            for (auto& s:squadNames()) if (!seek[0] || s.find(seek)!=std::string::npos) if (ImGui::Selectable(s.c_str())) { const auto old=pack(); who.push_back(s); p->who=join(who); if (!p->squads) p->squads=1; record(old); }
            ImGui::EndCombo();
        }
        if (ImGui::BeginDragDropTarget()) {
            if (auto* data=ImGui::AcceptDragDropPayload("GRE_NAME")) {
                const std::string s=static_cast<const char*>(data->Data);
                if (std::find(squadNames().begin(),squadNames().end(),s)!=squadNames().end()) { const auto old=pack(); who.push_back(s); p->who=join(who); if (!p->squads) p->squads=1; record(old); }
                else note="Only squads live in a place, they are in the library in the folder Squads";
            }
            ImGui::EndDragDropTarget();
        }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("One of the list is born by chance, the same squad twice is born twice as often.\nSquads can be dragged here from the library");
        if (!who.empty()) {
            row("Squads"); watch(ImGui::SliderInt("##squads",&p->squads,0,10));
            row("Born again"); watch(ImGui::SliderFloat("##back",&p->back,1,240,"after %.0f h"));
        }
        ImGui::SeparatorText("What stands here");
        auto check=[&](const char* title,bool& v,const char* tip) { bool now=v; if (ImGui::Checkbox(title,&now)) { const auto old=pack(); v=now; record(old); } if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s",tip); };
        check("Fire",p->fire,"People come to sit at it");
        ImGui::SameLine(110); check("Things",p->things,"Boxes to sit on, a can, a teapot, crates");
        check("Stash",p->stash,"The game fills it as its other stashes");
        ImGui::SameLine(110); check("Events",p->events,"Something may happen here when the player comes near, see the tab Life");
        row("Anomalies"); watch(ImGui::SliderInt("##anomalies",&p->anomalies,0,40));
        if (p->anomalies) {
            row("Matter");
            if (ImGui::BeginCombo("##matter",p->matter.empty()?"mixed":p->matter.c_str())) {
                for (auto* m:matters) if (ImGui::Selectable(*m?m:"mixed",p->matter==m)) { const auto old=pack(); p->matter=m; record(old); }
                ImGui::EndCombo();
            }
        }
        if (ImGui::Button("Arrange anew")) { const auto old=pack(); p->seed=int((p->seed*7919u+GetTickCount()%997+1)%1000000); record(old); }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("The same things in other spots");
        ImGui::SeparatorText("Now");
        const auto t=told.find(p->id);
        if (t==told.end()) ImGui::TextDisabled("Start the game to see it alive");
        else {
            if (!t->second.stands || !t->second.why.empty()) ImGui::TextColored(ink(ImVec4(1,.45f,.4f,1)),"%s",t->second.why.empty()?"It does not stand yet":t->second.why.c_str());
            else ImGui::TextUnformatted((std::to_string(t->second.alive)+" belong here, "+std::to_string(t->second.squads)+" squads at home, "+std::to_string(t->second.things)+" things").c_str());
            if (ImGui::Button("Go there")) go(p->id);
            ImGui::SameLine();
            if (ImGui::Button("Event")) ImGui::OpenPopup("##event");
            if (ImGui::BeginPopup("##event")) { for (auto* e:{"fight","hunt","robbers","swarm"}) if (ImGui::MenuItem(e)) happen(p->id,e); ImGui::EndPopup(); }
        }
        ImGui::Separator();
        if (ImGui::Button("Copy")) copy(p->id);
        ImGui::SameLine();
        if (ImGui::Button("Delete")) remove(p->id);
        ImGui::SameLine();
        if (ImGui::Button("To the list")) chosen=-1;
        ImGui::PopID();
    }
    void happen(int id,const std::string& what) { GameView::tell("clair_places.event("+std::to_string(id)+",\""+what+"\")"); }
    void life() {
        const char* group="";
        const float side=std::min(220.f,ImGui::GetContentRegionAvail().x*.5f);
        for (auto& r:rules()) {
            if (strcmp(group,r.group)) { group=r.group; ImGui::SeparatorText(!strcmp(group,"events")?"Events":!strcmp(group,"population")?"Population":"Home"); }
            auto& v=common[r.group][r.key];
            ImGui::PushID(&r);
            if (r.flag) {
                bool on=v.empty() || v=="true" || v=="on";
                if (ImGui::Checkbox(r.title,&on)) { const auto old=pack(); v=on?"true":"false"; record(old); }
            } else {
                float now=float(atof(v.c_str()));
                ImGui::SetNextItemWidth(side);
                const bool edited=ImGui::SliderFloat(r.title,&now,r.low,r.high,r.format,strchr(r.format,'.')[1]=='0'?ImGuiSliderFlags_NoRoundToFormat:0);
                if (edited) v=n(strchr(r.format,'.')[1]=='0'?roundf(now):now);
                watch(edited);
            }
            if (*r.tip && ImGui::IsItemHovered()) ImGui::SetTooltip("%s",r.tip);
            ImGui::PopID();
        }
    }
    void ordinary() { // a project that has no such file yet
        static const char* usual[][3]={{"events","on","true"},{"events","near","180"},{"events","far","420"},{"events","rest","2.5"},{"events","same","30"},{"events","chance","55"},{"events","fight","2"},
            {"events","hunt","2"},{"events","robbers","1"},{"events","swarm","1"},{"population","on","true"},{"population","floor","75"},{"population","far","500"},{"population","births","6"},{"home","least","5"},{"home","most","16"}};
        for (auto& [g,k,v]:usual) common[g].try_emplace(k,v);
    }
public:
    static Places& get() { static Places one; return one; }
    ~Places() { if (process) CloseHandle(process); }
    void draw() {
        load();
        ordinary();
        panelOwners.insert(this);
        talk();
        wait();
        shownNow=false;
        if (auto* beside=ImGui::FindWindowByName("Timeline")) if (beside->DockId) ImGui::SetNextWindowDockID(beside->DockId,ImGuiCond_FirstUseEver);
        if (front) { front=false; ImGui::SetNextWindowFocus(); }
        if (ImGui::Begin("Places")) {
            shownNow=true;
            if (!moving) before=pack();
            bar();
            const float side=std::min(400.f,ImGui::GetContentRegionAvail().x*.45f);
            if (ImGui::BeginChild("##chart",ImVec2(-side-8,0),0,ImGuiWindowFlags_NoScrollWithMouse|ImGuiWindowFlags_NoScrollbar)) chart();
            ImGui::EndChild();
            ImGui::SameLine();
            if (ImGui::BeginChild("##side",ImVec2(0,0)) && ImGui::BeginTabBar("##what")) {
                if (ImGui::BeginTabItem("Place")) { if (ImGui::BeginChild("##place")) details(); ImGui::EndChild(); ImGui::EndTabItem(); }
                if (ImGui::BeginTabItem("Life")) { if (ImGui::BeginChild("##life")) life(); ImGui::EndChild(); ImGui::EndTabItem(); }
                if (ImGui::BeginTabItem("Routes")) { if (ImGui::BeginChild("##routes")) routes(); ImGui::EndChild(); ImGui::EndTabItem(); }
                ImGui::EndTabBar();
            }
            ImGui::EndChild();
        }
        ImGui::End();
    }
    bool busy() const { return process!=nullptr; }

    // For the MCP server and extensions ------------------------------------------------------------------------------------
    Json tell(const Place& p) {
        Json one={{"id",p.id},{"name",p.name},{"kind",p.kind},{"level",p.level},{"position",{p.x,p.high?Json(p.y):Json(nullptr),p.z}},{"radius",p.radius},{"danger",p.danger},{"who",list(p.who)},
            {"squads",p.squads},{"back",p.back},{"fire",p.fire},{"things",p.things},{"stash",p.stash},{"anomalies",p.anomalies},{"matter",p.matter},{"events",p.events},{"seed",p.seed}};
        if (const auto t=told.find(p.id);t!=told.end()) { one["now"]={{"stands",t->second.stands},{"alive",t->second.alive},{"squads_at_home",t->second.squads},{"things",t->second.things}}; if (!t->second.why.empty()) one["now"]["why"]=t->second.why; }
        return one;
    }
    Json told_rules() {
        Json rest=Json::object();
        for (auto& r:rules()) { const auto& v=common[r.group][r.key]; rest[r.group][r.key]=r.flag?Json(v=="true" || v=="on"):Json(atof(v.c_str())); }
        return rest;
    }
    bool change(Place& p,const Json& a,std::string& error) {
        auto number=[&](const char* k,auto& v,float low,float high) {
            if (!a.contains(k)) return;
            if (!a[k].is_number()) { error=std::string(k)+" is a number"; return; }
            const float x=a[k].get<float>();
            if (x<low || x>high) { error=std::string(k)+" is from "+n(low)+" to "+n(high); return; }
            v=std::remove_reference_t<decltype(v)>(x);
        };
        auto flag=[&](const char* k,bool& v) { if (!a.contains(k)) return; if (!a[k].is_boolean()) error=std::string(k)+" is true or false"; else v=a[k].get<bool>(); };
        number("radius",p.radius,8,120); number("danger",p.danger,1,3); number("squads",p.squads,0,10); number("back",p.back,0,2400);
        number("anomalies",p.anomalies,0,40); number("seed",p.seed,0,1e6f);
        flag("fire",p.fire); flag("things",p.things); flag("stash",p.stash); flag("events",p.events);
        if (a.contains("name")) { if (!a["name"].is_string()) error="name is a text"; else p.name=clean(a["name"].get<std::string>()); }
        if (a.contains("matter")) {
            const auto m=a["matter"].is_string()?a["matter"].get<std::string>():"?";
            if (std::none_of(std::begin(matters),std::end(matters),[&](auto* x){ return m==x; })) error="matter is electric, gravitational, thermal, acidic or empty for mixed"; else p.matter=m;
        }
        if (a.contains("who")) {
            std::vector<std::string> who;
            if (!a["who"].is_array()) error="who is a list of squads";
            else for (auto& s:a["who"]) {
                const auto one=s.is_string()?s.get<std::string>():std::string();
                if (std::find(squadNames().begin(),squadNames().end(),one)==squadNames().end()) { error=one+" is not a squad, ask with squads: \"word\""; break; }
                who.push_back(one);
            }
            p.who=join(who);
        }
        if (a.contains("position")) {
            const auto& at=a["position"];
            if (!at.is_array() || at.size()!=3 || !at[0].is_number() || !at[2].is_number() || !(at[1].is_number() || at[1].is_null())) error="position is x, y, z, y can be null";
            else { p.x=at[0].get<float>(); p.z=at[2].get<float>(); p.high=at[1].is_number(); p.y=p.high?at[1].get<float>():0; late=true; }
        }
        return error.empty();
    }
    // {} tells everything; {"add":"camp","position":[x,null,z],...}, {"place":3,...properties}, {"place":3,"delete":true}, {"place":3,"go":true},
    // {"place":3,"event":"fight"}, {"rules":{"events":{"chance":70}}}, {"scatter":10,"apart":200,"around":[x,z],"within":500,"shares":[2,2,1]},
    // {"clearings":10,"apart":250}, {"ground":true}, {"squads":"bandit"}
    Bridge::Task task(const Json& a) {
        load();
        ordinary();
        auto once=[](auto f) { return Bridge::Task([f](Json& reply,std::string& error) { f(reply,error); return true; }); };
        auto whole=[this](Json& reply) {
            reply={{"places",Json::array()},{"rules",told_rules()},{"live",GameView::live()},{"needs_ground",late && Project::get().world()}};
            for (auto& p:all) reply["places"].push_back(tell(p));
            for (auto& [k,r]:common) if (isWay(k)) reply["routes"].push_back({{"route",r["name"]},{"points",r["points"]},{"round",r["round"]!="false"}});
            if (!note.empty()) reply["note"]=note;
        };
        auto settled=[this,since=GetTickCount64()](Json& reply) { return !GameView::live() || (!changed && !asking) || GetTickCount64()-since>15000; };
        if (a.value("show",Json(false))==Json(true)) front=true;
        if (a.contains("squads") && a["squads"].is_string()) return once([word=a["squads"].get<std::string>()](Json& reply,std::string&) {
            reply={{"squads",Json::array()}};
            for (auto& s:squadNames()) if (s.find(word)!=std::string::npos && reply["squads"].size()<300) reply["squads"].push_back(s);
        });
        if (a.contains("rules")) {
            const auto old=pack();
            std::string error;
            if (!a["rules"].is_object()) error="rules is an object";
            else for (auto& [g,keys]:a["rules"].items()) for (auto& [k,v]:keys.items()) {
                const Rule* rule=nullptr;
                for (auto& r:rules()) if (g==r.group && k==r.key) rule=&r;
                if (!rule || (rule->flag?!v.is_boolean():!v.is_number() || v.get<float>()<rule->low || v.get<float>()>rule->high)) { error=g+"."+k+(rule?" does not take this value":" is not a rule"); break; }
                common[g][k]=rule->flag?(v.get<bool>()?"true":"false"):n(v.get<float>());
            }
            if (!error.empty()) { unpack(old); return once([error](Json&,std::string& e){ e=error; }); }
            record(old);
            return [this,settled](Json& reply,std::string&) mutable { if (!settled(reply)) return false; reply={{"rules",told_rules()}}; return true; };
        }
        // {"route":"name","points":[[x,z],[x,y,z]],"round":true} makes or changes one, with "delete" removes it
        if (a.contains("route") && a["route"].is_string()) {
            const auto name=clean(a["route"].get<std::string>());
            std::string key,error;
            for (auto& [k,r]:common) if (isWay(k) && r["name"]==name) key=k;
            const auto old=pack();
            std::vector<Spot> v;
            if (a.contains("points") && a["points"].is_array()) for (auto& p:a["points"]) {
                if (!p.is_array() || p.size()<2 || p.size()>3 || std::any_of(p.begin(),p.end(),[](auto& x){ return !x.is_number(); })) { error="points are [x, z] or [x, y, z]"; break; }
                v.push_back({p[0].get<float>(),p.back().get<float>(),p.size()==3?n(p[1].get<float>()):""});
            }
            if (name.empty()) error="A route has a name";
            else if (key.empty() && v.empty()) error="There is no such route, give points for a new one";
            if (error.empty()) {
                if (a.value("delete",Json(false))==Json(true)) common.erase(key);
                else {
                    if (key.empty()) key=addWay(name,v); else if (!v.empty()) common[key]["points"]=text(v);
                    if (a.contains("round")) common[key]["round"]=a["round"]==Json(false)?"false":"true";
                    way=key;
                }
                record(old);
            }
            return [settled,name,error](Json& reply,std::string& e) mutable { if (!error.empty()) { e=error; return true; } if (!settled(reply)) return false; reply={{"route",name}}; return true; };
        }
        if (a.contains("add") || a.contains("place")) {
            const auto old=pack();
            std::string error;
            int id=0;
            if (a.contains("add")) {
                const auto kind=a["add"].is_string()?a["add"].get<std::string>():"";
                Fvector eye,look;
                if (kindOf(kind)<0) error="add is camp, lair or anomalies";
                else if (!a.contains("position") && !GameView::camera(eye,look)) error="Give a position or start the game";
                else {
                    float x=0,z=0;
                    if (a.contains("position")) { const auto& at=a["position"]; if (at.is_array() && at.size()==3 && at[0].is_number() && at[2].is_number()) { x=at[0].get<float>(); z=at[2].get<float>(); } }
                    else { x=eye.x+look.x*15; z=eye.z+look.z*15; }
                    id=next();
                    all.push_back(fill(kind,x,z,id,a.contains("danger") && a["danger"].is_number()?std::clamp(a["danger"].get<int>(),1,3):0));
                    late=true;
                }
            } else {
                id=a["place"].is_number()?a["place"].get<int>():0;
                if (!find(id)) error="There is no such place";
            }
            if (error.empty() && a.value("delete",Json(false))==Json(true)) {
                remove(id);
                return [settled,id](Json& reply,std::string&) mutable { if (!settled(reply)) return false; reply={{"deleted",id}}; return true; };
            }
            if (error.empty()) change(*find(id),a,error);
            if (error.empty() && a.contains("event")) {
                const auto e=a["event"].is_string()?a["event"].get<std::string>():"";
                if (!GameView::live()) error="Start the game first";
                else if (e!="fight" && e!="hunt" && e!="robbers" && e!="swarm") error="event is fight, hunt, robbers or swarm";
                else {
                    auto state=std::make_shared<std::pair<bool,std::string>>(false,"");
                    stage.link.run("return clair_places.event("+std::to_string(id)+",\""+e+"\")",[state](bool ok,const std::string& answer) { *state={true,ok?answer:"!"+answer}; });
                    return [state,e,id](Json& reply,std::string& bad) {
                        if (!state->first) return false;
                        if (state->second!="true") bad="Nobody came: the place does not stand, or its squads are missing";
                        else reply={{"event",e},{"place",id}};
                        return true;
                    };
                }
            }
            if (!error.empty()) { unpack(old); return once([error](Json&,std::string& e){ e=error; }); }
            chosen=id;
            record(old);
            if (a.value("go",Json(false))==Json(true)) go(id);
            return [this,settled,id](Json& reply,std::string&) mutable { if (!settled(reply)) return false; if (auto* p=find(id)) reply={{"place",tell(*p)}}; if (!note.empty()) reply["note"]=note; return true; };
        }
        if (a.contains("shares") && a["shares"].is_array() && a["shares"].size()==3) for (int i=0;i<3;++i) if (a["shares"][i].is_number()) shares[i]=std::clamp(a["shares"][i].get<int>(),0,10);
        const float away=a.contains("apart") && a["apart"].is_number()?std::clamp(a["apart"].get<float>(),20.f,3000.f):250.f;
        if (a.contains("scatter")) {
            const int how=a["scatter"].is_number()?std::clamp(a["scatter"].get<int>(),1,200):0;
            if (!how) return once([](Json&,std::string& e){ e="scatter is how many places"; });
            float at[2]{},circle=a.contains("within") && a["within"].is_number()?a["within"].get<float>():0;
            const bool around=a.contains("around") && a["around"].is_array() && a["around"].size()==2 && a["around"][0].is_number() && a["around"][1].is_number();
            if (around) { at[0]=a["around"][0].get<float>(); at[1]=a["around"][1].get<float>(); if (circle<=0) circle=500; }
            auto state=std::make_shared<std::pair<bool,std::string>>(false,"");
            const auto had=all.size();
            scatter(how,away,around?at:nullptr,circle,[state](const std::string& e){ *state={true,e}; });
            return [this,state,had,settled](Json& reply,std::string& error) mutable {
                if (!state->first) return false;
                if (!state->second.empty()) { error=state->second; return true; }
                if (!settled(reply)) return false;
                reply={{"added",Json::array()}};
                for (size_t i=had;i<all.size();++i) reply["added"].push_back(tell(all[i]));
                return true;
            };
        }
        const bool wantGround=a.value("ground",Json(false))==Json(true);
        if (a.contains("clearings") || wantGround) {
            const auto had=all.size();
            const bool begun=wantGround?ground():search(a["clearings"].is_number()?std::clamp(a["clearings"].get<int>(),1,100):10,away);
            if (!begun) return once([why=note](Json&,std::string& e){ e=why; });
            return [this,had](Json& reply,std::string& error) {
                if (process) return false;
                if (!good) { error=note; return true; }
                reply={{"note",note},{"places",all.size()}};
                if (all.size()>had) { reply["added"]=Json::array(); for (size_t i=had;i<all.size();++i) reply["added"].push_back(tell(all[i])); }
                return true;
            };
        }
        return [this,whole,settled](Json& reply,std::string&) mutable { if (!settled(reply)) return false; whole(reply); return true; };
    }
};
inline Bridge::Task Bridge::placesTask(const Json& args) { return Places::get().task(args); }
inline const bool placesPanel=[] { drawPanels.push_back([] { Places::get().draw(); }); return true; }();
}
