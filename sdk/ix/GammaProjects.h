#pragma once
// The projects of the author, as the project manager of Godot and the project browser of Unreal: a list, a new one from a
// template and the way to open another. A project is prepared by tools/editor-project.ps1, the same script that starts
// the editor by hand. The finished mod is made here too: the files of the project over the files of its extensions.
#include "GammaExtensions.h"
#include "GammaRadar.h"
#include "GammaSetup.h"
#include <atomic>
#include <shlobj.h>
#include <thread>

namespace GammaSDK {
class Projects {
    using Json=nlohmann::json;
    struct Item { std::string path,name; std::vector<std::string> levels; bool world=false,own=false; long long when=0; };
    struct Template { const char *id,*title,*about; };
    static constexpr Template templates[]={
        {"empty","An empty game","A game of your own: flat ground and a player, nothing of GAMMA but its library of models, pictures and sounds"},
        {"collect","A small game","An example to look into: find all the boxes. Two blueprints do everything"},
        {"world","The whole world","Changes the big seamless world: things, people, settings, blueprints"},
        {"level","A location","One location with everything that stands in it, walls can be moved and built anew"},
        {"copy","Copy of this project","The open project with all its files under a new name"}};
    std::vector<Item> known;
    std::vector<std::string> locations;
    int kind=0,level=0;
    bool shown=false,front=false;
    char typed[64]{},called[41]{},folder[260]{},games[260]{}; // games: where finished games go, for all projects
    std::string note,good;
    // Work that goes on beside the editor
    HANDLE process=nullptr;
    std::thread worker;
    std::atomic<bool> working=false,failed=false;
    std::atomic<int> part=0; // of the installer
    bool wrapping=false,wrapNext=false;
    std::string fault; // what the work beside the editor says
    fs::path target,made,report;
    bool openAfter=false;
    enum class Job { script,game,check } job=Job::script;
    std::vector<std::pair<std::string,std::string>> broken; // file of the project, what it names
    bool checked=false;
    std::string doing;

    static fs::path here() { std::error_code ec; return fs::current_path(ec); }
    static fs::path tools() { string_path root; FS.update_path(root,"$gre_nodes$",""); std::error_code ec; return fs::weakly_canonical(fs::path(root)/".."/".."/"tools",ec); }
    static fs::path program() { wchar_t path[1024]{}; GetModuleFileNameW(nullptr,path,1024); return path; }
    static fs::path gamesFile() { return program().parent_path()/"games.txt"; }
    static fs::path list() { return program().parent_path()/"projects.json"; }
    static fs::path shell() {
        wchar_t path[1024]{};
        if (SearchPathW(nullptr,L"pwsh.exe",nullptr,1024,path,nullptr)) return path;
        for (auto place:{L"%ProgramFiles%\\PowerShell\\7\\pwsh.exe",L"%LOCALAPPDATA%\\Microsoft\\WindowsApps\\pwsh.exe",
            L"%USERPROFILE%\\.cache\\codex-runtimes\\codex-primary-runtime\\dependencies\\native\\powershell\\pwsh.exe"}) {
            ExpandEnvironmentStringsW(place,path,1024);
            if (GetFileAttributesW(path)!=INVALID_FILE_ATTRIBUTES) return path;
        }
        return {};
    }
    static bool put(const fs::path& to,const std::string& bytes) { std::ofstream out(to,std::ios::binary|std::ios::trunc); out.write(bytes.data(),bytes.size()); out.close(); return bool(out); }
    static bool identifier(const std::string& s) { return !s.empty() && s.size()<48 && isalnum((unsigned char)s[0]) && s.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789_-")==std::string::npos; }
    // The game and the editor know only such paths
    static bool plain(const std::wstring& s) { return std::all_of(s.begin(),s.end(),[](wchar_t c){ return c>=32 && c!=127 && c!='|' && c!=';' && c!='"'; }); }
    // The name of a project is its folder: any letters and spaces, as Windows allows
    static bool folderName(const std::string& s) {
        return !s.empty() && s.size()<96 && s.front()!=' ' && s.back()!=' ' && s.back()!='.' && s.find_first_of("<>:\"/\\|?*;")==std::string::npos &&
            std::all_of(s.begin(),s.end(),[](unsigned char c){ return c>=32; });
    }
    static bool read(const fs::path& where,Item& item) {
        const auto j=Json::parse(BP::contents(where/"project.gamma.json"),nullptr,false);
        if (!j.is_object() || !plain(where.wstring())) return false;
        item.path=where.string();
        item.name=j.contains("name") && j["name"].is_string()?j["name"].get<std::string>():where.filename().string();
        item.world=j.contains("world") && j["world"].is_boolean() && j["world"].get<bool>();
        item.own=j.contains("own") && j["own"].is_boolean() && j["own"].get<bool>();
        if (j.contains("regions") && j["regions"].is_array()) for (auto& r:j["regions"]) if (r.is_string()) item.levels.push_back(r.get<std::string>());
        return true;
    }
    static bool same(const std::string& a,const std::string& b) { return !_stricmp(a.c_str(),b.c_str()); }
    void load(const fs::path& fresh={}) {
        known.clear();
        std::error_code ec;
        const auto j=Json::parse(BP::contents(list()),nullptr,false);
        auto add=[&](const fs::path& where,long long when) {
            Item item;
            if (std::any_of(known.begin(),known.end(),[&](auto& k){ return same(k.path,where.string()); }) || !read(where,item)) return;
            item.when=when;
            known.push_back(std::move(item));
        };
        const auto now=std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count();
        add(here(),now);
        if (j.is_array()) for (auto& e:j) if (e.is_object() && e.contains("path") && e["path"].is_string())
            add(e["path"].get<std::string>(),e.contains("when") && e["when"].is_number()?e["when"].get<long long>():0);
        if (!fresh.empty()) add(fresh,now);
        // Neighbours of the open project are found by themselves
        for (fs::directory_iterator it(here().parent_path(),ec),end;!ec && it!=end;it.increment(ec)) { std::error_code bad; if (it->is_directory(bad)) add(it->path(),0); }
        std::stable_sort(known.begin(),known.end(),[](auto& a,auto& b){ return a.when>b.when; });
        save();
    }
    void save() { Json out=Json::array(); for (auto& k:known) if (k.when) out.push_back({{"path",k.path},{"when",k.when}}); put(list(),out.dump(1,'\t',false,Json::error_handler_t::replace)); }
    void findLocations() {
        if (!locations.empty()) return;
        if (auto* names=FS.file_list_open("$game_levels$",FS_ListFolders|FS_RootOnly)) {
            for (auto* n:*names) {
                std::string s=n;
                while (!s.empty() && s.back()=='\\') s.pop_back();
                string_path at;
                if (identifier(s) && FS.exist(at,"$game_levels$",(s+"\\level").c_str())) locations.push_back(s);
            }
            FS.file_list_close(names);
        }
        std::sort(locations.begin(),locations.end());
        locations.erase(std::unique(locations.begin(),locations.end()),locations.end());
    }
    bool run(const std::wstring& arguments,const std::string& what) {
        const auto pwsh=shell();
        if (pwsh.empty()) { note="PowerShell 7 is not installed"; return false; }
        report=program().parent_path()/"project.txt";
        SECURITY_ATTRIBUTES inherit{sizeof(inherit),nullptr,TRUE};
        const HANDLE log=CreateFileW(report.c_str(),GENERIC_WRITE,FILE_SHARE_READ|FILE_SHARE_WRITE,&inherit,CREATE_ALWAYS,0,nullptr);
        STARTUPINFOW si{sizeof(si)};
        si.dwFlags=STARTF_USESTDHANDLES;
        si.hStdOutput=si.hStdError=log;
        PROCESS_INFORMATION pi{};
        auto line=L"\""+pwsh.wstring()+L"\" -NoProfile -NonInteractive -File \""+(tools()/"editor-project.ps1").wstring()+L"\" "+arguments;
        const BOOL begun=CreateProcessW(pwsh.c_str(),line.data(),nullptr,nullptr,TRUE,CREATE_NO_WINDOW,nullptr,nullptr,&si,&pi);
        if (log!=INVALID_HANDLE_VALUE) CloseHandle(log);
        if (!begun) { note="PowerShell did not start"; return false; }
        CloseHandle(pi.hThread);
        process=pi.hProcess;
        job=Job::script;
        doing=what;
        note.clear(); good.clear();
        return true;
    }
    // The engine itself sees all files in their true order, so it gathers the game and finds broken references
    bool pack(bool check) {
        if (note=locked();!note.empty()) return false;
        if (Scene->IsUnsaved()) { note="Save the level first"; return false; }
        const bool wide=Project::get().world();
        const auto root=wide && worldFolder()?fs::path(worldFolder()):here()/"play";
        std::string level;
        if (!wide) {
            const auto* id=Project::get().playRegion();
            if (!id) { note="Open the start level of the project"; return false; }
            level=id;
        }
        std::wstring place;
        if (const char* why=PlayView::files(wide?nullptr:level.c_str(),root,place)) { note=why; return false; }
        unsigned graphs=0;
        if (!BP::build(graphs) && !check) { note="A blueprint has an error, open it and look"; return false; }
        string_path engine,libraries;
        FS.update_path(engine,"$gre_engine$","AnomalyDX11.exe");
        FS.update_path(libraries,"$gre_libraries$","");
        made=here()/"build"/(check?"check":"game");
        if (!check && *games) {
            const fs::path all=games;
            if (!all.is_absolute() || !plain(all.wstring())) { note="The folder of games must have a full path"; return false; }
            made=all/here().filename();
        }
        std::error_code ec;
        fs::remove(made/"progress.txt",ec);
        fs::create_directories(made,ec);
        if (ec) { note="The folder of the game can not be made"; return false; }
        if (!check) {
            // A folder with files of somebody else is left alone
            if (!fs::exists(made/"game.txt",ec) && !fs::is_empty(made,ec)) { note="The folder "+made.string()+" is not empty"; return false; }
            Projects::put(made/"game.txt",here().string());
        }
        // A game of one location begins there: where it was played last or at the first place to walk
        if (!check && !wide && !Project::get().own() && !Project::get().levels().empty()) {
            const auto start=root/"gamedata"/"configs"/"gre_play.ltx";
            const auto& first=Project::get().levels().front();
            const auto was=BP::contents(start);
            if (was.find("level = "+first+"\n")==std::string::npos && was.find("level = "+first+"\r")==std::string::npos) {
                fs::create_directories(start.parent_path(),ec);
                Projects::put(start,"[start]\nlevel = "+first+"\nx = 0\ny = 0\nz = 0\nyaw = 0\nground = false\n");
            }
        }
        if (!check && Project::get().own()) for (auto& l:Project::get().levels()) Radar::put(here()/"gamedata",l);
        std::string levels;
        if (!wide) { levels=Project::get().own()?"":"fake_start"; for (auto& l:Project::get().levels()) levels+=","+l; }
        std::vector<std::pair<const wchar_t*,std::wstring>> words={{L"GRE_PACK",made.wstring()},{L"GRE_PACK_LEVELS",{levels.begin(),levels.end()}},
            {L"GRE_PACK_OWN",(here()/"gamedata").wstring()},{L"GRE_PACK_CHECK",check?L"1":L""},{L"GRE_PACK_LEAN",Project::get().own()?L"1":L""}};
        std::wstring path(32768,0);
        path.resize(GetEnvironmentVariableW(L"PATH",path.data(),DWORD(path.size())));
        SetEnvironmentVariableW(L"PATH",(fs::path(libraries).wstring()+L";"+path).c_str());
        for (auto& [k,v]:words) SetEnvironmentVariableW(k,v.empty()?nullptr:v.c_str());
        STARTUPINFOW si{sizeof(si)};
        PROCESS_INFORMATION pi{};
        auto line=L"\""+fs::path(engine).wstring()+L"\" -nosplash"+place;
        const BOOL begun=CreateProcessW(fs::path(engine).c_str(),line.data(),nullptr,nullptr,FALSE,BELOW_NORMAL_PRIORITY_CLASS,nullptr,root.c_str(),&si,&pi);
        SetEnvironmentVariableW(L"PATH",path.c_str());
        for (auto& [k,v]:words) SetEnvironmentVariableW(k,nullptr);
        if (!begun) { note="The engine did not start"; return false; }
        CloseHandle(pi.hThread);
        process=pi.hProcess;
        job=check?Job::check:Job::game;
        doing=check?"Looking for broken references":"Making the game";
        target=root;
        note.clear(); good.clear();
        return true;
    }
    std::pair<int,std::string> progress() const {
        std::istringstream in(BP::contents(made/"progress.txt"));
        int percent=0;
        std::string what;
        in>>percent;
        std::getline(in>>std::ws,what);
        return {percent,what};
    }
    void packed(bool well) {
        const auto [percent,what]=progress();
        if (!well || percent!=100) { note=percent<0?what:"The engine stopped before the end"; Msg("! GRE projects: %s",note.c_str()); return; }
        broken.clear();
        std::istringstream in(BP::contents(made/"missing.txt"));
        for (std::string line;std::getline(in,line);) {
            if (!line.empty() && line.back()=='\r') line.pop_back();
            if (const auto tab=line.find('\t');tab!=line.npos) broken.emplace_back(line.substr(0,tab),line.substr(tab+1));
        }
        checked=true;
        if (job==Job::check) { good=broken.empty()?"Everything that the project names is in its place":std::to_string(broken.size())+" references lead nowhere"; return; }
        Item self;
        std::string name=read(here(),self)?self.name:"game";
        for (auto& c:name) if ((unsigned char)c<32 || strchr("\\/:*?\"<>|;",c)) c='_';
        string_path engine,libraries;
        FS.update_path(engine,"$gre_engine$","");
        FS.update_path(libraries,"$gre_libraries$","");
        std::error_code ec;
        const auto put=[&](const fs::path& from,const fs::path& to) { fs::copy_file(from,to,fs::copy_options::overwrite_existing,ec); return !ec; };
        // The program and everything that Windows may not have
        bool right=put(fs::path(engine)/"AnomalyDX11.exe",made/(name+".exe"));
        for (auto* dll:{"discord_game_sdk.dll","icudt65.dll","icuuc65.dll","soft_oal.dll","alsoft.ini","tbb.dll"}) right=put(fs::path(libraries)/dll,made/dll) && right;
        put(fs::path(engine)/"nvngx_dlss.dll",made/"nvngx_dlss.dll");
        wchar_t windows[MAX_PATH]{};
        GetSystemDirectoryW(windows,MAX_PATH);
        for (auto* dll:{"msvcp140.dll","vcruntime140.dll","vcruntime140_1.dll","d3dx9_43.dll","d3dx11_43.dll","d3dcompiler_47.dll"}) right=put(fs::path(windows)/dll,made/dll) && right;
        std::istringstream mounts(BP::contents(target/"fsgame.ltx"));
        std::string files,settings;
        for (std::string line;std::getline(mounts,line);) {
            if (!line.empty() && line.back()=='\r') line.pop_back();
            if (line.rfind("$gre_",0)==0) continue;
            if (line.rfind("$game_data$",0)==0) files+="$arch_dir$ = false|false|$fs_root$|db\\\r\n";
            files+=line+"\r\n";
        }
        right=Projects::put(made/"fsgame.ltx",files) && right;
        fs::create_directories(made/"appdata",ec);
        std::istringstream user(BP::contents(target/"appdata"/"user.ltx"));
        for (std::string line;std::getline(user,line);) {
            if (!line.empty() && line.back()=='\r') line.pop_back();
            if (line.rfind("vid_mode",0)==0 || line.rfind("rs_screenmode",0)==0) continue;
            settings+=line+"\r\n";
        }
        right=Projects::put(made/"appdata"/"user.ltx",settings+"rs_screenmode borderless\r\n") && right;
        fs::create_directories(made/"gamedata",ec);
        for (auto* extra:{"progress.txt","missing.txt","levels.txt"}) fs::remove(made/extra,ec);
        if (!right) { note="Some files of the game were not copied"; return; }
        good="The game is ready: "+name+".exe";
        if (!broken.empty()) good+=", "+std::to_string(broken.size())+" references lead nowhere";
    }
    // The location of an own game as one more map for new worlds: its level, its spawn, its pictures and a line in the list of maps
    bool share() {
        if (note=locked();!note.empty()) return false;
        Item item;
        const auto from=here();
        if (!read(from,item) || !item.own || item.levels.size()!=1) { note="A game of your own with one location becomes a map"; return false; }
        if (Scene->IsUnsaved()) { note="Save the level first"; return false; }
        string_path root;
        std::error_code ec;
        const auto level=item.levels.front();
        const auto world=pSettings && FS.path_exist("$gre_world$")?fs::path(FS.update_path(root,"$gre_world$","")).parent_path().parent_path()/"gamedata":fs::path();
        if (world.empty() || !fs::is_directory(world,ec)) { note="There is no big world on this computer"; return false; }
        if (!fs::exists(from/"gamedata"/"levels"/level/"level.geom",ec)) { note="Build the level first"; return false; }
        openAfter=false;
        target.clear();
        made=world/"levels"/level;
        return beside("Giving the map to the world",[from,world,level,name=item.name] {
            std::error_code ec;
            const auto fresh=world/"levels"/(level+".new");
            fs::remove_all(fresh,ec);
            fs::create_directories(world/"levels",ec);
            fs::create_directories(world/"spawns",ec);
            if (!merge(from/"gamedata"/"levels"/level,fresh)) return false;
            fs::remove_all(world/"levels"/level,ec);
            fs::rename(fresh,world/"levels"/level,ec);
            if (ec) return false;
            fs::copy_file(from/"gamedata"/"spawns"/"all.spawn",world/"spawns"/(level+".spawn"),fs::copy_options::overwrite_existing,ec);
            if (ec || !merge(from/"gamedata"/"textures"/"imported",world/"textures"/"imported")) return false;
            Radar::put(world,level);
            // Numbers of locations of the pack end at 36
            unsigned id=0;
            for (char c:level) id=id*31+(unsigned char)c;
            const auto table=world/"configs"/"gamma_ray"/("mod_maps_"+level+".ltx");
            fs::create_directories(table.parent_path(),ec);
            return put(world/"configs"/("mod_game_levels_"+level+".ltx"),"![levels]\r\n"+level+"\r\n\r\n["+level+"]\r\nname = "+level+"\r\ncaption = \""+level+"\"\r\noffset = 0, 0, 0\r\nweathers = [default]\r\nid = "+std::to_string(60+id%190)+"\r\n") &&
                put(world/"configs"/("mod_game_maps_single_"+level+".ltx"),"![level_maps_single]\r\n"+level+" =\r\n\r\n["+level+"]\r\nglobal_rect = 500, 1300, 520, 1320\r\nweathers = atmosfear\r\ntexture = ui\\ui_nomap2\r\nbound_rect = -100, -100, 100, 100\r\n") &&
                (fs::exists(table,ec) || put(table,"![maps]\r\n"+level+"\r\n\r\n["+level+"]\r\nname = "+name+"\r\ntext = clair_map_match_text\r\nspawn = "+level+"\r\nstarts = false\r\nmodes = deathmatch\r\nmatch = true\r\n"));
        });
    }
    bool busy() const { return process || working; }
    std::string locked() const {
        if (busy()) return "The work on a project still goes on";
        if (playing()) return "Stop the game first";
        return Workspace::get().busy();
    }
    bool open(const std::string& path) {
        Item item;
        std::error_code ec;
        const auto where=fs::weakly_canonical(fs::path(path),ec);
        if (note=locked();!note.empty()) return false;
        if (ec || !read(where,item)) { note="There is no project in this folder"; return false; }
        if (same(where.string(),here().string())) { note="This project is open"; return false; }
        if (Scene->IsUnsaved()) { note="Save or undo the open level first"; return false; }
        target=where;
        openAfter=true;
        return run(L"-Project \""+where.wstring()+L"\""+(item.world?L" -World":L""),"Opening "+item.name);
    }
    bool create(const std::string& name,const std::string& type,const std::string& location,const std::string& root,bool openIt) {
        if (note=locked();!note.empty()) return false;
        if (!folderName(name)) { note="This name can not be a folder"; return false; }
        std::error_code ec;
        const auto where=fs::weakly_canonical(fs::path(root)/name,ec);
        if (ec || !where.is_absolute() || !plain(where.wstring())) { note="The folder must have a full path"; return false; }
        if (fs::exists(where,ec)) { note="This folder is already there"; return false; }
        const auto place=L"-Project \""+where.wstring()+L"\"";
        openAfter=openIt;
        target=where;
        if (type=="level") {
            findLocations();
            if (std::find(locations.begin(),locations.end(),location)==locations.end()) { note="There is no such location"; return false; }
            if (location.size()<1 || !isalpha((unsigned char)location[0])) { note="This location can not be taken"; return false; }
            return run(place+L" -Import "+std::wstring(location.begin(),location.end()),"Taking "+location+" apart, this takes some minutes");
        }
        if (type=="empty" || type=="collect") {
            if (type=="empty" && !location.empty() && (location.size()>40 || !islower((unsigned char)location[0]) || location.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789_-")!=std::string::npos)) { note="A location is called with small Latin letters and digits"; return false; }
            return run(place+L" -Empty"+(type=="empty"?location.empty()?L"":L" -Location "+std::wstring(location.begin(),location.end()):L" -Example collect"),"Making "+name);
        }
        if (type=="world") {
            if (!fs::create_directories(where,ec) || ec) { note="The folder can not be made"; return false; }
            return run(place+L" -World","Making "+name);
        }
        if (type!="copy") { note="There is no such template"; return false; }
        if (Scene->IsUnsaved()) { note="Save or undo the open level first"; return false; }
        const auto from=here();
        const auto inside=where.lexically_relative(from);
        if (!inside.empty() && *inside.begin()!="..") { note="The copy can not lie inside of the project"; return false; }
        auto about=Json::parse(BP::contents(from/"project.gamma.json"),nullptr,false);
        if (!about.is_object()) { note="The open project can not be read"; return false; }
        GUID guid;
        CoCreateGuid(&guid);
        char id[40];
        sprintf_s(id,"p_%08lx%04x%04x%02x%02x%02x%02x%02x%02x%02x%02x",guid.Data1,guid.Data2,guid.Data3,guid.Data4[0],guid.Data4[1],guid.Data4[2],guid.Data4[3],guid.Data4[4],guid.Data4[5],guid.Data4[6],guid.Data4[7]);
        about["id"]=id;
        about["name"]=name;
        return beside("Copying the project",[from,where,text=about.dump(1,'\t',false,Json::error_handler_t::replace)] {
            for (auto* part:{"rawdata","gamedata","addons","source","import"}) if (!merge(from/part,where/part)) return false;
            std::error_code ec;
            for (auto* part:{"rawdata/objects","rawdata/levels","gamedata"}) fs::create_directories(where/part,ec);
            return put(where/"project.gamma.json",text);
        });
    }
    static bool merge(const fs::path& from,const fs::path& to) {
        std::error_code ec;
        if (!fs::exists(from,ec)) return true;
        fs::create_directories(to,ec);
        if (ec) return false;
        fs::copy(from,to,fs::copy_options::recursive|fs::copy_options::overwrite_existing,ec);
        return !ec;
    }
    template<class Work> bool beside(const std::string& what,Work work) {
        if (worker.joinable()) worker.join();
        working=true;
        failed=false;
        doing=what;
        note.clear(); good.clear();
        worker=std::thread([this,work] { if (!work()) failed=true; working=false; });
        return true;
    }
    // The mod: gamedata of the extensions and of the project over it, as Mod Organizer takes it
    bool mod() {
        if (note=locked();!note.empty()) return false;
        if (Scene->IsUnsaved()) { note="Save the level first"; return false; }
        unsigned graphs=0;
        if (!BP::build(graphs)) { note="A blueprint has an error, open it and look"; return false; }
        // The scene of the world and its plants are written into the project
        std::wstring place;
        if (Project::get().world() && worldFolder()) if (const char* why=PlayView::files(nullptr,worldFolder(),place)) { note=why; return false; }
        const auto from=here();
        Item self;
        if (!read(from,self)) { note="The open project can not be read"; return false; }
        std::string name=self.name;
        for (auto& c:name) if ((unsigned char)c<32 || strchr("\\/:*?\"<>|;",c)) c='_';
        made=from/"build"/(name+".zip");
        const auto layers=extensionLayers?extensionLayers():std::vector<fs::path>();
        openAfter=false;
        target.clear();
        wchar_t windows[MAX_PATH]{};
        GetSystemDirectoryW(windows,MAX_PATH);
        return beside("Making the mod",[from,layers,name,zip=made,tar=fs::path(windows)/"tar.exe"] {
            std::error_code ec;
            const auto stage=from/"build"/".mod";
            fs::remove_all(stage,ec);
            const auto inner=stage/name/"gamedata";
            for (auto& l:layers) if (!merge(l,inner)) return false;
            if (!merge(from/"gamedata",inner)) return false;
            fs::remove(zip,ec);
            auto line=L"\""+tar.wstring()+L"\" -a -c -f \""+zip.wstring()+L"\" -C \""+stage.wstring()+L"\" \""+fs::path(name).wstring()+L"\"";
            STARTUPINFOW si{sizeof(si)};
            PROCESS_INFORMATION pi{};
            DWORD code=1;
            if (CreateProcessW(tar.c_str(),line.data(),nullptr,nullptr,FALSE,CREATE_NO_WINDOW,nullptr,nullptr,&si,&pi)) {
                WaitForSingleObject(pi.hProcess,INFINITE);
                GetExitCodeProcess(pi.hProcess,&code);
                CloseHandle(pi.hThread);
                CloseHandle(pi.hProcess);
            }
            fs::remove_all(stage,ec);
            return !code && fs::exists(zip,ec);
        });
    }
    // The finished game in one file. When there is no game yet, or the project has changed since, it is made first
    bool installer() {
        if (note=locked();!note.empty()) return false;
        if (!pack(false)) return false;
        wrapNext=true;
        return true;
    }
    void wrap() {
        Item self;
        std::string name=read(here(),self)?self.name:"game";
        for (auto& c:name) if ((unsigned char)c<32 || strchr("\\/:*?\"<>|;",c)) c='_';
        const auto stub=program().parent_path()/"ClairSetup.exe",game=made,to=made.parent_path()/(name+"-setup.exe");
        part=0; fault.clear();
        target.clear(); openAfter=false;
        if (!beside("Making the installer",[this,stub,game,name,to] { fault=Setup::make(stub,game,name,to,part); return fault.empty(); })) return;
        made=to;
        wrapping=true;
    }
    void leave() {
        // The other editor needs the name of the bridge, so this one lets it go first
        Item item;
        if (!read(target,item)) { note="The project can not be read"; return; }
        bridge.close();
        const auto exe=program();
        auto line=L"\""+exe.wstring()+L"\" -fsltx gre.generated.ltx -gamma-load-start";
        STARTUPINFOW si{sizeof(si)};
        PROCESS_INFORMATION pi{};
        if (!CreateProcessW(exe.c_str(),line.data(),nullptr,nullptr,FALSE,CREATE_BREAKAWAY_FROM_JOB,nullptr,target.c_str(),&si,&pi) &&
            !CreateProcessW(exe.c_str(),line.data(),nullptr,nullptr,FALSE,0,nullptr,target.c_str(),&si,&pi)) { note="The other editor did not start"; bridge.open(); return; }
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
        ExecCommand(COMMAND_QUIT);
    }
    void finished(bool well) {
        if (!well) {
            note=fault.empty()?"It did not work":fault;
            fault.clear();
            if (process) { // the last words of the script say why
                std::istringstream in(BP::contents(report));
                std::string line,last;
                while (std::getline(in,line)) { line.erase(line.find_last_not_of(" \r\t")+1); if (!line.empty()) last=line; }
                const auto text=last.find("| ");
                if (!last.empty()) note=Bridge::utf8(last.substr(text==std::string::npos?0:text+2).c_str());
            }
            Msg("! GRE projects: %s",note.c_str());
            return;
        }
        if (target.empty()) { good=(wrapping?"The installer is ready: ":"The mod is ready: ")+made.filename().string(); return; }
        load(target);
        if (openAfter) leave();
        else good=target.filename().string()+" is ready";
    }
    void draw() {
        if (!shown) return;
        if (front) { front=false; ImGui::SetNextWindowFocus(); }
        ImGui::SetNextWindowSize(ImVec2(620,520),ImGuiCond_FirstUseEver);
        ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(),ImGuiCond_FirstUseEver,ImVec2(.5f,.5f));
        if (ImGui::Begin("Projects",&shown,ImGuiWindowFlags_NoDocking)) {
            ImGui::BeginDisabled(busy());
            std::string wanted;
            const float below=ImGui::GetFrameHeightWithSpacing()*8.5f+60;
            if (ImGui::BeginChild("##known",ImVec2(0,std::max(80.f,ImGui::GetContentRegionAvail().y-below)))) {
                for (auto& k:known) {
                    ImGui::PushID(k.path.c_str());
                    const bool now=same(k.path,here().string());
                    ImGui::AlignTextToFramePadding();
                    ImGui::TextUnformatted(k.name.c_str());
                    ImGui::SameLine(200);
                    std::string what=k.world?"the whole world":k.own?"own game":"";
                    for (auto& l:k.levels) what+=(what.empty()?"":", ")+l;
                    ImGui::TextDisabled("%s",what.c_str());
                    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s",k.path.c_str());
                    ImGui::SameLine(ImGui::GetContentRegionMax().x-70);
                    if (now) ImGui::TextDisabled("open");
                    else if (ImGui::Button("Open")) wanted=k.path;
                    ImGui::PopID();
                }
            }
            ImGui::EndChild();
            const bool browse=ImGui::Button("Open another folder...");
            ImGui::SetNextItemWidth(430);
            if (ImGui::InputTextWithHint("##games","where finished games go",games,sizeof(games))) Projects::put(gamesFile(),games);
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("Finished games go here");
            ImGui::SeparatorText("New project");
            for (int i=0;i<int(std::size(templates));++i) {
                if (i) ImGui::SameLine();
                ImGui::RadioButton(templates[i].title,&kind,i);
                if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s",templates[i].about);
            }
            ImGui::TextDisabled("%s",templates[kind].about);
            ImGui::SetNextItemWidth(200);
            ImGui::InputTextWithHint("##name","name",typed,sizeof(typed));
            if (!strcmp(templates[kind].id,"empty")) {
                ImGui::SameLine();
                ImGui::SetNextItemWidth(220);
                ImGui::InputTextWithHint("##called","name of the location: main",called,sizeof(called));
            }
            if (!strcmp(templates[kind].id,"level")) {
                findLocations();
                ImGui::SameLine();
                ImGui::SetNextItemWidth(220);
                if (ImGui::BeginCombo("##location",level<int(locations.size())?locations[level].c_str():"")) {
                    for (int i=0;i<int(locations.size());++i) if (ImGui::Selectable(locations[i].c_str(),i==level)) level=i;
                    ImGui::EndCombo();
                }
            }
            ImGui::SetNextItemWidth(430);
            ImGui::InputTextWithHint("##folder","folder",folder,sizeof(folder));
            ImGui::SameLine();
            const bool make=ImGui::Button("Create");
            ImGui::EndDisabled();
            if (busy()) {
                if (process && job!=Job::script) ImGui::ProgressBar(std::clamp(progress().first/100.f,0.f,1.f),ImVec2(-1,0));
                else if (wrapping) ImGui::ProgressBar(part/100.f,ImVec2(-1,0));
                else ImGui::ProgressBar(-float(ImGui::GetTime()),ImVec2(-1,0),"");
                ImGui::TextDisabled("%s",doing.c_str()); }
            else if (!note.empty()) ImGui::TextColored(ink(ImVec4(1,.72f,.4f,1)),"%s",note.c_str());
            else if (!good.empty()) {
                ImGui::TextUnformatted(good.c_str());
                if (!made.empty() && target!=here()) { ImGui::SameLine(); if (ImGui::SmallButton("Show")) ShellExecuteW(nullptr,L"open",made.parent_path().c_str(),nullptr,nullptr,SW_SHOWNORMAL); }
                if (checked && !broken.empty() && ImGui::BeginChild("##broken")) for (auto& [file,name]:broken) ImGui::Text("%s   %s",file.c_str(),name.c_str());
                if (checked && !broken.empty()) ImGui::EndChild();
            }
            if (!wanted.empty()) open(wanted);
            if (browse) {
                BROWSEINFOW ask{GetActiveWindow()};
                ask.lpszTitle=L"Folder of a project";
                ask.ulFlags=BIF_RETURNONLYFSDIRS|BIF_NEWDIALOGSTYLE;
                wchar_t path[MAX_PATH]{};
                if (auto* picked=SHBrowseForFolderW(&ask)) { SHGetPathFromIDListW(picked,path); CoTaskMemFree(picked); }
                if (*path) open(fs::path(path).string());
            }
            if (make && create(typed,templates[kind].id,!strcmp(templates[kind].id,"empty")?std::string(called):level<int(locations.size())?locations[level]:"",folder,true)) typed[0]=0;
        }
        ImGui::End();
    }
    // {} lists them, {open:path}, {create:name,template,location,folder,open}, {mod:true} makes the mod, {game:true} the game, {check:true} looks for broken references
    Bridge::Task serve(const Json& args) {
        auto str=[&](const char* k) { const auto it=args.find(k); return it!=args.end() && it->is_string()?it->get<std::string>():std::string(); };
        auto flag=[&](const char* k) { const auto it=args.find(k); return it!=args.end() && it->is_boolean() && it->get<bool>(); };
        const auto fail=[](std::string why) { return Bridge::Task([why](Json&,std::string& error){ error=why; return true; }); };
        bool begun=false;
        if (const auto name=str("create");!name.empty()) {
            const auto type=str("template"),root=str("folder");
            if (!create(name,type.empty()?"empty":type,str("location"),root.empty()?here().parent_path().string():root,flag("open"))) return fail(note);
            begun=true;
        } else if (const auto path=str("open");!path.empty()) {
            if (!open(path)) return fail(note);
            return [](Json& reply,std::string&) { reply={{"opening",true}}; return true; }; // this editor closes, the answer goes before
        } else if (flag("installer")) { if (const auto to=str("folder");!to.empty()) { strncpy_s(games,to.c_str(),_TRUNCATE); Projects::put(gamesFile(),games); } if (!installer()) return fail(note); begun=true; }
        else if (flag("map")) { if (!share()) return fail(note); begun=true; }
        else if (flag("mod")) { if (!mod()) return fail(note); begun=true; }
        else if (flag("game") || flag("check")) {
            if (const auto to=str("folder");!to.empty()) { strncpy_s(games,to.c_str(),_TRUNCATE); Projects::put(gamesFile(),games); }
             if (!pack(flag("check"))) return fail(note); begun=true; }
        if (flag("show")) shown=front=true;
        if (flag("locations")) findLocations();
        return [this,begun](Json& reply,std::string& error) {
            if (begun && busy()) return false;
            if (begun && !note.empty()) { error=note; return true; }
            reply={{"open",here().string()},{"working",busy()?doing:""},{"projects",Json::array()}};
            if (!good.empty()) reply["done"]=good;
            if (begun && checked) { reply["broken"]=Json::array(); for (auto& [file,name]:broken) if (reply["broken"].size()<200) reply["broken"].push_back({{"file",file},{"name",name}}); }
            for (auto& k:known) reply["projects"].push_back({{"name",k.name},{"path",k.path},{"world",k.world},{"own",k.own},{"levels",k.levels}});
            if (!locations.empty()) reply["locations"]=locations;
            return true;
        };
    }
public:
    static Projects& get() { static Projects one; return one; }
    void start() {
        load();
        strncpy_s(games,BP::contents(gamesFile()).c_str(),_TRUNCATE);
        strncpy_s(folder,here().parent_path().string().c_str(),_TRUNCATE);
        Bridge::more["projects"]=[this](const Json& args) { return serve(args); };
        drawPanels.push_back([this] { draw(); });
        fileMenu=[this] {
            if (ImGui::MenuItem("Projects...")) { load(); shown=front=true; }
            if (ImGui::MenuItem("Make the mod",nullptr,false,!busy())) { mod(); shown=front=true; }
            if (ImGui::MenuItem("Give the map to the world",nullptr,false,!busy())) { share(); shown=front=true; }
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("The location of an own game becomes one more map to choose when a new world is made");
            if (ImGui::MenuItem("Make the game",nullptr,false,!busy())) { pack(false); shown=front=true; }
            if (ImGui::MenuItem("Make the installer",nullptr,false,!busy())) { installer(); shown=front=true; }
            if (ImGui::MenuItem("Check references",nullptr,false,!busy())) { pack(true); shown=front=true; }
            ImGui::Separator();
        };
    }
    void pump() {
        if (process) {
            if (WaitForSingleObject(process,0)!=WAIT_OBJECT_0) return;
            DWORD code=1;
            GetExitCodeProcess(process,&code);
            const bool wants=wrapNext && job==Job::game;
            wrapNext=false;
            if (job!=Job::script) packed(!code); else finished(!code);
            CloseHandle(process);
            process=nullptr;
            if (wants && note.empty()) wrap();
        } else if (worker.joinable() && !working) {
            worker.join();
            // A copy still has to be prepared for this computer
            if (!failed && !target.empty()) { Item item; if (read(target,item) && run(L"-Project \""+target.wstring()+L"\""+(item.world?L" -World":L""),doing)) return; failed=true; }
            finished(!failed);
            wrapping=false;
        }
    }
    void close() { if (worker.joinable()) worker.join(); if (process) CloseHandle(process); process=nullptr; }
};
}
