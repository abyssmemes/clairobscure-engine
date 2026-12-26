// Native worker for IX projects compiled with X-Ray Forge. Called with the
// project as cwd. AXR, IX and the archive reader never share engine globals.
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <bcrypt.h>
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <map>
#include <io.h>
#include <cstdio>
#include <set>
#include <string>
#include <vector>
#include <nlohmann/json.hpp>
#include "GammaDatabase.h"
#include "GammaObjectId.h"
#include "GammaXRayLevel.h"
#include "GammaPaths.h"
#include <cmath>
#pragma comment(lib,"bcrypt.lib")

namespace {
namespace fs=std::filesystem;
using Bytes=std::vector<unsigned char>;
using Json=nlohmann::json;
using namespace GammaCore;
void require(bool ok,const std::string& what) {
    if (!ok) throw std::runtime_error(what);
}
std::string digest(const Bytes& bytes) {
    unsigned char sum[32];
    require(BCryptHash(BCRYPT_SHA256_ALG_HANDLE,nullptr,0,const_cast<PUCHAR>(bytes.data()),
        ULONG(bytes.size()),sum,sizeof(sum))==0,"SHA-256");
    const char digits[]="0123456789abcdef";
    std::string hex;
    for (auto b:sum) {hex+=digits[b>>4];hex+=digits[b&15];}
    return hex;
}
Bytes load(const fs::path& path,size_t limit=128u<<20) {
    auto n=fs::file_size(path);
    require(n && n<=limit,path.string());
    Bytes bytes(size_t(n),0);
    std::ifstream stream(path,std::ios::binary);
    require(bool(stream.read((char*)bytes.data(),bytes.size())),path.string());
    return bytes;
}
void store(const fs::path& file,const Bytes& bytes) {
    fs::create_directories(file.parent_path());
    require(!fs::exists(file),file.string());
    std::ofstream out(file,std::ios::binary);
    out.write((const char*)bytes.data(),bytes.size());
    out.close();
    require(bool(out),file.string());
}
// Mods replace images and leave the old .thm beside them. The compiler checks
// that both agree, so the copied description takes the size of the image.
void resizeThm(Bytes& thm,const Bytes& dds) {
    auto word=[](const Bytes& from,size_t at) {uint32_t v;memcpy(&v,&from[at],4);return v;};
    if (dds.size()<128 || memcmp(dds.data(),"DDS ",4)) return;
    const uint32_t size[]={word(dds,16),word(dds,12)};
    for (size_t at=0;at+8<=thm.size();) {
        const auto id=word(thm,at),length=word(thm,at+4);
        at+=8;
        if (length>thm.size()-at) return;
        if (id==0x0812 && length>=32) memcpy(&thm[at+24],size,8);
        at+=length;
    }
}
void forge(const fs::path& exe,std::vector<fs::path> args,bool findings=false,const char* group="level") {
    std::wstring line;
    args.insert(args.begin(),{exe,group});
    // Written by the editor before a build: the sections of the project with their classes
    if (const auto sections=fs::absolute("cache/sections.txt");fs::exists(sections)) SetEnvironmentVariableW(L"XRF_SECTIONS",sections.c_str());
    for (const auto& arg:args) {
        const auto& value=arg.native();
        require(!value.empty() && value.find(L'"')==std::wstring::npos && value.back()!=L'\\',"XRF argument");
        if (!line.empty()) line+=L' ';
        line+=L'"'+value+L'"';
    }
    STARTUPINFOW si{};
    si.cb=sizeof(si);
    si.dwFlags=STARTF_USESTDHANDLES;
    si.hStdOutput=GetStdHandle(STD_OUTPUT_HANDLE);
    si.hStdError=GetStdHandle(STD_ERROR_HANDLE);
    si.hStdInput=GetStdHandle(STD_INPUT_HANDLE);
    PROCESS_INFORMATION pi{};
    require(CreateProcessW(exe.c_str(),line.data(),nullptr,nullptr,TRUE,CREATE_NO_WINDOW,
        nullptr,nullptr,&si,&pi)!=FALSE,"Start X-Ray Forge");
    CloseHandle(pi.hThread);
    DWORD rc=1;
    WaitForSingleObject(pi.hProcess,INFINITE);
    GetExitCodeProcess(pi.hProcess,&rc);
    CloseHandle(pi.hProcess);
    // 3 is a completed check with findings.
    require(!rc || (findings && rc==3),"X-Ray Forge failed: "+std::to_string(rc));
}
struct Work {
    fs::path dir;
    Work() {
        auto base=fs::current_path()/"temp";
        fs::create_directories(base);
        require(fs::equivalent(fs::canonical(base).parent_path(),fs::current_path()),"External scratch path");
        dir=base/("cook-"+std::to_string(GetCurrentProcessId()));
        require(fs::create_directory(dir),"Build transaction already exists");
    }
    Work(const Work&)=delete;
    ~Work() {
        std::error_code ec;
        if (!fs::exists(dir/"previous",ec)) fs::remove_all(dir,ec);
        if (ec) std::cerr<<"Cleanup: "<<ec.message()<<'\n';
    }
};
class Cook {
    const fs::path exe,root=fs::current_path(),src=root/"source"/"gamedata",game=root/"gamedata";
    const std::string level;
    const fs::path scene=root/"rawdata"/"levels"/(level+".level"),output=game/"levels"/level;
    const fs::path archives;
    std::unique_ptr<Database,decltype(&close_database)> db{nullptr,close_database};
    Bytes read(const std::string& key) {
        if (!db) db.reset(open_database(archives.c_str()));
        require(bool(db),"Archive mount");
        const auto n=file_size(db.get(),key.c_str());
        require(n && n<=512u<<20,"Archive entry: "+key);
        Bytes bytes(n);
        require(read_file(db.get(),key.c_str(),bytes.data(),n),"Archive CRC: "+key);
        return bytes;
    }
    static std::set<std::string> textures(const fs::path& file) {
        std::ifstream stream(file,std::ios::binary);
        const auto size=fs::file_size(file);
        unsigned header[2];
        while (stream.read((char*)header,8)) {
            auto n=header[1];
            require(uint64_t(stream.tellg())+n<=size,"Truncated build.prj");
            if (header[0]!=7) {stream.seekg(n,std::ios::cur);continue;}
            require(n && n%144==0 && n<=144*65536,"Texture table");
            std::set<std::string> keys;
            for (;n;n-=144) {
                char row[144];
                require(bool(stream.read(row,144)) && row[0] && memchr(row,0,128),"Texture record");
                std::string key(row);
                for (auto& c:key) {
                    if (c=='\\') c='/';
                    else if (c>='A' && c<='Z') c+='a'-'A';
                }
                require(key.find_first_of(":*?\"<>|")==std::string::npos && key[0]!='/' &&
                    key.find("//")==std::string::npos && key.back()!='/',"Texture path");
                for (auto& part:fs::path(key)) require(part!=".." && part!=".","Texture component");
                if (key!="level_lods") keys.insert(key);
            }
            return keys;
        }
        throw std::runtime_error("Missing EB_Textures");
    }
    void inputs(const fs::path& out,const fs::path& deps,bool verify) {
        unsigned resolved=0;
        auto keys=textures(out/"build.prj");
        for (const auto& key:keys) for (auto suffix:{".dds",".thm"}) {
            const auto name=key+suffix;
            const auto file="textures/"+name;
            if (fs::is_regular_file(game/file) || fs::is_regular_file(src/file)) continue;
            if (!db) db.reset(open_database(archives.c_str()));
            require(bool(db),"Archive mount");
            const auto local="levels/"+level+"/"+name;
            const auto from=file_size(db.get(),local.c_str())?local:file;
            if (!file_size(db.get(),from.c_str()) && !strcmp(suffix,".dds")) continue;
            auto data=read(from);
            if (!strcmp(suffix,".thm")) {
                const auto image="textures/"+key+".dds";
                for (const auto& root:{game,src,deps}) if (fs::is_regular_file(root/image)) {
                    resizeThm(data,load(root/image));
                    break;
                }
            }
            if (!verify) store(deps/file,data);
            ++resolved;
        }
        std::cout<<"GRE textures: "<<keys.size()<<" names, "<<resolved<<" from archives"<<std::endl;
        const auto report=fs::path(scene.wstring()+L".xrf.json");
        if (fs::exists(out/"build.details") || !fs::exists(report)) return;
        Json doc=Json::parse(std::ifstream(report));
        require(doc.at("level")==level,"Wrong decompilation report");
        std::map<std::string,std::string> hashes;
        for (const auto& item:doc.at("sources")) hashes.emplace(item.at("file").get<std::string>(),item.at("sha256").get<std::string>());
        if (!hashes.count("level.details")) return;
        for (std::string leaf:{"level.details","build_details.dds"}) {
            auto data=read("levels/"+level+"/"+leaf);
            require(digest(data)==hashes.at(leaf),"Ground cover provenance: "+leaf);
            if (verify || fs::exists(out/leaf)) require(load(out/leaf)==data,"Ground cover mismatch: "+leaf);
            else store(out/leaf,data);
        }
        std::cout<<"GRE verified read-only ground cover"<<std::endl;
    }
    // Changes in the editor or an external tool during a long AI/light pass
    // invalidate the candidate. Include the previous output to catch other
    // builds and avoid replacing a concurrently published level.
    auto revision() const {
        std::map<fs::path,std::pair<fs::file_time_type,uintmax_t>> files;
        auto remember=[&](const fs::path& path) {
            files.emplace(path,std::make_pair(fs::last_write_time(path),fs::file_size(path)));
        };
        remember(root/"project.gamma.json");
        for (const auto& dir:{root/"rawdata",game,src}) {
            if (!fs::exists(dir)) continue;
            for (const auto& entry:fs::recursive_directory_iterator(dir)) {
                require(!(GetFileAttributesW(entry.path().c_str())&FILE_ATTRIBUTE_REPARSE_POINT),
                    "Linked project entry");
                if (entry.is_regular_file()) remember(entry.path());
            }
        }
        return files;
    }
    static void validateOutput(const fs::path& dir) {
        static const std::set<std::string> generated={
            "build_details.dds","build.aimap","build.cform","build.lights","build.prj","build.details",
            "level","level_lods_nm.dds","level_lods.dds","level.ai","level.cform","level.details",
            "level.env_mod","level.fog_vol","level.game","level.geom","level.geomx","level.hom","level.ltx",
            "level.ps_static","level.snd_static","level.spawn","level.wallmarks","level.som"};
        require(fs::canonical(dir)==dir,"Unexpected output location");
        for (const auto& item:fs::recursive_directory_iterator(dir)) {
            const auto& path=item.path();
            require(!(GetFileAttributesW(path.c_str())&FILE_ATTRIBUTE_REPARSE_POINT),"Linked build entry");
            auto name=path.filename().string();
            if (item.is_directory() && path==dir/"terrain") continue;
            if (item.is_regular_file() && path.parent_path()==dir && generated.count(name)) continue;
            if (item.is_regular_file() && path.extension()==".dds" &&
                ((path.parent_path()==dir && name.rfind("lmap#",0)==0) ||
                 (path.parent_path()==dir/"terrain" && name.rfind("terrain_",0)==0))) continue;
            throw std::runtime_error("Unmanaged file in output: "+path.string());
        }
    }
    void importRegion(bool inspect) {
        // Nothing outside this transaction is created until decompilation
        // finishes. Only initialize a new project, never merge existing files.
        if (!inspect) for (const auto& file:{"project.gamma.json","rawdata","gamedata","source"})
            require(!fs::exists(root/file),"A fresh project is required");
        Work stage;
        const auto data=stage.dir/"input"/"gamedata";
        const auto project=stage.dir/"project";
        const auto relative="levels/"+level+"/";
        auto take=[&](const std::string& key,bool required=false) {
            if (required || file_size(db.get(),key.c_str())) store(data/key,read(key));
        };
        for (auto key:{"gamemtl.xr","shaders_xrlc.xr","spawns/all.spawn"}) take(key,true);
        for (auto key:{"shaders.xr","game.graph","configs/game_levels.ltx","configs/game_maps_single.ltx"}) take(key);
        for (auto name:{"level","level.geom","level.cform","level.ai"}) take(relative+name,true);
        for (auto name:{"build.lights","level.geomx","level.ltx","level.game","level.spawn","level.details",
            "level.env_mod","level.fog_vol","level.hom","level.som","level.ps_static","level.snd_env",
            "level.snd_static","level.wallmarks","level_lods.dds","level_lods_nm.dds","build_details.dds",
            "level.graph","level.gct"}) take(relative+name);
        const auto dest=project/"rawdata"/"levels"/(level+".level");
        fs::create_directories(dest.parent_path());
        // Shipped levels have small defects of their own. They only go to the log.
        forge(exe,{"verify",data/relative},true);
        forge(exe,{"decompile",data/relative,"--spawn","all","--dest",dest,"--textures",
            project/"gamedata"/"textures","--jobs","50%"});
        const auto objects=project/"rawdata"/"objects";
        for (const auto& file:fs::recursive_directory_iterator(objects)) {
            if (file.path().extension()!=".object") continue;
            auto ref=file.path().lexically_relative(objects).replace_extension().generic_string();
            std::replace(ref.begin(),ref.end(),'/','_');
            auto strip="lod\\lod_"+ref;
            if (!fs::exists(project/"gamedata"/"textures"/(strip+".dds"))) strip.clear();
            else require(fs::exists(project/"gamedata"/"textures"/(strip+"_nm.dds")),"Missing LOD normals");
            require(GammaObjectId::stampImport(file.path(),strip),"Cannot assign model identity: "+file.path().string());
        }
        // Keep the import report useful after staging is released. Source
        // names remain archive keys and retain XRF's original SHA-256.
        const fs::path report(dest.wstring()+L".xrf.json");
        Json doc=Json::parse(std::ifstream(report));
        require(doc.at("level")==level,"Imported level name");
        const auto normalize=[&](auto&& visit,Json& node)->void {
            if (node.is_object() && node.contains("file") && node["file"].is_string()) {
                const auto path=fs::u8path(node["file"].get<std::string>());
                if (path.is_absolute()) {
                    const auto key=path.lexically_relative(data).generic_u8string();
                    require(!key.empty() && key.find("../")==std::string::npos,"Unmapped archive path");
                    node["file"]=key;
                }
            }
            if (node.is_object() || node.is_array()) for (auto& child:node) visit(visit,child);
        };
        normalize(normalize,doc);
        std::ofstream metadata(report,std::ios::binary|std::ios::trunc);
        metadata<<doc.dump(2)<<'\n';
        metadata.close();
        require(bool(metadata),"Import report");
        const auto source=project/"source"/"gamedata";
        fs::create_directories(source);
        // Retail CoP stores this texture under the level, outside the shared
        // texture alias used by IX when it resolves a surface in a .object.
        for (auto suffix:{".dds",".thm"}) {
            const auto terrain="terrain/terrain_"+level+suffix;
            if (file_size(db.get(),(relative+terrain).c_str()))
                store(source/"textures"/terrain,read(relative+terrain));
        }
        for (auto leaf:{"gamemtl.xr","shaders_xrlc.xr","shaders.xr"})
            if (fs::exists(data/leaf)) fs::rename(data/leaf,source/leaf);
        const auto compiled=project/"gamedata"/relative;
        fs::create_directories(compiled);
        fs::rename(data/relative/"level.ai",compiled/"level.ai");
        for (const auto& path:{dest,fs::path(dest.wstring()+L".xrf.json"),
            project/"rawdata"/relative/"scene_object.part",compiled/"level.ai"})
            require(fs::is_regular_file(path) && fs::file_size(path)>0,"Missing imported file: "+path.string());
        require(fs::is_directory(project/"rawdata"/"objects"),"No object library");
        std::cout<<"GRE imported "<<level<<std::endl;
        if (inspect) return;
        const std::string dirs[]={"source","gamedata","rawdata"};
        unsigned count=0;
        try {
            for (const auto& dir:dirs) {
                fs::rename(project/dir,root/dir);
                ++count;
            }
        } catch (...) {
            while (count) {
                const auto& dir=dirs[--count];
                fs::rename(root/dir,project/dir);
            }
            throw;
        }
    }
    // What the walls, the grass and the NPC grid are made of. A build whose digest is the same takes them ready
    struct Stamp { std::string walls,grid; };
    Stamp stamp(const fs::path& out,const fs::path& deps,bool light) {
        std::string all=light?"light":"plain";
        auto file=[&](const fs::path& p) { all+="|"+(fs::exists(p)?digest(load(p)):std::string("-")); };
        std::error_code ec;
        all+="|"+std::to_string(fs::file_size(exe,ec))+"|"+std::to_string(fs::last_write_time(exe,ec).time_since_epoch().count());
        for (auto leaf:{"build.prj","build.details"}) file(out/leaf);
        for (auto leaf:{"gamemtl.xr","shaders_xrlc.xr"}) file(deps/leaf);
        // Pictures decide where a leaf has a hole and how a wall gives its colour to the light
        for (auto& key:textures(out/"build.prj")) for (auto suffix:{".dds",".thm"}) for (const auto& root:{game,src}) {
            const auto p=root/"textures"/(key+suffix);
            const auto n=fs::file_size(p,ec);
            if (!ec) all+="|"+key+suffix+std::to_string(n)+"."+std::to_string(fs::last_write_time(p,ec).time_since_epoch().count());
        }
        Stamp s;
        s.walls=digest(Bytes(all.begin(),all.end()));
        all=s.walls;
        file(out/"build.aimap");
        // Of the old grid only the name of the graph counts, the rest is made from the map anew
        const auto grid=load(out/"level.ai");
        for (size_t i=0;i<grid.size() && i<56;++i) if (i<8 || i>=40) all+=std::to_string(grid[i])+".";
        s.grid=digest(Bytes(all.begin(),all.end()));
        return s;
    }
    fs::path notes() const { return root/"cache"/"cook"/(level+".json"); }
    static Json traits(const fs::path& p) { return {fs::file_size(p),fs::last_write_time(p).time_since_epoch().count()}; }
    // The editor writes the walking map in its own way, ai_map_ixray.part, where links take four bytes instead of three.
    // X-Ray Forge reads only ai_map.part, so a newer map is written over there as well.
    void walkingMap() {
        const auto parts=root/"rawdata"/"levels"/level,own=parts/"ai_map_ixray.part",plain=parts/"ai_map.part";
        if (!fs::exists(own) || (fs::exists(plain) && fs::last_write_time(plain)>=fs::last_write_time(own))) return;
        const auto from=load(own,512u<<20);
        auto word=[&](size_t at) { require(at+4<=from.size(),"Walking map of the editor"); uint32_t v; memcpy(&v,&from[at],4); return v; };
        Bytes out;
        auto put=[&](uint32_t v,int n=4) { for (int i=0;i<n;++i) out.push_back((unsigned char)(v>>i*8)); };
        auto copy=[&](size_t at,size_t n) { require(at+n<=from.size(),"Walking map of the editor"); out.insert(out.end(),from.begin()+at,from.begin()+at+n); };
        auto size=[&](size_t at) { const auto n=uint32_t(out.size()-at); memcpy(&out[at-4],&n,4); };
        for (size_t at=0;at+8<=from.size();) {
            const auto id=word(at),n=word(at+4);
            put(id); put(n);
            at+=8;
            if (id!=0x7000+0x1000+13) { copy(at,n); at+=n; continue; }
            const size_t data=out.size();
            for (size_t end=at+n;at+8<=end;) {
                const auto kind=word(at),bytes=word(at+4);
                at+=8;
                if (kind==0x10) { at+=bytes; continue; } // materials that the map was not spread over
                put(kind==0x11?6:kind); put(bytes);
                if (kind!=0x11) { copy(at,bytes); at+=bytes; continue; }
                const size_t nodes=out.size();
                const auto count=word(at);
                require(bytes==4+size_t(count)*25,"Nodes of the walking map");
                put(count);
                for (size_t i=0,p=at+4;i<count;++i,p+=25) { for (int k=0;k<4;++k) put(std::min(word(p+k*4),0xffffffu),3); copy(p+16,9); }
                size(nodes);
                at+=bytes;
            }
            size(data);
        }
        const auto fresh=fs::path(plain.wstring()+L".new");
        std::error_code ec;
        fs::remove(fresh,ec);
        store(fresh,out);
        fs::rename(fresh,plain);
        std::cout<<"GRE walking map: taken from the editor"<<std::endl;
    }
    // The game graph over the new map and the place where the player begins
    void paths(const fs::path& dir) {
        std::string section="level01";
        if (std::ifstream in(game/"configs"/"game_levels.ltx");in) {
            std::string line,now;
            while (std::getline(in,line)) {
                while (!line.empty() && (line.back()=='\r' || line.back()==' ')) line.pop_back();
                if (line.size()>2 && line[0]=='[') now=line.substr(1,line.find(']')-1);
                else if (line.rfind("name",0)==0 && line.size()>level.size() && line.compare(line.size()-level.size(),level.size(),level)==0 && line[line.size()-level.size()-1]==' ') section=now;
            }
        }
        float begin[4]={0,0,0,0};
        std::ifstream(root/"cache"/"start.txt")>>begin[0]>>begin[1]>>begin[2]>>begin[3];
        fs::create_directories(dir);
        const auto told=writePaths(load(output/"level.ai"),dir,level,section,begin);
        forge(exe,{"pack",dir,"--dest",game/"spawns"/"all.spawn","-f"},false,"spawn");
        forge(exe,{"verify",game/"spawns"/"all.spawn"},false,"spawn");
        std::cout<<"GRE paths: "<<told<<std::endl;
    }
public:
    Cook(const fs::path& tool,const fs::path& data,const std::string& id):exe(tool),level(id),archives(data) {
        require(!level.empty() && level.size()<=63 && level.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789_-")==std::string::npos,"Region");
        require(fs::exists(exe),"X-Ray Forge");
    }
    // Compare cross sections through a moved obstacle, using the same
    // CFORM index as collision queries. Inputs use native X-Ray coordinates.
    void probe(float x,float y,float z,float shift,bool sourceOnly) {
        require(std::isfinite(x) && std::isfinite(y) && std::isfinite(z) &&
            std::abs(shift)>=2 && std::abs(shift)<=1000,"Invalid probe segment");
        auto original=read("levels/"+level+"/level.cform");
        using Handle=std::unique_ptr<Level,decltype(&close_level)>;
        Handle before(open_memory(original.data(),original.size()),close_level);
        Handle after(sourceOnly?nullptr:open_level((output/"level.cform").c_str()),close_level);
        require(before && (sourceOnly || after),"Missing or invalid collision mesh");
        auto ray=[&](Level* mesh,float center,float height) {
            const float a[]={center-0.94f,y+height,-z},b[]={center+0.94f,y+height,-z};
            LevelContact contact;
            trace_level(mesh,a,b,contact);
            return contact;
        };
        unsigned matched=0,clear=0;
        for (float h:{0.55f,0.85f,1.15f,1.45f,1.75f,2.05f}) {
            auto old=ray(before.get(),x,h);
            if (old.face==UINT32_MAX || ray(before.get(),x+shift,h).face!=UINT32_MAX) continue;
            ++clear;
            if (!after) continue;
            auto moved=ray(after.get(),x+shift,h);
            if (ray(after.get(),x,h).face==UINT32_MAX && moved.face!=UINT32_MAX &&
                std::abs(old.fraction-moved.fraction)<0.035f) ++matched;
        }
        std::cout<<"GRE CFORM probe: original="<<clear<<" relocated="<<matched<<std::endl;
        require(clear>=3 && (sourceOnly || clear==matched),"Obstacle relocation mismatch");
    }
    void run(const std::string& mode) {
        if (mode=="import" || mode=="check-import") {
            importRegion(mode=="check-import");
            return;
        }
        auto project=Json::parse(std::ifstream("project.gamma.json"));
        auto& list=project.at("regions");
        require(project.at("version")==2 && std::count(list.begin(),list.end(),level)==1,"Project region");
        require(fs::exists(scene),"Missing level");
        require(fs::canonical(output)==fs::canonical(root)/"gamedata"/"levels"/level,"Linked output");
        if (mode=="verify") {
            inputs(output,{},true);
            forge(exe,{"verify",output});
            return;
        }
        // "graph" is a build after the navigation map was drawn anew: the game graph
        // and the spawn have to be made for it afterwards.
        // "ways" makes them too, for a game of its own with one location.
        const bool ways=mode=="ways",graph=ways || mode=="graph";
        if (ways) require(project.value("own",false) && list.size()==1,"Paths and the start are made for a game of its own with one location");
        require(graph || mode=="build" || mode=="light" || mode=="check-build","Cook mode");
        validateOutput(output);
        walkingMap();
        const auto inputsBefore=revision();
        Work stage;
        const fs::path deps=stage.dir/"gamedata",out=deps/"levels"/level;
        fs::create_directories(out);
        for (auto leaf:{"gamemtl.xr","shaders_xrlc.xr"}) {
            const auto file=fs::exists(game/leaf)?game/leaf:src/leaf;
            if (fs::exists(file)) fs::create_hard_link(file,deps/leaf);
            else store(deps/leaf,read(leaf));
        }
        forge(exe,{"build",scene,"--dest",out,"--textures",game/"textures","--game-materials",deps/"gamemtl.xr"});
        inputs(out,deps,false);
        // XRF keeps the graph GUID only when node order and links still match.
        decltype(load(output/"level.ai")) original;
        if (!graph) {
            original=load(output/"level.ai");
            require(original.size()>=56 && original[0]==10,"Invalid AI map");
            store(out/"level.ai",original);
        }
        const auto now=graph?Stamp():stamp(out,deps,mode=="light");
        Json made=Json::object();
        bool walls=false,grid=false;
        if (!graph) {
            std::ifstream in(notes());
            const auto was=in?Json::parse(in,nullptr,false):Json();
            if (was.is_object() && was.contains("files") && was["files"].is_object() && !was["files"].empty()) {
                made=was["files"];
                walls=was.value("walls","")==now.walls;
                // The output must be the one that this stamp was written for
                for (auto it=made.begin();walls && it!=made.end();++it) walls=fs::is_regular_file(output/fs::u8path(it.key())) && traits(output/fs::u8path(it.key()))==it.value();
                grid=walls && was.value("grid","")==now.grid && was.value("ai",Json())==traits(output/"level.ai");
            }
        }
        std::string steps;
        std::set<std::string> before;
        if (walls) for (auto it=made.begin();it!=made.end();++it) fs::copy_file(output/fs::u8path(it.key()),out/fs::u8path(it.key()),fs::copy_options::overwrite_existing);
        else {
            for (auto& one:fs::directory_iterator(out)) before.insert(one.path().filename().u8string());
            steps="geometry";
            if (mode=="light") steps+=",light";
            if (fs::exists(out/"build.details")) steps+=",details";
        }
        if (!grid) steps+=steps.empty()?"ai":",ai";
        std::cout<<"GRE build: "<<(steps.empty()?"walls and the NPC grid are ready":walls?"walls are ready":"everything")<<std::endl;
        if (!steps.empty()) forge(exe,{"compile",out,"--steps",steps,"--gamedata",deps,"--textures",game/"textures",
            "--textures",src/"textures","--jobs","50%","--force"});
        std::vector<std::string> products;
        if (walls) for (auto it=made.begin();it!=made.end();++it) products.push_back(it.key());
        else for (auto& one:fs::directory_iterator(out)) if (one.is_regular_file() && !before.count(one.path().filename().u8string())) products.push_back(one.path().filename().u8string());
        forge(exe,{"verify",out});
        auto result=load(out/"level.ai");
        require(result.size()>=56 && (graph || (std::equal(original.begin(),original.begin()+8,result.begin()) &&
            std::equal(original.begin()+40,original.begin()+56,result.begin()+40))),
            "AI graph changed. Rebuild the graph and spawn before publishing");
        // Grass the editor cannot hold yet lies beside the scene as the game reads it.
        const auto parts=root/"rawdata"/"levels"/level;
        if (fs::exists(parts/"level.details") && !fs::exists(out/"build.details"))
            for (auto leaf:{"level.details","build_details.dds"}) fs::copy_file(parts/leaf,out/leaf,fs::copy_options::overwrite_existing);
        validateOutput(out);
        require(inputsBefore==revision(),"Project changed during compilation");
        if (mode=="check-build") {
            std::cout<<"GRE validated candidate "<<level<<std::endl;
            return;
        }
        validateOutput(output);
        const auto prior=stage.dir/"previous";
        fs::rename(output,prior);
        try { fs::rename(out,output); }
        catch (...) { fs::rename(prior,output); throw; }
        fs::remove_all(prior);
        if (!graph) {
            Json keep={{"walls",now.walls},{"grid",now.grid},{"files",Json::object()},{"ai",traits(output/"level.ai")}};
            for (auto& name:products) keep["files"][name]=traits(output/fs::u8path(name));
            fs::create_directories(notes().parent_path());
            std::ofstream(notes(),std::ios::binary|std::ios::trunc)<<keep.dump(1);
        }
        if (ways) paths(stage.dir/"spawn");
        std::cout<<"GRE published "<<level<<std::endl;
    }
};
}
int wmain(int argc,wchar_t** argv) {
    if (argc!=5 && argc!=6 && argc!=9) return 2;
    if (argc==6) {
        if (wcscmp(argv[5],L"--editor")) return 2;
        FILE* log=nullptr;
        if (freopen_s(&log,"logs/gre-cook.log","w",stdout) || !log) return 3;
        auto out=(HANDLE)_get_osfhandle(_fileno(log));
        if (!SetHandleInformation(out,HANDLE_FLAG_INHERIT,HANDLE_FLAG_INHERIT)) return 3;
        SetStdHandle(STD_OUTPUT_HANDLE,out);
        SetStdHandle(STD_ERROR_HANDLE,out);
        std::cerr.rdbuf(std::cout.rdbuf());
    }
    try {
        Cook build(argv[3],argv[4],fs::path(argv[2]).string());
        if (argc==9) {
            const bool sourceOnly=!wcscmp(argv[1],L"probe-source");
            if (!sourceOnly && wcscmp(argv[1],L"probe")) return 2;
            float args[4];
            for (int i=0;i<4;++i) {
                wchar_t* end=nullptr;
                args[i]=std::wcstof(argv[i+5],&end);
                if (end==argv[i+5] || *end) return 2;
            }
            build.probe(args[0],args[1],args[2],args[3],sourceOnly);
        } else build.run(fs::path(argv[1]).string());
        return 0;
    } catch (const std::exception& e) {
        std::cerr<<"GRE cook: "<<e.what()<<std::endl;
        return 1;
    }
}
