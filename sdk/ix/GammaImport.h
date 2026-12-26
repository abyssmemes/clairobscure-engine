#pragma once
// Files of Blender in the project. What lies in rawdata\import is imported by itself: when the editor opens the project
// and every time the file is saved. A file dropped on the window is copied there first. A .blend goes through Blender.
#include "GammaBsp.h"
#include "GammaCatalog.h"
#include "GammaGltf.h"
#include "GammaSceneSync.h"
#include "GammaWays.h"

namespace GammaSDK {
class Importer {
    using Path=std::filesystem::path;
    struct Seen { long long time=0; uintmax_t size=0; bool done=false; };
    std::map<Path,Seen> files;
    std::map<Path,long long> finished; // when the file that is already in the game was written
    ULONGLONG next=0;
    bool started=false;
    HANDLE blender=nullptr;
    Path source,made; // what Blender works on
    Seen working;

    static Path cache() { return std::filesystem::current_path()/"cache"/"import"; }
    static bool suits(const Path& p) { return !_wcsicmp(p.extension().c_str(),L".glb") || !_wcsicmp(p.extension().c_str(),L".blend") || !_wcsicmp(p.extension().c_str(),L".bsp"); }
    void remember(const Path& file,long long time) {
        finished[file.filename()]=time;
        std::error_code error;
        std::filesystem::create_directories(cache(),error);
        std::ofstream out(cache()/"done.txt",std::ios::trunc);
        for (auto& [name,when]:finished) out<<when<<' '<<name.u8string().size()<<' '<<reinterpret_cast<const char*>(name.u8string().c_str())<<'\n';
    }
    void recall() {
        std::ifstream in(cache()/"done.txt");
        long long when;
        size_t size;
        while (in>>when>>size) {
            in.get();
            std::string name(size,0);
            in.read(name.data(),size);
            finished[Path(reinterpret_cast<const char8_t*>(name.c_str()))]=when;
        }
    }
    static Path program() {
        std::error_code error;
        Path best;
        for (auto* root:{L"ProgramFiles",L"ProgramW6432"}) if (const wchar_t* base=_wgetenv(root))
            for (std::filesystem::directory_iterator it(Path(base)/"Blender Foundation",error),end;!error && it!=end;it.increment(error))
                if (std::filesystem::exists(it->path()/"blender.exe",error) && it->path().filename()>best.parent_path().filename()) best=it->path()/"blender.exe";
        return best;
    }
    bool ask(const Path& file) {
        const auto exe=program();
        if (exe.empty()) { say(file.filename().string()+": Blender is not installed, save the model as .glb"); return false; }
        std::error_code error;
        std::filesystem::create_directories(cache(),error);
        made=cache()/file.filename().replace_extension(".glb");
        std::filesystem::remove(made,error);
        const auto script=cache()/"export.py";
        std::ofstream(script,std::ios::trunc)<<
            "import bpy, sys\n"
            "want = dict(filepath=sys.argv[-1], export_format='GLB', export_yup=True, export_apply=True, export_extras=True, export_animations=True)\n"
            "known = bpy.ops.export_scene.gltf.get_rna_type().properties.keys()\n"
            "bpy.ops.export_scene.gltf(**{k: v for k, v in want.items() if k in known})\n";
        // Scripts inside of the file do not run
        std::wstring line=L"\""+exe.wstring()+L"\" -b --disable-autoexec \""+file.wstring()+L"\" --python \""+script.wstring()+L"\" -- \""+made.wstring()+L"\"";
        STARTUPINFOW start{sizeof(start)};
        PROCESS_INFORMATION process{};
        if (!CreateProcessW(exe.c_str(),line.data(),nullptr,nullptr,FALSE,CREATE_NO_WINDOW|BELOW_NORMAL_PRIORITY_CLASS,nullptr,nullptr,&start,&process)) {
            say("Blender did not start");
            return false;
        }
        CloseHandle(process.hThread);
        blender=process.hProcess;
        source=file;
        say(file.filename().string()+": Blender prepares the model");
        return true;
    }
    static void say(const std::string& text) { Catalog::get().say(text); }
    void take(const Path& file,const Path& from,long long time) {
        std::string error;
        const auto ref=Gltf::import(file,error);
        remember(from,time);
        if (ref.empty()) { say(from.filename().string()+": "+error); return; }
        Lib.ReloadObject(ref.c_str());
        xr_vector<xr_string> names;
        for (auto& p:std::filesystem::directory_iterator(folder("$game_textures$")/"imported")) {
            const auto name="imported\\"+p.path().stem().string();
            if (p.path().extension()==".dds" && name.rfind(ref+"_",0)==0) names.push_back(name.c_str());
        }
        EDevice->Resources->ED_UpdateTextures(&names);
        sceneSync.again(ref);
        Catalog::get().show(ref);
        UI->RedrawScene();
    }
    static Path folder(const char* alias) { string_path p; FS.update_path(p,alias,""); return p; }
public:
    static Importer& get() { static Importer one; return one; }
    bool drop(const Path& file) {
        if (!suits(file)) return false;
        std::error_code error;
        std::filesystem::create_directories(Gltf::sources(),error);
        const auto to=Gltf::sources()/file.filename();
        if (!std::filesystem::equivalent(file,to,error)) {
            error.clear();
            std::filesystem::copy_file(file,to,std::filesystem::copy_options::overwrite_existing,error);
        }
        if (error) { say(file.filename().string()+" could not be copied into the project"); return true; }
        finished.erase(file.filename());
        files.erase(to);
        next=0;
        return true;
    }
    // Puts an imported map with the starts of its teams on the scene
    static bool place(const std::string& name,nlohmann::json& reply,std::string& error) {
        std::error_code bad;
        for (std::filesystem::directory_iterator it(Gltf::sources(),bad),end;!bad && it!=end;it.increment(bad))
            if (it->path().stem().string()==name && !_wcsicmp(it->path().extension().c_str(),L".bsp")) return Ways::place(Gltf::called(it->path()),Bsp::beside(it->path(),".places.json"),reply,error);
        error="There is no such map among the imported ones";
        return false;
    }
    bool busy() const { return blender!=nullptr; }
    void tick() {
        if (blender) {
            if (WaitForSingleObject(blender,0)==WAIT_TIMEOUT) return;
            CloseHandle(blender);
            blender=nullptr;
            std::error_code error;
            if (std::filesystem::exists(made,error)) take(made,source,working.time);
            else { remember(source,working.time); say(source.filename().string()+": Blender could not read it"); }
            return;
        }
        if (GetTickCount64()<next) return;
        next=GetTickCount64()+700;
        if (!started) { started=true; recall(); }
        std::error_code error;
        for (std::filesystem::directory_iterator it(Gltf::sources(),error),end;!error && it!=end;it.increment(error)) {
            if (!suits(it->path())) continue;
            std::error_code bad;
            Seen now{it->last_write_time(bad).time_since_epoch().count(),it->file_size(bad)};
            const bool map=!_wcsicmp(it->path().extension().c_str(),L".bsp");
            if (const auto words=Bsp::beside(it->path(),".pictures.json");map && !bad && std::filesystem::exists(words,error)) now.time=std::max<long long>(now.time,std::filesystem::last_write_time(words,error).time_since_epoch().count());
            if (bad) continue;
            auto& was=files[it->path()];
            const bool quiet=was.time==now.time && was.size==now.size; // nobody writes it any more
            if (!quiet) { was=now; continue; }
            if (was.done) continue;
            const auto known=finished.find(it->path().filename());
            if (known!=finished.end() && known->second==now.time) { was.done=true; continue; }
            was.done=true;
            if (!_wcsicmp(it->path().extension().c_str(),L".glb")) take(it->path(),it->path(),now.time);
            else if (map) {
                std::filesystem::create_directories(cache(),error);
                const auto to=cache()/it->path().filename().replace_extension(".glb");
                const auto why=Bsp::convert(it->path(),to);
                if (const auto words=Bsp::beside(it->path(),".pictures.json");std::filesystem::exists(words,error)) now.time=std::max<long long>(now.time,std::filesystem::last_write_time(words,error).time_since_epoch().count());
                was=now; was.done=true;
                if (why.empty()) take(to,it->path(),now.time); else { remember(it->path(),now.time); say(it->path().filename().string()+": "+why); }
            } else { working=now; if (!ask(it->path())) remember(it->path(),now.time); }
            return; // one in a step
        }
    }
};
}
