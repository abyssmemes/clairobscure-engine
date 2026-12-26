#pragma once
// Play starts the Monolith engine as its own process, its window stands in the Game page (GammaGame.h).
// The game reads the compiled project above the installed GAMMA. Everything it
// writes goes to <project>/play. The launcher prepares that folder.
#include <filesystem>
#include <fstream>

namespace GammaSDK {
class PlayView {
    HANDLE job=nullptr,child=nullptr;
    void cleanup() {
        for (auto* handle:{&child,&job}) {
            if (*handle) CloseHandle(*handle);
            *handle=nullptr;
        }
        stage.reset();
    }
    bool fail(const char* source) {
        Msg("! GRE Play: %s, error=%u",source,unsigned(GetLastError()));
        cleanup();
        return false;
    }
public:
    bool running() const { return child!=nullptr; }
    void stop() { if (child) TerminateJobObject(job,0); }
    // Writes what a new game of the open project reads. Says what went wrong, or nothing
    static const char* files(const char* level,const std::filesystem::path& root,std::wstring& place) {
        namespace fs=std::filesystem;
        std::error_code error;
        // GAMMA consumes the character choice on every new game.
        const auto configs=root/"gamedata"/"configs";
        fs::create_directories(configs,error);
        if (!fs::copy_file(root/"axr_options.ltx",configs/"axr_options.ltx",fs::copy_options::overwrite_existing,error))
            return "prepare the project with tools/editor-project.ps1";
        const bool big=Project::get().world();
        if (big && worldReady) {
            static std::string why;
            why.clear();
            for (const auto until=GetTickCount64()+90000;!worldReady(why) && GetTickCount64()<until;) Sleep(5);
            if (!why.empty()) return why.c_str();
        }
        const std::string where=big?(worldLevel?worldLevel():""):level?level:"";
        if (big && !level) fs::remove(configs/"gre_play.ltx",error); // the usual beginning of the game
        if (level) {
        // Start on the ground below the editor camera.
        auto position=UI->CurrentView().m_Camera.GetPosition();
        SRayPickInfo hit;
        hit.inf.range=500.f;
        bool ground=Scene->RayPickObject(500.f,position,Fvector().set(0,-1,0),OBJCLASS_SCENEOBJECT,&hit,nullptr);
        Fvector below,normal;
        if (big && pickWorld && pickWorld(position,Fvector().set(0,-1,0),below,normal) && (!ground || below.y>hit.pt.y)) { ground=true; hit.pt=below; }
        if (ground) position=hit.pt;
        const auto look=UI->CurrentView().m_Camera.GetDirection();
        std::ofstream start(configs/"gre_play.ltx",std::ios::trunc);
        start<<"[start]\nlevel = "<<where<<"\nx = "<<position.x<<"\ny = "<<position.y+.1f<<"\nz = "<<position.z
            <<"\nyaw = "<<-look.getH()<<"\nground = "<<(ground?"true":"false")<<'\n';
        start.close();
        if (!start) return "start position";
        if (big && !ground) fs::remove(configs/"gre_play.ltx",error);
        }
        // The scene of the world is a file of the project, so it goes into the finished mod and game by itself
        if (big) fs::remove(configs/"gre_scene.ltx",error);
        if (big) fs::create_directories(fs::current_path()/"gamedata"/"configs",error);
        if ((level || (big && !LTools->m_LastFileName.empty())) && !sceneSync.begin(big?fs::current_path()/"gamedata"/"configs"/"gre_scene.ltx":configs/"gre_scene.ltx",where)) return "changes of the scene";
        // The files of a world project lie on top of the world
        fs::create_directories(fs::current_path()/"gamedata"/"configs",error);
        const auto layers=extensionLayers?extensionLayers():std::vector<fs::path>();
        const bool above=big;
        if (above || !layers.empty()) {
            // The files of extensions lie under the files of the project
            const auto own=(fs::current_path()/"gamedata").string()+"\\|";
            auto extensions=[&,done=false](std::ostream& out) mutable {
                if (done) return;
                done=true;
                int i=800;
                for (auto& l:layers) out<<"$gre_layer_"<<i++<<"$ = true|false|"<<l.string()<<"\\|\n";
            };
            std::ifstream from(root/"fsgame.ltx");
            std::ofstream to(root/"fsgame_project.ltx",std::ios::trunc);
            std::string line;
            while (std::getline(from,line)) {
                if (line.size()>own.size() && !_stricmp(line.c_str()+line.size()-own.size(),own.c_str())) extensions(to);
                if (line.rfind("$game_data$",0)==0) extensions(to);
                if (above && line.rfind("$game_data$",0)==0) to<<"$gre_layer_900$ = true|false|"<<(fs::current_path()/"gamedata").string()<<"\\|\n";
                to<<line<<'\n';
            }
            to.close();
            if (!to) return "file system of the project";
            place=L" -fsltx fsgame_project.ltx";
        }
        return nullptr;
    }
    bool start(const char* level) {
        if (running()) return false;
        const bool big=Project::get().world();
        stage.level=level || big?LTools->m_LastFileName.c_str():"";
        stage.fell=false;
        namespace fs=std::filesystem;
        std::error_code error;
        if (big && !worldFolder()) return fail("prepare the whole world");
        const auto root=level && !big?fs::current_path()/"play":fs::path(worldFolder());
        string_path engine,libraries;
        FS.update_path(engine,"$gre_engine$","AnomalyDX11.exe");
        FS.update_path(libraries,"$gre_libraries$","");
        if (!fs::exists(engine,error)) return fail("build the engine with tools/build-monolith.ps1");
        std::wstring place;
        if (const char* why=files(level,root,place)) return fail(why);
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
        limits.BasicLimitInformation.LimitFlags=JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        job=CreateJobObjectW(nullptr,nullptr);
        if (!job || !SetInformationJobObject(job,JobObjectExtendedLimitInformation,&limits,sizeof(limits))) return fail("job");
        // A graph with a fault keeps its last good script
        unsigned graphs=0;
        BP::build(graphs);
        // Only the game sees the installed libraries.
        std::wstring path(32768,0);
        path.resize(GetEnvironmentVariableW(L"PATH",path.data(),DWORD(path.size())));
        SetEnvironmentVariableW(L"PATH",(fs::path(libraries).wstring()+L";"+path).c_str());
        if (stage.host) {
            const auto& r=stage.rect;
            place+=L" -gre_host "+std::to_wstring(reinterpret_cast<unsigned long long>(stage.host))+L" -gre_place "+
                std::to_wstring(r.left)+L","+std::to_wstring(r.top)+L","+std::to_wstring(r.right-r.left)+L","+std::to_wstring(r.bottom-r.top);
        }
        auto command=L"\""+fs::path(engine).wstring()+
            L"\" -nosplash -nointro -gre_live"+place+L" -start server(all/single/alife/new) client(localhost)";
        STARTUPINFOW si{};
        si.cb=sizeof(si);
        PROCESS_INFORMATION pi{};
        const BOOL created=CreateProcessW(fs::path(engine).c_str(),command.data(),nullptr,nullptr,FALSE,CREATE_SUSPENDED,
            nullptr,root.c_str(),&si,&pi);
        const auto failure=GetLastError();
        SetEnvironmentVariableW(L"PATH",path.c_str());
        SetLastError(failure);
        if (!created) return fail("start the engine");
        child=pi.hProcess;
        const bool launched=AssignProcessToJobObject(job,child) && ResumeThread(pi.hThread)!=DWORD(-1);
        CloseHandle(pi.hThread);
        if (!launched) { TerminateProcess(child,ERROR_PROCESS_ABORTED); return fail("attach"); }
        // Leave the memory to the game. The editor takes back what it needs.
        SetProcessWorkingSetSize(GetCurrentProcess(),SIZE_T(-1),SIZE_T(-1));
        stage.process=pi.dwProcessId;
        Msg("GRE Play started: pid=%u level=%s",unsigned(pi.dwProcessId),level?level:"world");
        return true;
    }
    // The game keeps the pointer inside its picture. When the editor is in front, nobody may hold it, even a game that has gone
    static void free() {
        DWORD owner=0;
        GetWindowThreadProcessId(GetForegroundWindow(),&owner);
        if (owner!=GetCurrentProcessId()) return;
        RECT r;
        if (GetClipCursor(&r) && (r.right-r.left<GetSystemMetrics(SM_CXVIRTUALSCREEN) || r.bottom-r.top<GetSystemMetrics(SM_CYVIRTUALSCREEN))) ClipCursor(nullptr);
    }
    void pump() {
        if (child) free();
        if (!child || WaitForSingleObject(child,0)!=WAIT_OBJECT_0) return;
        DWORD code=0;
        GetExitCodeProcess(child,&code);
        stage.fell=code!=0;
        free();
        Msg(code?"! GRE Play stopped: exit=%u. See play/appdata/logs":"GRE Play stopped: exit=%u",unsigned(code));
        cleanup();
    }
    void shutdown() { stop(); cleanup(); }
};
static PlayView game;
// The whole seamless world, when the launcher found it
const char* worldFolder() {
    static const std::string folder=[] {
        string_path path;
        if (!FS.path_exist("$gre_world$")) return std::string();
        FS.update_path(path,"$gre_world$","");
        std::error_code error;
        return std::filesystem::exists(std::filesystem::path(path)/"axr_options.ltx",error)?std::string(path):std::string();
    }();
    return folder.empty()?nullptr:folder.c_str();
}
bool playing() { return game.running(); }
bool startGame(const char* level) { return game.start(level); }
void shutdownGame() { game.shutdown(); }
void stopGame() { game.stop(); }
}
