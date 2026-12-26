#pragma once
// Properties of everything that the game keeps in its settings: weapons, items, outfits, people, beasts, anomalies. One
// panel for all of them, as the inspector of Godot. The changes lie over the game in one file of the project, the way
// that the mods of GAMMA use (mod_system_*.ltx), so nothing of GAMMA is touched and the built mod needs nothing else.
#include "GammaGame.h"
#include "GammaHistory.h"

namespace GammaSDK {
class Properties {
    struct Line { std::string value,was; bool fresh=false; }; // was: what the game has by itself, fresh: it had no such line
    struct Own { std::string parent; std::map<std::string,Line> lines; }; // parent: a new thing, made from this one
    std::map<std::string,Own> own;
    std::string section,title,picture;
    std::vector<std::string> way; // sections that led here
    std::function<void(const std::string&,ImVec2,float)> paint;
    char search[64]{},newName[64]{};
    std::string typing,note; // the line that is being typed
    char text[512]{};
    bool ready=false,dirty=false,whole=false;
    ULONGLONG when=0;
    int field=0;

    static std::filesystem::path file() { return std::filesystem::current_path()/"gamedata"/"configs"/"mod_system_zzzzzzzzzzzz_clair_obscure.ltx"; }
    static std::string trim(const std::string& s) {
        const auto a=s.find_first_not_of(" \t\r\n"),b=s.find_last_not_of(" \t\r\n");
        return a==std::string::npos?std::string():s.substr(a,b-a+1);
    }
    static CInifile::Sect* at(const std::string& name) {
        return pSettings->section_exist(name.c_str())?&const_cast<CInifile::Sect&>(pSettings->r_section(name.c_str())):nullptr;
    }
    static CInifile::Item* find(CInifile::Sect& s,const std::string& key) {
        for (auto& item:s.Data) if (item.first.size() && key==item.first.c_str()) return &item;
        return nullptr;
    }
    static std::string utf8(const std::string& s,UINT from=1251,UINT to=CP_UTF8) {
        std::wstring wide(s.size(),0);
        wide.resize(MultiByteToWideChar(from,0,s.data(),int(s.size()),wide.data(),int(wide.size())));
        std::string out(wide.size()*3+1,0);
        out.resize(WideCharToMultiByte(to,0,wide.data(),int(wide.size()),out.data(),int(out.size()),nullptr,nullptr));
        return out;
    }
    void read() {
        ready=true;
        std::ifstream in(file());
        Own* now=nullptr;
        for (std::string raw;std::getline(in,raw);) {
            const auto line=trim(raw);
            if (line.empty() || line[0]==';') continue;
            if (line[0]=='[' || line[0]=='!') {
                const auto a=line.find('['),b=line.find(']');
                if (a==std::string::npos || b==std::string::npos) continue;
                now=&own[line.substr(a+1,b-a-1)];
                if (line[0]=='[' && b+1<line.size() && line[b+1]==':') now->parent=trim(line.substr(b+2));
                continue;
            }
            const auto is=line.find('=');
            if (!now || is==std::string::npos) continue;
            auto value=line.substr(is+1);
            Line l;
            const auto more=value.find(';');
            if (more!=std::string::npos) {
                const auto told=trim(value.substr(more+1));
                if (!told.compare(0,4,"was ")) l.was=told.substr(4); else l.fresh=told=="new";
                value.resize(more);
            }
            l.value=trim(value);
            now->lines[trim(line.substr(0,is))]=std::move(l);
        }
    }
    // Through the file system of the editor, so that it knows of the file at once
    void write() {
        dirty=false;
        std::error_code error;
        std::filesystem::create_directories(file().parent_path(),error);
        std::string all="; Properties that were changed in the editor. They lie over the settings of the game\r\n";
        for (auto& [name,o]:own) {
            if (o.parent.empty() && o.lines.empty()) continue;
            all+="\r\n"+(o.parent.empty()?"!["+name+"]":"["+name+"]:"+o.parent)+"\r\n";
            for (auto& [key,l]:o.lines) all+=key+" = "+l.value+(l.fresh?" ; new":o.parent.empty()?" ; was "+l.was:"")+"\r\n";
        }
        CMemoryWriter out;
        out.w(all.data(),u32(all.size()));
        out.save_to(file().string().c_str());
        // The scripts of the pack open this file by itself, there it has its own layer
        static const std::set<std::string> apart={"communities_relations","communities_sympathy","game_relations","ranks_properties","rank_relations","reputation_relations"};
        std::string some;
        for (auto& [name,o]:own) if (apart.count(name) && !o.lines.empty()) { some+="\r\n!["+name+"]\r\n"; for (auto& [key,l]:o.lines) some+=key+" = "+l.value+"\r\n"; }
        const auto second=file().parent_path()/"creatures"/"mod_game_relations_zzzzzzzzzzzz_clair_obscure.ltx";
        if (!some.empty() || std::filesystem::exists(second,error)) {
            std::filesystem::create_directories(second.parent_path(),error);
            some="; Written by the editor together with "+file().filename().string()+"\r\n"+some;
            CMemoryWriter more;
            more.w(some.data(),u32(some.size()));
            more.save_to(second.string().c_str());
        }
        GameView::saved(file());
    }
    bool put(const std::string& name,const std::string& key,const std::string& value) {
        auto* s=at(name);
        if (!s) return false;
        auto* item=find(*s,key);
        auto& o=own[name];
        auto it=o.lines.find(key);
        if (it==o.lines.end()) {
            Line l;
            if (item) l.was=item->second.size()?item->second.c_str():""; else l.fresh=true;
            it=o.lines.emplace(key,std::move(l)).first;
        }
        it->second.value=value;
        if (o.parent.empty() && !it->second.fresh && value==it->second.was) o.lines.erase(it);
        if (item) item->second=value.c_str();
        else {
            CInifile::Item fresh;
            fresh.first=key.c_str();
            fresh.second=value.c_str();
            s->Data.insert(std::lower_bound(s->Data.begin(),s->Data.end(),key,
                [](const CInifile::Item& i,const std::string& k) { return strcmp(i.first.c_str(),k.c_str())<0; }),fresh);
        }
        if (o.parent.empty() && o.lines.empty()) own.erase(name);
        dirty=true;
        when=GetTickCount64()+400;
        return true;
    }
    // Back to what the game has. A line that it did not have goes away
    void back(const std::string& name,const std::string& key) {
        const auto o=own.find(name);
        if (o==own.end()) return;
        const auto l=o->second.lines.find(key);
        if (l==o->second.lines.end()) return;
        if (!l->second.fresh) { const auto was=l->second.was; put(name,key,was); if (own.count(name)) own[name].lines.erase(key); return; }
        o->second.lines.erase(l);
        if (auto* s=at(name)) s->Data.erase(std::remove_if(s->Data.begin(),s->Data.end(),
            [&](const CInifile::Item& i) { return i.first.size() && key==i.first.c_str(); }),s->Data.end());
        dirty=true;
        when=GetTickCount64()+400;
    }
    struct State { bool has=false; std::string value; };
    State state(const std::string& name,const std::string& key) {
        auto* s=at(name);
        auto* item=s?find(*s,key):nullptr;
        return {item!=nullptr,item && item->second.size()?item->second.c_str():""};
    }
    void edit(const std::string& key,const std::string& value,bool drag=false) {
        const auto name=section;
        const auto before=state(name,key);
        if (value.find_first_of(";\r\n")!=std::string::npos) { note="A value can not have ; in it"; return; }
        if (before.has && before.value==value) return;
        note.clear();
        put(name,key,value);
        remember(name,key,before,{true,value},drag);
    }
    void remember(const std::string& name,const std::string& key,const State& before,const State& after,bool drag) {
        history.edit(this,int(std::hash<std::string>()(name+"/"+key)),before,after,[this,name,key](const State& s) {
            if (s.has) put(name,key,s.value); else back(name,key);
            typing.clear();
        },drag,History::Kind::Property);
    }
    void revert(const std::string& key) {
        const auto before=state(section,key);
        const auto name=section;
        back(name,key);
        remember(name,key,before,state(name,key),false);
    }

    struct Known { const char *key,*label,*tip; };
    struct Group { const char* name; std::vector<Known> keys; std::vector<const char*> parts; };
    // What is changed most often stands first and has a human name, the rest is found by parts of its name
    static const std::vector<Group>& groups() {
        static const std::vector<Group> all={
            {"Main",{{"inv_name","Name",""},{"inv_name_short","Short name",""},{"description","Description",""},{"cost","Price",""},{"inv_weight","Weight, kg",""},
                {"tier","Tier",""},{"kind","Kind",""},{"visual","Model",""},{"character_profile","Character",""},{"community","Faction",""},{"species","Species",""},
                {"rank","Rank",""},{"slot","Slot",""},{"max_uses","Uses",""},{"quest_item","Quest item",""},{"can_trade","Can be traded",""},{"hud","Look in hands",""}},{"box_size"}},
            {"Shooting",{{"hit_power","Damage","For the four levels of difficulty"},{"rpm","Shots a minute",""},{"ammo_mag_size","Magazine",""},{"ammo_class","Ammunition",""},
                {"bullet_speed","Bullet speed, m/s",""},{"fire_distance","Range, m",""},{"fire_dispersion_base","Spread",""},{"hit_impulse","Push",""},{"fire_modes","Fire modes","-1 is automatic"},
                {"hit_type","Kind of damage",""},{"k_hit","Damage of the round",""},{"k_ap","Armour piercing",""},{"k_dist","Range of the round",""},{"k_disp","Spread of the round",""},{"buck_shot","Pellets",""}},
                {"hit_","bullet","fire_dist","fire_disp","ammo","grenade","rpm","launch","k_","tracer","blast","frag","explo","aim_","time_to_aim","holder_"}},
            {"Recoil and sway",{{"cam_dispersion","Recoil",""},{"cam_dispersion_inc","Recoil growth",""},{"cam_max_angle","Recoil limit",""},{"cam_relax_speed","Return speed",""},
                {"control_inertion_factor","Heaviness in hands",""}},{"cam_","crosshair","inertion","recoil","pdm_"}},
            {"Wear",{{"condition_shot_dec","Wear of a shot",""},{"misfire_start_prob","First jams, chance",""},{"misfire_end_prob","Worn out jams, chance",""},
                {"misfire_start_condition","Jams begin at",""},{"misfire_end_condition","Worn out at",""}},{"condition","misfire","repair","degrad"}},
            {"Scope and attachments",{{"scope_zoom_factor","Zoom",""},{"scopes","Scopes",""},{"silencer_name","Silencer",""},{"grenade_launcher_name","Grenade launcher",""}},{"scope","silencer","zoom","grenade_launcher"}},
            {"Protection",{{"bones_koeff_protection","Armour",""},{"power_loss","Tiredness",""},{"additional_inventory_weight","Carries more, kg",""},{"artefact_count","Artefact slots",""},
                {"burn_protection","Fire",""},{"shock_protection","Electricity",""},{"radiation_protection","Radiation",""},{"chemical_burn_protection","Acid",""},{"telepatic_protection","Mind",""},
                {"strike_protection","Blow",""},{"explosion_protection","Explosion",""},{"wound_protection","Tear",""},{"fire_wound_protection","Bullet",""},{"hit_fraction_actor","Share of a stopped bullet",""}},{"protection","immunit","helmet","nightvision","artefact","hit_fraction"}},
            {"What it does",{{"eat_health","Health",""},{"eat_satiety","Food",""},{"eat_thirstiness","Water",""},{"eat_sleepiness","Sleep",""},{"eat_radiation","Radiation",""},{"eat_alcohol","Alcohol",""},
                {"eat_power","Strength",""},{"wounds_heal_perc","Heals wounds",""}},{"eat_","boost","_restore_speed","heal"}},
            {"Health and senses",{{"health","Health",""},{"max_health","Health limit",""},{"eye_range","Sees at, m",""},{"eye_fov","Angle of sight",""},{"max_view_distance","Watches at",""},
                {"max_hear_dist","Hears at, m",""},{"panic_threshold","Fear",""},{"go_speed","Walks",""},{"run_speed","Runs",""}},
                {"health","eye_","hear","view_","vision","visib","morale","power","satiety","sleep","bleed","wound","psy","damage","luminocity","transparency"}},
            {"Movement",{},{"speed","velocity","jump","run_","walk_","stand_","steal_","drag_","climb","step","distance","min_dist","max_dist","turn","accel"}},
            {"Spawn and life",{{"spawn","Spawn",""}},{"spawn","respawn","smart","squad","story","npc","faction","terrain","loot"}},
            {"Sounds",{},{"snd","sound"}},
            {"Effects",{},{"particle","light","glow","flame","smoke","idle_"}},
            {"Icon",{},{"inv_grid","icon","upgr_icon","kill_msg"}},
            {"Upgrades",{},{"upgrad","installed_"}},
            {"Model in hands and on the back",{},{"position","orientation","strap","hud_","anm_","_bone","fire_point","shell_","animation","offset","ph_","bone"}}};
        return all;
    }
    static const std::unordered_map<std::string,std::pair<int,int>>& known() {
        static const auto all=[] {
            std::unordered_map<std::string,std::pair<int,int>> out;
            for (int g=0;g<int(groups().size());++g) for (int k=0;k<int(groups()[g].keys.size());++k) out.emplace(groups()[g].keys[k].key,std::pair(g,k));
            return out;
        }();
        return all;
    }
    static int group(const std::string& key) {
        const auto it=known().find(key);
        if (it!=known().end()) return it->second.first;
        for (int g=0;g<int(groups().size());++g) for (auto* part:groups()[g].parts) {
            const auto p=key.find(part);
            if (p!=std::string::npos && (part[strlen(part)-1]!='_' || !p || key[p-1]=='_')) return g;
        }
        return int(groups().size());
    }
    static std::string label(const std::string& key) {
        const auto it=known().find(key);
        if (it!=known().end()) return groups()[it->second.first].keys[it->second.second].label;
        auto s=key;
        for (auto& c:s) if (c=='_') c=' ';
        if (!s.empty() && s[0]>='a' && s[0]<='z') s[0]-=32;
        return s;
    }
    static bool numbers(const std::string& s,std::vector<float>& out) {
        for (const char* p=s.c_str();;) {
            char* end;
            const float v=strtof(p,&end);
            if (end==p) return false;
            out.push_back(v);
            while (*end==' ' || *end=='\t') ++end;
            if (!*end) return out.size()<5;
            if (*end!=',') return false;
            p=end+1;
        }
    }
    static std::string print(float v) {
        char out[32];
        snprintf(out,sizeof(out),"%.6g",v);
        if (strchr(out,'e')) snprintf(out,sizeof(out),"%.8f",v);
        return out;
    }
    void widget(const std::string& key,const std::string& value) {
        const bool on=value=="true" || value=="on" || value=="yes";
        if (on || value=="false" || value=="off" || value=="no") {
            bool now=on;
            if (ImGui::Checkbox("##v",&now)) edit(key,value=="true" || value=="false"?(now?"true":"false"):value=="on" || value=="off"?(now?"on":"off"):(now?"yes":"no"));
            return;
        }
        std::vector<float> n;
        if (!value.empty() && value.size()<60 && numbers(value,n)) {
            const bool round=value.find('.')==std::string::npos;
            float most=0;
            for (float v:n) most=std::max(most,fabsf(v));
            ImGui::SetNextItemWidth(-1);
            if (ImGui::DragScalarN("##v",ImGuiDataType_Float,n.data(),int(n.size()),round?std::max(.2f,most*.004f):std::max(.0001f,most*.004f),nullptr,nullptr,"%.6g")) {
                const bool drag=ImGui::IsMouseDragging(0);
                std::string out;
                for (float v:n) out+=(out.empty()?"":", ")+print(round && drag?roundf(v):v);
                edit(key,out,true);
            }
            return;
        }
        const bool leads=value.find_first_of(" ,\\")==std::string::npos && !value.empty() && value!=section && pSettings->section_exist(value.c_str());
        char still[sizeof(text)];
        if (typing!=key) strncpy_s(still,utf8(value).c_str(),_TRUNCATE);
        ImGui::SetNextItemWidth(leads?-ImGui::GetFrameHeight()-4:-1);
        char* buffer=typing==key?text:still;
        ImGui::InputText("##v",buffer,sizeof(text));
        if (ImGui::IsItemActivated()) { typing=key; memcpy(text,buffer,sizeof(text)); }
        if (ImGui::IsItemDeactivated()) {
            if (ImGui::IsItemDeactivatedAfterEdit()) edit(key,trim(utf8(buffer,CP_UTF8,1251)));
            if (typing==key) typing.clear();
        }
        if (ImGui::BeginDragDropTarget()) { // a model, a sound or another thing from the library
            if (auto* load=ImGui::AcceptDragDropPayload("GRE_NAME")) { typing.clear(); edit(key,static_cast<const char*>(load->Data)); }
            ImGui::EndDragDropTarget();
        }
        if (leads) {
            ImGui::SameLine(0,4);
            if (ImGui::ArrowButton("##go",ImGuiDir_Right)) next=value;
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("Open these settings");
        }
    }
    std::string next;
    void rows(const std::vector<std::pair<std::string,std::string>>& list) {
        if (!ImGui::BeginTable("##rows",3,ImGuiTableFlags_SizingStretchProp)) return;
        ImGui::TableSetupColumn("##name",ImGuiTableColumnFlags_WidthStretch,.42f);
        ImGui::TableSetupColumn("##value",ImGuiTableColumnFlags_WidthStretch,.58f);
        ImGui::TableSetupColumn("##back",ImGuiTableColumnFlags_WidthFixed,ImGui::GetFrameHeight());
        const auto o=own.find(section);
        for (auto& [key,value]:list) {
            const Line* line=nullptr;
            if (o!=own.end()) if (const auto l=o->second.lines.find(key);l!=o->second.lines.end()) line=&l->second;
            const bool changed=line;
            ImGui::TableNextRow();
            ImGui::PushID(key.c_str());
            ImGui::TableNextColumn();
            ImGui::AlignTextToFramePadding();
            if (changed) ImGui::TextColored(ink(ImVec4(1,.78f,.4f,1)),"%s",label(key).c_str()); else ImGui::TextUnformatted(label(key).c_str());
            if (ImGui::IsItemHovered()) {
                const auto it=known().find(key);
                const char* tip=it==known().end()?"":groups()[it->second.first].keys[it->second.second].tip;
                ImGui::SetTooltip("%s%s%s",key.c_str(),*tip?"\n":"",tip);
            }
            ImGui::TableNextColumn();
            widget(key,value);
            ImGui::TableNextColumn();
            if (changed) {
                const auto was=line->fresh?std::string("nothing"):line->was;
                if (ImGui::Button("<",ImVec2(ImGui::GetFrameHeight(),0))) wantedBack=key;
                if (ImGui::IsItemHovered()) ImGui::SetTooltip("Back to %s",was.c_str());
            }
            ImGui::PopID();
        }
        ImGui::EndTable();
    }
    std::string wantedBack;
public:
    static std::string human(const std::string& key) { return label(key); }
    static std::string read8(const std::string& s) { return utf8(s); }
    static std::string write8(const std::string& s) { return utf8(s,CP_UTF8,1251); }
    std::string value(const std::string& name,const std::string& key) { if (!ready) read(); return state(name,key).value; }
    struct Change { std::string section,key,value; };
    // Several lines at once are one step of undo of the window that asked; without an owner there is no step
    void change(void* owner,int field,const std::vector<Change>& list,bool drag,std::function<void()> then) {
        if (!ready) read();
        std::vector<State> was;
        for (auto& c:list) { was.push_back(state(c.section,c.key)); put(c.section,c.key,c.value); }
        if (!owner) return;
        history.push({History::Kind::Property,owner,field,
            [=] { for (size_t i=0;i<list.size();++i) if (was[i].has) put(list[i].section,list[i].key,was[i].value); else back(list[i].section,list[i].key); if (then) then(); return true; },
            [=] { for (auto& c:list) put(c.section,c.key,c.value); if (then) then(); return true; }},drag);
    }
    // Sections with such a line, whose name has the part
    static std::vector<std::string> having(const char* key,const std::string& value,const char* part) {
        std::vector<std::string> out;
        for (auto& s:const_cast<CInifile*>(static_cast<const CInifile*>(pSettings))->sections()) if (s.Name.size() && strstr(s.Name.c_str(),part))
            if (auto* item=find(s,key)) if (item->second.size() && trim(item->second.c_str())==value) out.push_back(s.Name.c_str());
        return out;
    }
    std::function<void()> renewed; // there is a new thing, the library has to be read again
    static Properties& get() { static Properties one; return one; }
    bool shown() const { return !section.empty(); }
    const std::string& name() const { return section; }
    bool show(const std::string& name,const std::string& called={},const std::string& image={}) {
        if (!ready) read();
        if (!at(name)) return false;
        if (name!=section) typing.clear();
        section=name;
        title=called.empty()?name:called;
        picture=image;
        way.clear();
        note.clear();
        return true;
    }
    void painter(std::function<void(const std::string&,ImVec2,float)> f) { paint=std::move(f); }
    bool make(const std::string& name,const std::string& from,std::string& error) {
        if (!ready) read();
        if (name.empty() || name.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789_-.")!=std::string::npos) error="Small Latin letters, digits and _ make a name";
        else if (at(name)) error="There is already "+name;
        else if (!at(from)) error="There is no "+from;
        if (!error.empty()) return false;
        Own o;
        o.parent=from;
        // The game takes a thing with a foreign parent_section for a variant of that one
        if (const auto s=state(from,"parent_section");s.has && s.value==from) o.lines["parent_section"]={name,"",true};
        own[name]=std::move(o);
        write();
        if (!ReloadSystemSettings()) { error="The settings did not load"; return false; }
        if (!at(name)) { error="The new thing did not come into the settings"; return false; }
        if (renewed) renewed();
        return true;
    }
    // Many things at once, the settings are read again only one time
    int copies(const std::vector<std::pair<std::string,std::string>>& list,const std::string& key,const std::string& value) {
        if (!ready) read();
        int made=0;
        for (auto& [name,from]:list) if (!at(name) && !own.count(name) && at(from)) { Own o; o.parent=from; o.lines[key]={value,"",!state(from,key).has}; own[name]=std::move(o); ++made; }
        write();
        ReloadSystemSettings();
        if (renewed) renewed();
        return made;
    }
    void tick() {
        if (dirty && GetTickCount64()>when && !ImGui::IsMouseDown(0)) write();
    }
    void finish() { if (dirty) write(); }
    void draw() {
        auto* s=at(section);
        if (!s) { ImGui::TextDisabled("Choose a thing in the library"); return; }
        if (paint && !picture.empty()) {
            const auto p=ImGui::GetCursorScreenPos();
            ImGui::Dummy(ImVec2(72,72));
            paint(picture,p,72);
            ImGui::SameLine();
        }
        ImGui::BeginGroup();
        ImGui::TextUnformatted(title.c_str());
        if (title!=section) ImGui::TextDisabled("%s",section.c_str());
        if (!way.empty() && ImGui::Button("Back")) { next=way.back(); }
        const bool returning=!way.empty() && !next.empty() && next==way.back();
        if (!way.empty()) ImGui::SameLine();
        if (ImGui::Button("New from this")) { newName[0]=0; note.clear(); ImGui::OpenPopup("##new"); }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("A new thing that has everything of this one until you change it");
        if (ImGui::BeginPopup("##new")) {
            ImGui::SetNextItemWidth(260);
            const bool enter=ImGui::InputTextWithHint("##name",(section+"_2").c_str(),newName,sizeof(newName),ImGuiInputTextFlags_EnterReturnsTrue);
            ImGui::SameLine();
            if (ImGui::Button("Create") || enter) {
                std::string error;
                const std::string name=newName[0]?newName:section+"_2",image=picture;
                if (make(name,section,error)) { show(name,name,image); ImGui::CloseCurrentPopup(); s=at(section); }
                else note=error;
            }
            ImGui::EndPopup();
        }
        ImGui::EndGroup();
        if (!note.empty()) ImGui::TextColored(ink(ImVec4(1,.72f,.4f,1)),"%s",note.c_str());
        ImGui::SetNextItemWidth(-170);
        ImGui::InputTextWithHint("##find","find",search,sizeof(search));
        ImGui::SameLine();
        ImGui::Checkbox("Only changed",&whole);
        std::vector<std::string> words;
        std::string low=search;
        _strlwr(low.data());
        std::istringstream in(low);
        for (std::string w;in>>w;) words.push_back(w);
        std::vector<std::vector<std::pair<std::string,std::string>>> lists(groups().size()+1);
        const auto o=own.find(section);
        for (auto& item:s->Data) {
            const std::string key=item.first.size()?item.first.c_str():"",value=item.second.size()?item.second.c_str():"";
            if (key.empty() || key=="class" || whole && (o==own.end() || !o->second.lines.count(key))) continue;
            auto name=label(key)+" "+key;
            _strlwr(name.data());
            if (std::any_of(words.begin(),words.end(),[&](auto& w) { return name.find(w)==std::string::npos; })) continue;
            lists[group(key)].emplace_back(key,value);
        }
        if (ImGui::BeginChild("##properties")) {
            for (int g=0;g<int(lists.size());++g) {
                auto& list=lists[g];
                if (list.empty()) continue;
                auto place=[](const std::string& key) { const auto it=known().find(key); return it==known().end()?1000:it->second.second; };
                std::stable_sort(list.begin(),list.end(),[&](auto& a,auto& b) { return place(a.first)<place(b.first); });
                const char* name=g<int(groups().size())?groups()[g].name:"Other";
                if (!words.empty() || whole) ImGui::SetNextItemOpen(true);
                ImGui::PushID(g);
                if (ImGui::CollapsingHeader(name,g<int(groups().size()) && !groups()[g].keys.empty()?ImGuiTreeNodeFlags_DefaultOpen:0)) rows(list);
                ImGui::PopID();
            }
        }
        ImGui::EndChild();
        if (!wantedBack.empty()) { revert(wantedBack); wantedBack.clear(); }
        if (!next.empty()) {
            const auto to=next;
            next.clear();
            typing.clear();
            if (at(to)) {
                if (returning) way.pop_back(); else way.push_back(section);
                section=to;
                title=to;
            }
        }
    }
    void serve(const nlohmann::json& args,nlohmann::json& reply,std::string& error) {
        auto str=[&](const char* key) { return args.contains(key) && args[key].is_string()?args[key].get<std::string>():std::string(); };
        if (!ready) read();
        const auto name=str("section");
        if (!str("new").empty()) { if (!make(str("new"),name,error)) return; show(str("new")); reply={{"made",section}}; return; }
        if (!show(name)) { error="There is no such section"; return; }
        if (!str("back").empty()) revert(str("back"));
        else if (args.contains("key")) edit(str("key"),utf8(str("value"),CP_UTF8,1251));
        if (!note.empty()) { error=note; return; }
        auto list=nlohmann::json::object();
        const auto only=str("find");
        for (auto& item:at(section)->Data) {
            const std::string key=item.first.size()?item.first.c_str():"";
            if (!only.empty() && key.find(only)==std::string::npos) continue;
            list[key]=utf8(item.second.size()?item.second.c_str():"");
        }
        auto changed=nlohmann::json::object();
        if (own.count(section)) for (auto& [key,l]:own[section].lines) changed[key]=utf8(l.was);
        reply={{"section",section},{"properties",std::move(list)},{"changed_from",std::move(changed)}};
    }
};
}
