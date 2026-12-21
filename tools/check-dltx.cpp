// Exercise both the mounted xrCore API and errors that must not publish a partial tree.
#include "xrCore.h"
#include "GammaLtx.h"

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

int main(int argc,char**)
{
    Core._initialize("GammaLtxCheck");
    int code=check(argc>1);
    Core._destroy();
    return code;
}
