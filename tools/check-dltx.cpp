// Exercise both the mounted xrCore API and errors that must not publish a partial tree.
#include "xrCore.h"
#include "GammaLtx.h"
#include "../xrXMLParser/xrXMLParser.h"

#define CHECK(expr) do{if(!(expr)){fprintf(stderr,"DLTX check failed at line %d: %s\n",__LINE__,#expr);return 1;}}while(false)

static int check(bool fdda)
{
    using namespace GammaLtx;
    Settings result;
    Origins origin;
    Text error;
    std::vector<Text> ignored;
    std::unordered_map<Text,Text> input{
        {"base.ltx","[child]:parent\nremove=x\nitems=a,b,b\n[parent]\nvalue=0\nremove=original\n"},
        {"mod_base_a.ltx","![parent]\nvalue=2\n![child]\n!remove\n>items=c,d\n<items=b\n@[extra]:parent\n![optional]\nx=1\n!![parent]\n"}
    };
    auto reader=[&](const Text& path,Text& out){if(!input.count(path))return false;out=input.at(path);return true;};
    auto parse=[&](){return loadLayers(result,"base.ltx",{"mod_base_a.ltx"},reader,error,&origin,&ignored);};
    CHECK(parse());
    CHECK(!result.find("parent") && !result.find("optional") && ignored.size()==1);
    CHECK(result.lookup("extra","value") && *result.lookup("extra","value")=="2");
    CHECK(*result.lookup("child","remove")=="original" && *result.lookup("child","items")=="a,c,d");
    CHECK(origin.at("child").at("value").path=="mod_base_a.ltx" && origin.at("child").at("value").line==2);
    for(auto invalid:{"![parent]:child","[child]","[bad]:missing","#include \"base.ltx\"","[bad]\nx=\"oops","#include \"../escape.ltx\""}){
        input["mod_base_a.ltx"]=invalid;
        CHECK(!parse() && !error.empty());
        CHECK(*result.lookup("child","value")=="2" && origin.at("child").at("value").line==2);
    }
    input["mod_base_a.ltx"]="![child]:absent,unused\n![child]:!unused\n@[new]:missing\n![optional]:missing\n";
    std::vector<Text> issues;
    CHECK(!loadLayers(result,"base.ltx",{"mod_base_a.ltx"},reader,error,&origin,&ignored,{},
        [&](const Source&,const Text& message){issues.push_back(message);}));
    CHECK(issues.size()==2 && error==issues[0] && error=="mod_base_a.ltx(1) missing parent absent for child");
    CHECK(issues[1]=="mod_base_a.ltx(3) missing parent missing for new");
    CHECK(*result.lookup("child","value")=="2" && origin.at("child").at("value").line==2);
    input["mod_base_a.ltx"]="![child]:!parent,second\n[second]\nvalue=3\n";
    CHECK(parse() && *result.lookup("child","value")=="3");
    // The MO2 profile can inherit a reachable override without declaring
    // every optional add-on. A missing branch must not hide cycles or
    // publish an invented section. Default AXR validation stays strict.
    input["mod_base_a.ltx"]="![child]:sound,absent\n![sound]:common\ngain=4\n![common]\nsource=track\n![unused]\nignored=1";
    auto compatible=[&](){
        issues.clear();
        return loadLayers(result,"base.ltx",{"mod_base_a.ltx"},reader,error,&origin,&ignored,{},
            [&](const Source&,const Text& message){issues.push_back(message);},Inheritance::GammaProfile);
    };
    CHECK(!parse() && compatible() && issues.size()==3);
    CHECK(!result.find("absent") && !result.find("unused") && result.find("common"));
    CHECK(*result.lookup("child","gain")=="4" && *result.lookup("child","source")=="track");
    CHECK(origin.at("child").at("source").line==5 && ignored.size()==1);
    input["mod_base_a.ltx"]="![child]:sound\n![sound]:child";
    CHECK(!compatible() && error.find("cyclic")!=Text::npos && *result.lookup("child","gain")=="4");
    string_path name;
    auto matches=[](CInifile& ini, LPCSTR s,LPCSTR k,LPCSTR v){
        return ini.section_exist(s)&&ini.line_exist(s,k)&&ini.r_string(s,k)&&!strcmp(ini.r_string(s,k),v);
    };
    FS.update_path(name,"$game_config$","plain.ltx");
    CInifile plain(name);
    CHECK(matches(plain,"normal","path","test"));
    FS.update_path(name,"$game_config$","root.ltx");
    CInifile mounted(name);
    CHECK(matches(mounted,"child","color","green") && matches(mounted,"child","items","a,c,d"));
    CHECK(mounted.section_exist("addon") && !mounted.section_exist("extra") && !mounted.section_exist("removed"));
    CHECK(!mounted.line_exist("child","vanish"));
    auto& ordered=mounted.r_section("child").Ordered_Data;
    CHECK(ordered.size()==2 && !strcmp(*ordered[0].first,"color") && !strcmp(*ordered[1].first,"items"));
    struct Filter {bool accept(LPCSTR file){return strstr(file,"mod_root_z.ltx")==nullptr;} } filter;
    CInifile::allow_include_func_t allow;
    allow.bind(&filter,&Filter::accept);
    CInifile restricted(name,TRUE,TRUE,FALSE,0,allow);
    CHECK(matches(restricted,"child","color","red"));
    if(fdda){
        FS.update_path(name,"$game_config$","items\\items\\animations_settings.ltx");
        CInifile settings(name);
        CHECK(matches(settings,"cigar1","tm","10500"));
        CHECK(matches(settings,"mineral_water","tm","7250"));
        CHECK(matches(settings,"mutant_part_boar_chop","anm","item_mfs_kolbasa"));
        CHECK(settings.section_exist("picture_woman") && settings.section_exist("medkit_exo"));
        // water_flask_rework removes snd, then zz_roanims sets it again.
        CHECK(matches(settings,"flask","snd","interface\\item_usage\\new_drink_flask"));
        CHECK(matches(settings,"flask","anm","item_ga_flask"));
        printf("FDDA: %u sections\n",settings.section_count());
    }
    puts("DLTX: xrCore mounted LTX, inheritance, deletion, lists, filtering, ordering and rejection checks passed");
    return 0;
}

int auditProfile(bool (*)(const char*,const GammaLtx::Settings&),bool (*)(const char*,const char*,size_t));

static bool checkIni(const char* path,const GammaLtx::Settings& expected)
{
    string_path name;
    FS.update_path(name,"$game_config$",path);
    CInifile ini(name);
    if(ini.section_count()!=expected.names.size()){
        fprintf(stderr,"Section count %s %u vs %zu\n",path,ini.section_count(),expected.names.size());
        return false;
    }
    size_t keys=0;
    for(const auto* section:ini.sections()){
        const auto* ref=expected.find(section->Name.c_str());
        if(!ref || ref->order.size()!=section->Ordered_Data.size()){
            fprintf(stderr,"Section mismatch [%s]\n",section->Name.c_str());
            return false;
        }
        size_t index=0;
        for(const auto& item:section->Ordered_Data){
            const auto& key=ref->order[index++];
            if(key!=item.first.c_str()||ref->values.at(key)!=(item.second.c_str()?item.second.c_str():"")){
                fprintf(stderr,"Field mismatch [%s] %s\n",section->Name.c_str(),key.c_str());
                return false;
            }
            ++keys;
        }
    }
    if(!strcmp(path,"system.ltx")){
        // Optional copy of the merged settings for offline comparison.
        if(const char* copy=getenv("GRE_MERGED_LTX")){
            FILE* out=nullptr;
            if(fopen_s(&out,copy,"wb"))return false;
            for(const auto* section:ini.sections()){
                fprintf(out,"[%s]\n",section->Name.c_str());
                for(const auto& item:section->Ordered_Data)fprintf(out,"%s = %s\n",item.first.c_str(),item.second.c_str()?item.second.c_str():"");
            }
            if(fclose(out))return false;
        }
        if(!ini.section_exist("wpn_mk47") || !ini.section_exist("actor_armor_isg_suit") ||
           ini.section_exist("scope_sks_b") || ini.section_exist("head_damage_005") ||
           !ini.section_exist("po4x34") || !ini.section_exist("po4x34_x"))return false;
        // The active walking animation mod overrides the base definition.
        const char* hud="hud_movement_layers";
        for(int i=0;i<6;++i){
            char key[32],motion[512];
            xr_sprintf(key,"movement_layer_%d",i);
            if(!ini.line_exist(hud,key))return false;
            const char* def=ini.r_string(hud,key);
            _GetItem(def,0,motion);
            IReader* file=FS.r_open("$game_anims$",motion);
            if(!file)return false;
            const auto size=file->length();
            FS.r_close(file);
            if(!size || strncmp(motion,"movement\\",9))return false;
            printf("GAMMA %s %s bytes=%u\n",key,def,unsigned(size));
        }
        CXml xml;
        if(!xml.Load(CONFIG_PATH,"gameplay","info_alife_switch.xml",false))return false;
        unsigned missing=0;
        int n=xml.GetNodesNum(xml.GetRoot(),"info_portion");
        for(int i=0;i<n;++i){
            const char* id=xml.ReadAttrib(xml.GetRoot(),"info_portion",i,"id",nullptr);
            if(id && !*id)++missing;
        }
        printf("GAMMA info_alife_switch: entries=%d empty ids=%u\n",n,missing);
        CXml characters;
        if(!characters.Load(CONFIG_PATH,"gameplay","character_desc_general.xml",false))return false;
        int count=characters.GetNodesNum(characters.GetRoot(),"specific_character");
        unsigned renegades=0;
        for(int i=0;i<count;++i){
            const char* id=characters.ReadAttrib(characters.GetRoot(),"specific_character",i,"id",nullptr);
            if(id && !strcmp(id,"sim_default_renegade_0_default_0"))++renegades;
        }
        printf("GAMMA character XML: entries=%d renegade default matches=%u\n",count,renegades);
        if(renegades!=1)return false;
    }
    printf("Matched %s sections=%u fields=%zu\n",path,ini.section_count(),keys);
    return true;
}

static bool checkFile(const char* key,const char* bytes,size_t count)
{
    std::string local(key);
    std::replace(local.begin(),local.end(),'/','\\');
    IReader* r=FS.r_open("$game_data$",local.c_str());
    if(!r)return false;
    const bool same=r->length()==count && (!count || !memcmp(r->pointer(),bytes,count));
    FS.r_close(r);
    return same;
}

static int profile()
{
    CHECK(FS.path_exist("$gre_gamma$") && !FS.path_exist("$gre_base$"));
    CHECK(!FS.path_exist("$gre_pack_0$"));
    for(auto path:{"shaders\\r3\\combine_1.ps","shaders\\r3\\ssfx_ssr_gloss.ps",
                   "levels\\zaton\\level.geom","levels\\zaton\\level.details",
                   "levels\\zaton\\terrain\\terrain_zaton.dds","configs\\system.ltx"}){
        IReader* file=FS.r_open("$game_data$",path);
        if(!file){fprintf(stderr,"Cannot open %s\n",path);return 1;}
        printf("VFS %s %u\n",path,file->length());
        FS.r_close(file);
    }
    fflush(stdout);
    string_path settings;
    FS.update_path(settings,"$game_config$","AdvancedXRay.ltx");
    CInifile engine(settings);
    CHECK(engine.section_exist("global") && engine.section_exist("environment"));
    // A-Life requests the same project rescan just before start_game_callback.
    CHECK(FS.exist("$game_scripts$","sim_board.script"));
    FS.get_path("$game_scripts$")->m_Flags.set(FS_Path::flNeedRescan,TRUE);
    FS.rescan_pathes();
    CHECK(FS.exist("$game_scripts$","sim_board.script"));
    FS.update_path(settings,"$game_config$","icon_override\\icon_override.ltx");
    CInifile icons(settings);
    CHECK(icons.line_exist("toolkit_p","icons_texture"));
    CHECK(!strcmp(icons.r_string("toolkit_p","icons_texture"),"ui\\gun_kits_icons"));
    printf("Profile icon include sections=%u\n",icons.section_count());
    FS.update_path(settings,"$game_config$","items\\weapon_fov_values.ltx");
    CInifile scopes(settings);
    CHECK(scopes.line_exist("bad_scopes","acog"));
    FS.update_path(settings,"$game_config$","creatures\\damages.ltx");
    CInifile damage(settings);
    CHECK(!damage.section_exist("head_damage_017"));
    CHECK(damage.line_exist("actor_armor_isg_seva","bip01_pelvis"));
    CHECK(!strcmp(damage.r_string("actor_armor_isg_seva","bip01_pelvis"),
                  damage.r_string("body_damage_017","bip01_pelvis")));
    CHECK(!strcmp(damage.r_string("actor_armor_isg_seva","ap_scale"),"0.85"));
    FS.update_path(settings,"$game_config$","environment\\weathers\\old_version_weather.ltx");
    CInifile legacyWeather(settings);
    CHECK(legacyWeather.section_count()>0);
    return auditProfile(checkIni,checkFile);
}

int main(int argc,char** argv)
{
    const bool full=argc>1&&!strcmp(argv[1],"profile");
    Core._initialize("GammaLtxCheck",nullptr,TRUE,full?"gre.play.ltx":nullptr);
    int code=full?profile():check(argc>1);
    Core._destroy();
    return code;
}
