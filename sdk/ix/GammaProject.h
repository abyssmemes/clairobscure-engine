#pragma once
#include <filesystem>
#include <fstream>
#include <set>

namespace GammaSDK {
// Extend the metadata of ProjectCatalog. X-Ray owns each .level and its parts.
// The SDK installation and archive locations live only in the local VFS.
class Project {
    using Json=nlohmann::json;
    std::string id, name, start;
    std::vector<std::string> regions;
    std::string requested;
    bool wide=false,alone=false; // the project stands on the whole seamless world and changes its scripts, settings and things
    static bool identifier(const std::string& s) {
        return !s.empty() && s.size()<=63 &&
            s.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789_-")==std::string::npos;
    }
    static bool mounted(const char* key,const char* relative) {
        string_path path;
        FS.update_path(path,key,"");
        std::error_code ec;
        return std::filesystem::equivalent(path,relative,ec) && !ec;
    }
public:
    static Project& get() {
        static Project project;
        return project;
    }
    bool read() {
        std::ifstream file("project.gamma.json",std::ios::binary|std::ios::ate);
        if (!file || file.tellg()<=0 || file.tellg()>1024*1024) return false;
        file.seekg(0);
        Json doc=Json::parse(file,nullptr,false);
        file.close();
        addScene(doc);
        if (!resolve(doc)) return false;
        if (strstr(Core.Params,"-gamma-verify-tabs")) {
            Project check;
            Json invalid=doc;
            invalid["regions"].push_back(start);
            if (check.resolve(invalid)) return false;
            invalid=doc;
            invalid["start"]="../"+start;
            if (check.resolve(invalid)) return false;
            invalid=doc;
            invalid["libraries"]["game"]="../gamedata";
            if (check.resolve(invalid)) return false;
            invalid=doc;
            invalid["version"]=1;
            if (check.resolve(invalid)) return false;
            Msg("GRE project: rejected duplicate region, invalid start, foreign library and legacy schema");
        }
        return true;
    }
private:
    // A project of the big world opens as a scene as well. It is made at the first opening, empty
    static void addScene(Json& doc) {
        if (!doc.is_object() || !doc.contains("world") || !doc["world"].is_boolean() || !doc["world"].get<bool>() || !doc.contains("regions") || !doc["regions"].is_array() || !doc["regions"].empty()) return;
        namespace fs=std::filesystem;
        std::error_code ec;
        const auto scene=fs::path("rawdata/levels/world.level");
        fs::create_directories(scene.parent_path()/"world",ec);
        if (!fs::exists(scene,ec)) {
            std::ofstream out(scene,std::ios::binary);
            out<<"[build_params]\r\n light_jitter_samples = 9\r\n light_pixel_per_meter = 10.000000\r\n light_quality = 1\r\n light_quality_reserved = 0\r\n light_rms = 4\r\n light_rms_zero = 4\r\n reserved_0 = 0.000000\r\n reserved_1 = 0.000000\r\n reserved_2 = 0.000000\r\n reserved_3 = 0.000000\r\n reserved_4 = 0.000000\r\n reserved_5 = 0.000000\r\n smooth_angle = 75.000000\r\n weld_distance = 0.000000\r\n\r\n"
                "[camera]\r\n hpb = 0.000000, -0.350000, 0.000000\r\n pos = -170.000000, 30.000000, -130.000000\r\n\r\n[guid]\r\n guid_g0 = "<<(GetTickCount64()*7919+4871)<<"\r\n guid_g1 = "<<(__rdtsc()>>8)<<
                "\r\n\r\n[level_options]\r\n bop = \"\"\r\n game_type = 126\r\n level_path = world\r\n level_prefix = world\r\n light_hemi_quality = 3\r\n light_sun_quality = 3\r\n map_version = 1.0\r\n version = 12\r\n version_bp = 9\r\n\r\n[level_tag]\r\n create_time = 0\r\n owner = coe\r\n\r\n[version]\r\n value = 5\r\n";
            if (!out) return;
        }
        FS.rescan_path((fs::current_path()/"rawdata"/"levels"/"").string().c_str(),true);
        doc["regions"]={"world"};
        doc["start"]="world";
        std::ofstream out("project.gamma.json",std::ios::binary|std::ios::trunc);
        out<<doc.dump(2)<<"\n";
    }
    bool resolve(const Json& doc) {
        if (!doc.is_object() || !doc.contains("version") || !doc["version"].is_number_integer() ||
            doc["version"]!=2 || !doc.contains("tags") || !doc["tags"].is_array() ||
            !doc.contains("regions") || !doc["regions"].is_array() ||
            !doc.contains("libraries") || !doc["libraries"].is_object()) return false;
        for (auto k: {"id","name","start"}) if (!doc.contains(k) || !doc[k].is_string()) return false;
        id=doc["id"].get<std::string>();
        name=doc["name"].get<std::string>();
        start=doc["start"].get<std::string>();
        if (id.size()!=34 || id.substr(0,2)!="p_" ||
            id.find_first_not_of("0123456789abcdefABCDEF",2)!=std::string::npos ||
            name.find_first_not_of(" \t\r\n")==std::string::npos || name.size()>256 ||
            name.find_first_of("\r\n")!=std::string::npos || name.find('\0')!=std::string::npos) return false;
        for (const auto& tag:doc["tags"]) if (!tag.is_string() || tag.get_ref<const std::string&>().empty()) return false;
        const auto& libs=doc["libraries"];
        for (auto key: {"objects","levels","game"}) if (!libs.contains(key)) return false;
        if (libs["objects"]!="rawdata/objects" || libs["levels"]!="rawdata/levels" || libs["game"]!="gamedata" ||
            !mounted("$objects$","rawdata/objects") || !mounted("$maps$","rawdata/levels") ||
            !mounted("$game_data$","gamedata")) return false;
        alone=doc.contains("own") && doc["own"].is_boolean() && doc["own"].get<bool>();
        wide=doc.contains("world") && doc["world"].is_boolean() && doc["world"].get<bool>();
        std::set<std::string> seen;
        regions.clear();
        for (const auto& entry:doc["regions"]) {
            if (!entry.is_string()) return false;
            auto region=entry.get<std::string>();
            if (!identifier(region) || !seen.insert(region).second) return false;
            string_path filename;
            FS.update_path(filename,"$maps$",(region+".level").c_str());
            if (!FS.exist(filename)) return false;
            regions.push_back(region);
        }
        if (!seen.count(start) && !(wide && start.empty())) return false;
        Msg("GRE project: id=%s regions=%u start=%s",id.c_str(),unsigned(regions.size()),start.c_str());
        return true;
    }
public:
    void menu() {
        if (!ImGui::BeginMenu("Project levels")) return;
        for (const auto& region:regions) {
            if (ImGui::MenuItem(region.c_str())) requested=region;
        }
        ImGui::EndMenu();
    }
    bool world() const { return wide; }
    bool own() const { return alone; } // a game of its own, without settings and scripts of GAMMA
    const char* currentRegion() const {
        if (LTools->m_LastFileName.empty()) return nullptr;
        std::error_code ec;
        for (const auto& id:regions) {
            auto file=std::filesystem::path("rawdata/levels")/(id+".level");
            if (std::filesystem::equivalent(file,LTools->m_LastFileName.c_str(),ec) && !ec) return id.c_str();
        }
        return nullptr;
    }
    const char* playRegion() const {
        namespace fs=std::filesystem;
        std::error_code ec;
        auto scene=fs::path("rawdata/levels")/(start+".level");
        const auto* id=currentRegion();
        if (!id || start!=id) {
            Msg("! GRE Play: select the start level %s",start.c_str());
            return nullptr;
        }
        if (wide) return start.c_str(); // its ground is ready, the scene lies over it
        const auto output=fs::path("gamedata/levels")/start;
        const auto source=fs::path("rawdata/levels")/start;
        // An imported level can run before its first build.
        string_path shipped;
        if (!fs::exists(output/"level",ec) && FS.exist(shipped,"$game_levels$",(start+"\\level").c_str())) {
            Msg("! GRE Play: %s is not built yet. The game shows the original walls and light",start.c_str());
            return start.c_str();
        }
        auto stamp=fs::last_write_time(scene,ec);
        if (ec) return nullptr;
        for (const auto& item:fs::directory_iterator(source,ec)) {
            if (item.path().extension()!=".part") continue;
            stamp=(std::max)(stamp,item.last_write_time(ec));
            if (ec) return nullptr;
        }
        if (ec) return nullptr;
        for (auto file:{"level","level.geom","level.cform","level.ai","level.ltx"}) {
            const auto path=output/file;
            if (!fs::is_regular_file(path,ec) || !fs::file_size(path,ec) || ec) {
                Msg("! GRE Play: missing %s",file);
                return nullptr;
            }
            // Things come from the scene by themselves (GammaSceneSync.h), only walls and light wait for a build
            if (fs::last_write_time(path,ec)<stamp) Msg("! GRE Play: %s is older than the scene, new walls and light need a build",file);
        }
        return start.c_str();
    }
    void openStart() { requested=start; }
    const std::vector<std::string>& levels() const { return regions; }
    bool open(const std::string& region) {
        if (std::find(regions.begin(),regions.end(),region)==regions.end()) return false;
        requested=region;
        return true;
    }
    bool pending() const { return !requested.empty(); }
    bool request(const xr_path& path) {
        const auto key=path.stem().string();
        if (std::find(regions.begin(),regions.end(),key)==regions.end()) return false;
        string_path expected;
        FS.update_path(expected,"$maps$",(key+".level").c_str());
        std::error_code ec;
        if (!std::filesystem::equivalent(path,expected,ec) || ec) return false;
        requested=key;
        return true;
    }
    void dispatch() {
        if (requested.empty() || UI->ViewID!=0 || UI->IsPlayInEditor() || Scene->locked()) return;
        string_path filename;
        FS.update_path(filename,"$maps$",(requested+".level").c_str());
        requested.clear();
        if (!FS.exist(filename)) { Msg("! GRE: missing project level %s",filename); return; }
        // The ground of a level keeps its picture in the folder of the level
        string_path folder;
        FS.update_path(folder,_game_levels_,(std::filesystem::path(filename).stem().string()+"\\").c_str());
        if (FS.path_exist("$gre_level_textures$")) FS.get_path("$gre_level_textures$")->_set_root(folder);
        else FS.append_path("$gre_level_textures$",folder,nullptr,false);
        ExecCommand(COMMAND_LOAD,xr_string(filename));
        // A level that was just taken from the game has no camera of its own: look at the first thing of it
        auto& camera=UI->CurrentView().m_Camera;
        auto& things=Scene->ListObj(OBJCLASS_SPAWNPOINT);
        if (camera.GetPosition().magnitude()<5 && !things.empty()) {
            const Fvector at=things.front()->GetPosition();
            camera.Set(0,-.35f,0,at.x,at.y+2,at.z-3);
        }
    }
};
}
