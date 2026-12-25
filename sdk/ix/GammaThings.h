#pragma once
// Everything of the settings that can be put into the world by itself: weapons, food, people, beasts, anomalies,
// squads, machines. Drafts that other sections are made from and people without a description are left out,
// the game does not live through them.
#include <functional>
#include <set>
#include <string>
#include <unordered_map>

namespace GammaSDK {
struct Things {
    struct One { std::string group,section,title,visual,icons; int x=0,y=0,w=0,h=0; };
private:
    static bool begins(const std::string& s,const char* with) { return !strncmp(s.c_str(),with,strlen(with)); }
    static std::string value(const CInifile::Sect& s,const char* key) {
        LPCSTR found=nullptr;
        return const_cast<CInifile::Sect&>(s).line_exist(key,&found) && found?found:"";
    }
    static bool has(const CInifile::Sect& s,const char* key) { return const_cast<CInifile::Sect&>(s).line_exist(key); }
    static std::string low(std::string s) { _strlwr(s.data()); return s; }
    static std::string utf8(const std::string& s) {
        wchar_t wide[256];
        char out[768];
        const int n=MultiByteToWideChar(1251,0,s.c_str(),int(std::min<size_t>(s.size(),255)),wide,255);
        const int m=WideCharToMultiByte(CP_UTF8,0,wide,n,out,sizeof(out),nullptr,nullptr);
        std::string text(out,m);
        for (char& c:text) if (u8(c)<32) c=' ';
        return text;
    }
    static std::string file(const char* name) {
        std::string t;
        if (auto* in=FS.r_open(_game_config_,name)) {
            t.assign(static_cast<const char*>(in->pointer()),in->length());
            FS.r_close(in);
        }
        return t;
    }
    static void texts(const char* mask,const std::function<void(const std::string&)>& read) {
        FS_FileSet found;
        FS.file_list(found,_game_config_,FS_ListFiles,mask);
        // The mask goes into the folders below too, what lies there is included
        std::set<std::string> listed;
        for (auto& f:found) if (std::count(f.name.begin(),f.name.end(),'\\')==std::count(mask,mask+strlen(mask),'\\')) listed.insert(low(f.name.c_str()));
        std::unordered_map<std::string,std::string> parts;
        for (auto& f:found) {
            auto t=file(f.name.c_str());
            // Shared pieces of descriptions stand in files of their own. The files of the list come by themselves
            for (size_t at=0;(at=t.find("#include",at))!=std::string::npos;) {
                const auto from=t.find('"',at),end=from==std::string::npos?from:t.find('"',from+1);
                if (end==std::string::npos) break;
                const auto name=low(t.substr(from+1,end-from-1));
                if (listed.count(name)) { at=end; continue; }
                const auto part=parts.find(name);
                const auto& text=part!=parts.end()?part->second:parts.emplace(name,file(name.c_str())).first->second;
                t.replace(at,end+1-at,text);
                at+=text.size();
            }
            read(t);
        }
    }
    // <tag ... id="name"
    static void ids(const std::string& text,const char* tag,const std::function<void(const std::string&,size_t)>& found) {
        const size_t length=strlen(tag);
        for (size_t at=0;(at=text.find(tag,at))!=std::string::npos;) {
            at+=length;
            const auto end=text.find('>',at),id=text.find("id=\"",at);
            if (end==std::string::npos || id==std::string::npos || id>end) continue;
            const auto close=text.find('"',id+4);
            if (close==std::string::npos) continue;
            found(text.substr(id+4,close-id-4),end+1);
        }
    }
    // What stands between <tag> and the next <, no further than the end
    static std::string inside(const std::string& t,const char* tag,size_t& at,size_t end) {
        const auto from=t.find(tag,at);
        if (from==std::string::npos || from>=end) { at=std::string::npos; return {}; }
        const auto begin=from+strlen(tag),close=t.find('<',begin);
        at=close;
        auto s=t.substr(begin,close-begin);
        s.erase(0,s.find_first_not_of(" \t\r\n"));
        s.erase(s.find_last_not_of(" \t\r\n")+1);
        _strlwr(s.data());
        return s;
    }
    static std::string side(std::string s) {
        if (s.empty()) return "Other";
        if (begins(s,"monster")) s="mutants/"+s.substr(s.size()>7 && s[7]=='_'?8:7);
        if (s.back()=='/') s.pop_back();
        return s;
    }
public:
    static void read(const std::function<void(One&&)>& add) {
        static const std::unordered_map<std::string,const char*> kinds={{"w_pistol","Weapons/Pistols"},{"w_smg","Weapons/Submachine guns"},
            {"w_rifle","Weapons/Rifles"},{"w_sniper","Weapons/Sniper rifles"},{"w_shotgun","Weapons/Shotguns"},{"w_explosive","Weapons/Explosives"},
            {"w_melee","Weapons/Knives"},{"w_ammo","Weapons/Ammunition"},{"o_light","Outfits/Light"},{"o_medium","Outfits/Medium"},
            {"o_heavy","Outfits/Heavy"},{"o_sci","Outfits/Scientific"},{"o_helmet","Outfits/Helmets"},{"i_backpack","Outfits/Backpacks"},
            {"i_attach","Outfits/Belt"},{"i_medical","Items/Medicine"},{"i_food","Items/Food"},{"i_drink","Items/Drinks"},{"i_tool","Items/Tools"},
            {"i_repair","Items/Repair"},{"i_kit","Items/Kits"},{"i_device","Items/Devices"},{"i_letter","Items/Letters"},{"i_part","Items/Parts"},
            {"i_upgrade","Items/Upgrades"},{"i_quest","Items/Quest"},{"i_misc","Items/Other"},{"w_misc","Items/Weapon parts"},
            {"i_arty","Artefacts/Artefacts"},{"i_arty_junk","Artefacts/Junk"},{"i_arty_cont","Artefacts/Containers"},
            {"i_mutant_part","Items/Mutant parts"},{"i_mutant_raw","Items/Meat"},{"i_mutant_cooked","Items/Cooked meat"},{"i_mutant_belt","Artefacts/Mutant belts"}};
        static const std::pair<const char*,const char*> classes[]={{"AI_STL","People"},{"AI_TRD","People/Traders"},{"ON_OFF","Squads"},
            {"SM_","Beasts"},{"ZS_","Anomalies"},{"Z_MBALD","Anomalies"},{"Z_TORRID","Anomalies"},{"Z_CFIRE","World/Campfires"},{"S_EXPLO","World/Explosives"},{"SCRPTCAR","World/Machines"},{"C_HLCP","World/Helicopters"},{"W_STMGUN","World/Mounted guns"},
            {"SO_HLAMP","World/Lamps"},{"S_INVBOX","World/Boxes"},{"O_PHYS","World/Objects"},{"P_DSTRBL","World/Objects"},{"ARTEFACT","Artefacts/Artefacts"}};
        std::vector<One> list;
        std::unordered_map<std::string,std::string> names;
        struct Profile { std::string who,kind; }; // the exact person or the kind of people to choose from
        std::unordered_map<std::string,Profile> profiles;
        std::set<std::string> crowd;
        std::unordered_map<std::string,std::string> persons,faces; // how a person looks, how the first one of a kind looks
        texts("gameplay\\*.xml",[&](const std::string& t) {
            ids(t,"<character ",[&](const std::string& id,size_t at) {
                const auto end=t.find("</character>",at);
                auto a=at,b=at;
                Profile p;
                p.who=inside(t,"<specific_character>",a,end);
                p.kind=inside(t,"<class>",b,end);
                profiles.emplace(id,std::move(p));
            });
            ids(t,"<specific_character ",[&](const std::string& id,size_t at) {
                auto name=id;
                _strlwr(name.data());
                const auto end=t.find("</specific_character>",at);
                auto v=at;
                const auto look=inside(t,"<visual>",v,end);
                persons.emplace(name,look);
                const auto tag=t.rfind('<',at);
                if (t.substr(tag,at-tag).find("no_random=\"1\"")!=std::string::npos) return;
                for (auto from=at;from!=std::string::npos;) {
                    const auto kinds=inside(t,"<class>",from,end)+","; // several through a comma
                    for (size_t p=0,q;(q=kinds.find(',',p))!=std::string::npos;p=q+1) {
                        const auto a=kinds.find_first_not_of(" \t\r\n",p),b=kinds.find_last_not_of(" \t\r\n,",q);
                        if (a<q) { const auto kind=kinds.substr(a,b-a+1); crowd.insert(kind); faces.emplace(kind,look); }
                    }
                }
            });
        });
        for (auto& s:pSettings->sections()) {
            const auto type=value(s,"class");
            if (type.empty()) continue;
            One e;
            e.section=s.Name.c_str();
            const auto kind=kinds.find(value(s,"kind"));
            if (kind!=kinds.end()) e.group=kind->second;
            const auto parent=value(s,"parent_section");
            if (!parent.empty() && parent!=e.section && begins(e.group,"Weapons")) continue;
            if (e.group.empty()) for (auto& [with,group]:classes) if (begins(type,with)) { e.group=group; break; }
            if (e.group.empty()) {
                if (!has(s,"inv_grid_width")) continue;
                e.group="Items/Other";
            }
            const auto first=e.group.substr(0,e.group.find('/'));
            if (first!="Squads" && first!="Anomalies" && e.group!="World/Campfires" && !has(s,"visual")) continue;
            e.title=value(s,"inv_name");
            if (first=="People") {
                if (!has(s,"species")) continue;
                const auto who=profiles.find(value(s,"character_profile"));
                if (who==profiles.end()) continue;
                const auto& p=who->second;
                if (p.who.empty()?!p.kind.empty() && !crowd.count(p.kind):!persons.count(p.who)) continue;
            } else if (first=="Beasts") {
                if (!has(s,"species") || !has(s,"rank")) continue;
            } else if (first=="Weapons" || first=="Outfits" || first=="Items" || first=="Artefacts") {
                if (!has(s,"cost") || !has(s,"inv_weight")) continue;
                if (e.group=="Items/Other" && (e.title.empty() || e.title=="." || begins(type,"G_"))) continue;
            }
            auto from=value(s,"community");
            if (from.empty()) from=value(s,"faction");
            if (e.group=="People" || e.group=="Squads") e.group+="/"+side(from);
            else if (e.group=="Beasts") e.group+="/"+value(s,"species");
            else if (e.group=="Anomalies") {
                std::string word="Other";
                if (begins(e.section,"zone_")) {
                    auto end=e.section.find('_',5);
                    if (end!=std::string::npos) end=e.section.find('_',end+1);
                    word=e.section.substr(5,end==std::string::npos?end:end-5);
                }
                e.group+="/"+word;
            }
            e.visual=value(s,"visual");
            if (first=="People") {
                const auto& p=profiles[value(s,"character_profile")];
                const auto& look=p.who.empty()?faces[p.kind]:persons[p.who];
                if (!look.empty()) e.visual=look;
            }
            e.w=int(atof(value(s,"inv_grid_width").c_str())*50);
            e.h=int(atof(value(s,"inv_grid_height").c_str())*50);
            if (e.w>0 && e.h>0) {
                e.icons=value(s,"icons_texture");
                if (e.icons.empty()) e.icons="ui\\ui_icon_equipment";
                if (e.icons.size()>4 && !_stricmp(e.icons.c_str()+e.icons.size()-4,".dds")) e.icons.resize(e.icons.size()-4);
                e.x=int(atof(value(s,"inv_grid_x").c_str())*50);
                e.y=int(atof(value(s,"inv_grid_y").c_str())*50);
            }
            if (!e.title.empty()) names.emplace(e.title,"");
            list.push_back(std::move(e));
        }
        texts("text\\eng\\*.xml",[&](const std::string& t) {
            ids(t,"<string ",[&](const std::string& id,size_t at) {
                const auto name=names.find(id);
                if (name==names.end()) return;
                const auto from=t.find("<text>",at),end=t.find("</text>",at);
                if (from!=std::string::npos && end!=std::string::npos && from<end) name->second=t.substr(from+6,end-from-6);
            });
        });
        for (auto& e:list) {
            const auto name=names.find(e.title);
            if (name!=names.end() && !name->second.empty()) e.title=name->second;
            e.title=utf8(e.title);
            add(std::move(e));
        }
    }
};
}
