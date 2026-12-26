#pragma once
// Tables of the engine and of the pack as sliders: air, clouds, cold, mist, glowing days, smoke, beasts, fighters and the
// habits of people. One window for all, as the project settings of Godot and the data assets of Unreal; what a line means is
// taken from the comments of the table itself. Our own tables go into the running game at once (clair.table), the rest from
// the next start. A set keeps all tables of the look under one name.
#include "GammaPlaces.h"

namespace GammaSDK {
class Tuning {
    using Json=nlohmann::json;
    struct Known { const char *id,*title,*group,*file; bool live; };
    static const std::vector<Known>& known() {
        static const std::vector<Known> all={
            {"clouds","Clouds","Look","gamma_ray\\clouds.ltx",true},{"mist","Mist and rays","Look","gamma_ray\\mist.ltx",true},{"glow","Glowing days","Look","gamma_ray\\glow.ltx",true},
            {"air","Dust, leaves, insects","Look","gamma_ray\\air.ltx",true},{"smoke","Smoke","Look","gamma_ray\\smoke.ltx",true},{"cold","Cold, snow, frost","Look","gamma_ray\\cold.ltx",true},{"rays","Ray and path tracing","Look","gamma_ray\\rays.ltx",true},
            {"people","Experience of fighters","People","gamma_ray\\people.ltx",true},{"danger","What alarms them","People","ai_tweaks\\xr_danger.ltx",false},
            {"combat","When they stop fighting","People","ai_tweaks\\xr_combat_ignore.ltx",false},{"covers","Smart covers","People","ai_tweaks\\axr_smartcover.ltx",false},
            {"grenades","Grenades","People","ai_tweaks\\rx_gl.ltx",false},{"friendly","Friends in the line of fire","People","ai_tweaks\\rx_ff.ltx",false},
            {"wounded","Help for the wounded","People","ai_tweaks\\xr_help_wounded.ltx",false},{"finish","Finishing off the wounded","People","ai_tweaks\\xrs_kill_wounded.ltx",false},
            {"medkit","Healing themselves","People","ai_tweaks\\xr_eat_medkit.ltx",false},{"jam","Jammed weapons","People","ai_tweaks\\xr_weapon_jam.ltx",false},
            {"bodies","Searching bodies","People","ai_tweaks\\xr_corpse_detection.ltx",false},{"gather","Picking up things","People","ai_tweaks\\xr_gather_items.ltx",false},
            {"companions","Companions","People","ai_tweaks\\axr_companions.ltx",false},
            {"coop","Playing with friends","Game","gamma_ray\\coop.ltx",true},{"match","Match of two sides","Game","gamma_ray\\match.ltx",true},{"maps","Maps for new worlds","Game","gamma_ray\\maps.ltx",true},{"life","Life without the player","Zone","gamma_ray\\life.ltx",true},{"gore","Limbs that come off","Zone","gamma_ray\\gore.ltx",true},{"beasts","Strength and hunts of beasts","Zone","gamma_ray\\beasts.ltx",true},{"relations","Relations that change in play","Zone","plugins\\dynamic_faction_relations.ltx",false},
            {"travel","Where squads travel","Zone","ai_tweaks\\simulation_objects.ltx",false}};
        return all;
    }
    // A line keeps everything around the value, so the table stays as its author wrote it
    struct Line { std::string before,value,after,section,key,tip; std::vector<std::string> parts; bool has=false; };
    struct Table { const Known* is=nullptr; std::vector<Line> lines; bool read=false,there=false; };
    std::vector<Table> all;
    int chosen=0;
    char search[64]{},typed[64]{};
    std::string note,first,typing,wanted;
    char text[512]{};
    bool front=false;
    std::set<int> late; // go into the game
    ULONGLONG sent=0;
    DWORD knows=0;

    static fs::path configs() { std::error_code ec; return fs::current_path(ec)/"gamedata"/"configs"; }
    static fs::path own(const Known& k) { return configs()/fs::path(k.file); }
    static std::string trim(const std::string& s) { const auto a=s.find_first_not_of(" \t\r\n"),b=s.find_last_not_of(" \t\r\n"); return a==std::string::npos?"":s.substr(a,b-a+1); }
    static std::vector<std::string> cut(const std::string& s) { std::vector<std::string> out; std::istringstream in(s); for (std::string one;std::getline(in,one,',');) out.push_back(trim(one)); return out; }
    static std::string source(const Known& k) {
        if (const auto mine=BP::contents(own(k));!mine.empty()) return mine;
        string_path path;
        FS.update_path(path,"$game_config$",k.file);
        auto* in=FS.exist(path)?FS.r_open(path):nullptr;
        if (!in) { // the technologies of the engine bring their tables themselves
            if (!k.live || !FS.path_exist("$gre_world$")) return {};
            FS.update_path(path,"$gre_world$","..\\gamedata\\configs\\");
            return BP::contents(fs::path(path)/k.file);
        }
        std::string out(static_cast<const char*>(in->pointer()),in->length());
        FS.r_close(in);
        return out;
    }
    static void parse(Table& t,const std::string& body) {
        t.lines.clear();
        std::istringstream in(body);
        std::string section,above;
        std::vector<std::string> names;
        std::map<std::string,std::string> words; // "; amount   how many" at the top of a table
        for (std::string raw;std::getline(in,raw);) {
            if (!raw.empty() && raw.back()=='\r') raw.pop_back();
            Line l;
            l.before=raw;
            const auto whole=trim(raw);
            if (whole.empty()) { above.clear(); }
            else if (whole[0]==';') {
                if (!t.lines.empty() && t.lines.back().has) above.clear(); // words about the keys that follow, not about those before
                auto told=whole;
                told.erase(0,told.find_first_not_of("; \t-"));
                const auto gap=told.find("  ");
                if (gap!=std::string::npos && gap && cut(told).size()<3+(gap>40)) for (auto& w:cut(told.substr(0,gap))) if (w.find(' ')==std::string::npos) words[w]=trim(told.substr(gap));
                if (gap!=std::string::npos && told.find(',')<gap) for (auto& w:cut(told.substr(0,gap))) if (w.find(' ')==std::string::npos) words[w]=trim(told.substr(gap));
                above+=(above.empty()?"":"\n")+told;
                if (auto c=cut(told);c.size()>1) names=c;
            } else if (whole[0]=='[') {
                section=whole.substr(1,whole.find(']')-1);
                l.section=section;
                const auto more=whole.find(';');
                l.tip=more!=std::string::npos?trim(whole.substr(more+1)):"";
                above.clear();
            } else {
                auto end=raw.find(';');
                if (end==std::string::npos) end=raw.size();
                const auto eq=raw.find('=');
                l.section=section;
                if (eq!=std::string::npos && eq<end) {
                    l.key=trim(raw.substr(0,eq));
                    auto a=raw.find_first_not_of(" \t",eq+1);
                    if (a==std::string::npos || a>end) a=end;
                    auto b=end;
                    while (b>a && strchr(" \t",raw[b-1])) --b;
                    l.has=true;
                    l.before=raw.substr(0,a); l.value=raw.substr(a,b-a); l.after=raw.substr(b);
                    if (end<raw.size()) l.tip=trim(raw.substr(raw.find_first_not_of("; \t",end)==std::string::npos?raw.size():raw.find_first_not_of("; \t",end)));
                    if (l.tip.empty()) if (const auto w=words.find(l.key);w!=words.end()) l.tip=w->second;
                    if (l.tip.empty() && above.size()<400) l.tip=above;
                    if (const auto n=cut(l.value).size();n>1 && names.size()==n) l.parts=names;
                } else l.key=trim(raw.substr(0,end)); // a list of names, is left alone
            }
            t.lines.push_back(std::move(l));
        }
    }
    static std::string pack(const Table& t) { std::string out; for (auto& l:t.lines) out+=l.before+(l.has?l.value+l.after:"")+"\r\n"; return out; }
    void begin() { if (all.empty()) for (auto& k:known()) all.push_back({&k}); }
    Table& at(int i) {
        begin();
        auto& t=all[i];
        if (!t.read) { t.read=true; const auto body=source(*t.is); t.there=!body.empty(); parse(t,body); }
        return t;
    }
    static bool put(const fs::path& to,const std::string& body) {
        std::error_code ec;
        fs::create_directories(to.parent_path(),ec);
        CMemoryWriter out;
        out.w(body.data(),u32(body.size()));
        out.save_to(to.string().c_str());
        return BP::contents(to)==body;
    }
    static fs::path sets() { return configs()/"clair"/"looks"; }
    void write(int i) {
        // What it was before the first change stays as the set Original
        if (std::error_code ec;all[i].is->live && !fs::exists(own(*all[i].is),ec)) {
            const auto keep=sets()/"Original"/(std::string(all[i].is->id)+".ltx");
            if (!fs::exists(keep,ec)) put(keep,source(*all[i].is));
        }
        if (!put(own(*all[i].is),pack(all[i]))) note=std::string(all[i].is->file)+" can not be written";
    }
    void set(int i,const std::string& body) { at(i); parse(all[i],body); write(i); late.insert(i); chosen=i; front=true; }
    void record(int i,const std::string& old,int field=0,bool drag=false) {
        const auto now=pack(all[i]);
        late.insert(i);
        if (now==old) return;
        note.clear();
        history.edit(this,i*100000+field,old,now,[this,i](const std::string& t) { set(i,t); },drag,History::Kind::Property);
        write(i);
    }
    void talk() {
        if (!stage.link.open()) { knows=0; return; }
        const auto t=GetTickCount64();
        if (knows!=stage.process) { late.clear(); if (GameView::live()) knows=stage.process; return; } // it has read the files itself
        if (late.empty() || t-sent<60) return;
        sent=t;
        for (int i:late) if (all[i].is->live) stage.link.run("clair.table(\""+std::string(all[i].is->id)+"\",[==["+pack(all[i])+"]==])",[](bool,const std::string&) {});
        late.clear();
    }
    static bool numbers(const std::string& s,std::vector<float>& out) {
        for (auto& one:cut(s)) { char* end; if (one.empty()) return false; const float v=strtof(one.c_str(),&end); if (*end) return false; out.push_back(v); }
        return !out.empty() && out.size()<9;
    }
    static std::string print(float v) { char s[32]; snprintf(s,sizeof(s),fabsf(v)<.001f?"%.6f":"%.4g",v); if (fabsf(v)>=1000) snprintf(s,sizeof(s),"%.0f",v); std::string out=s; if (out.find('.')!=std::string::npos) { while (out.back()=='0') out.pop_back(); if (out.back()=='.') out.pop_back(); } return out.empty() || out=="-0"?"0":out; }
    static std::string human(const std::string& key) { return Properties::human(key); }
    void row(int i,int n) {
        auto& l=all[i].lines[n];
        ImGui::PushID(n);
        ImGui::TableNextRow();
        ImGui::TableNextColumn();
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(human(l.key).c_str());
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s%s%s",l.key.c_str(),l.tip.empty()?"":"\n",Properties::read8(l.tip).c_str());
        ImGui::TableNextColumn();
        const bool on=l.value=="true" || l.value=="on",off=l.value=="false" || l.value=="off";
        std::vector<float> v;
        if (on || off) {
            bool now=on;
            if (ImGui::Checkbox("##v",&now)) { const auto old=pack(all[i]); l.value=l.value[0]=='o'?(now?"on":"off"):(now?"true":"false"); record(i,old); }
        } else if (numbers(l.value,v)) {
            const float wide=(ImGui::GetContentRegionAvail().x-4*(v.size()-1))/v.size();
            const bool colour=v.size()==3 && !strcmp(all[i].is->id,"glow");
            float biggest=0;
            for (float x:v) biggest=std::max(biggest,fabsf(x));
            for (size_t k=0;k<v.size();++k) {
                if (k) ImGui::SameLine(0,4);
                ImGui::PushID(int(k));
                ImGui::SetNextItemWidth(wide-(colour && k==2?ImGui::GetFrameHeight()+4:0));
                const float was=v[k],step=std::max(.0001f,(fabsf(v[k])>0?fabsf(v[k]):biggest>0?biggest:1.f)*.004f);
                const bool moved=ImGui::DragFloat("##n",&v[k],step,0,0,print(v[k]).c_str());
                if (ImGui::IsItemActivated()) first=pack(all[i]);
                if (moved && v[k]!=was) {
                    if (was>=0 && v[k]<0 && was!=0) v[k]=0; // few numbers mean something below zero
                    std::string out;
                    for (float x:v) out+=(out.empty()?"":", ")+print(x);
                    l.value=out;
                    late.insert(i);
                }
                if (ImGui::IsItemDeactivatedAfterEdit()) record(i,first);
                if (ImGui::IsItemHovered() && k<l.parts.size()) ImGui::SetTooltip("%s",Properties::read8(l.parts[k]).c_str());
                ImGui::PopID();
            }
            if (colour) {
                ImGui::SameLine(0,4);
                float c[3]={v[0],v[1],v[2]};
                const float top=std::max({1.f,c[0],c[1],c[2]});
                ImGui::ColorButton("##c",ImVec4(c[0]/top,c[1]/top,c[2]/top,1),ImGuiColorEditFlags_NoTooltip,ImVec2(ImGui::GetFrameHeight(),ImGui::GetFrameHeight()));
            }
        } else {
            char still[sizeof(text)];
            const auto id=std::to_string(i)+"/"+std::to_string(n);
            if (typing!=id) strncpy_s(still,Properties::read8(l.value).c_str(),_TRUNCATE);
            char* buffer=typing==id?text:still;
            ImGui::SetNextItemWidth(-1);
            ImGui::InputText("##v",buffer,sizeof(text));
            if (ImGui::IsItemActivated()) { typing=id; memcpy(text,buffer,sizeof(text)); }
            if (ImGui::IsItemDeactivated()) {
                if (ImGui::IsItemDeactivatedAfterEdit() && !strchr(buffer,';')) { const auto old=pack(all[i]); l.value=trim(Properties::write8(buffer)); record(i,old); }
                if (typing==id) typing.clear();
            }
        }
        ImGui::PopID();
    }
    std::vector<std::string> looks() const {
        std::vector<std::string> out;
        std::error_code ec;
        for (auto it=fs::directory_iterator(sets(),ec);!ec && it!=fs::directory_iterator();it.increment(ec)) if (it->is_directory(ec)) out.push_back(it->path().filename().string());
        return out;
    }
    static bool good(const std::string& s) { return !s.empty() && s.size()<40 && s.front()!=' ' && s.back()!=' ' && std::all_of(s.begin(),s.end(),[](unsigned char c){ return c<128 && (isalnum(c) || c==' ' || c=='_' || c=='-'); }); }
    std::string all_looks() { std::string out; begin(); for (int i=0;i<int(all.size());++i) if (all[i].is->live) out+=pack(at(i))+'\1'; return out; }
    void give(const std::string& packed) {
        std::istringstream in(packed);
        std::string one;
        for (int i=0;i<int(all.size());++i) if (all[i].is->live && std::getline(in,one,'\1')) if (at(i);pack(all[i])!=one) { parse(all[i],one); if (all[i].there) write(i); late.insert(i); }
    }
    bool keep(const std::string& name) {
        if (!good(name)) { note="Latin letters, digits and spaces make a name"; return false; }
        begin();
        for (int i=0;i<int(all.size());++i) if (all[i].is->live && at(i).there && !put(sets()/name/(std::string(all[i].is->id)+".ltx"),pack(all[i]))) { note="The set can not be written"; return false; }
        note="Kept as "+name;
        return true;
    }
    bool take(const std::string& name) {
        std::error_code ec;
        if (!good(name) || !fs::is_directory(sets()/name,ec)) { note="There is no such set"; return false; }
        const auto old=all_looks();
        for (int i=0;i<int(all.size());++i) if (all[i].is->live) if (const auto body=BP::contents(sets()/name/(std::string(all[i].is->id)+".ltx"));!body.empty()) { at(i); parse(all[i],body); all[i].there=true; }
        const auto now=all_looks();
        if (now!=old) {
            history.edit(this,-1,old,now,[this](const std::string& t) { give(t); front=true; },false,History::Kind::Property);
            for (int i=0;i<int(all.size());++i) if (all[i].is->live && all[i].there) { write(i); late.insert(i); }
        }
        note="This is "+name;
        return true;
    }
    void list() {
        const char* group="";
        for (int i=0;i<int(all.size());++i) {
            if (strcmp(group,all[i].is->group)) { group=all[i].is->group; ImGui::SeparatorText(group); }
            if (!at(i).there) continue;
            if (ImGui::Selectable(all[i].is->title,chosen==i)) { chosen=i; typing.clear(); }
        }
    }
    void bar() {
        ImGui::SetNextItemWidth(160);
        if (ImGui::BeginCombo("##look","Sets",ImGuiComboFlags_HeightLarge)) {
            for (auto& name:looks()) if (ImGui::Selectable(name.c_str())) take(name);
            ImGui::Separator();
            ImGui::SetNextItemWidth(150);
            if (ImGui::InputTextWithHint("##new","keep this as",typed,sizeof(typed),ImGuiInputTextFlags_EnterReturnsTrue) && keep(typed)) { typed[0]=0; ImGui::CloseCurrentPopup(); }
            ImGui::EndCombo();
        }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("A set keeps the whole look, the fighters and the beasts. Original is what was before your first change");
        ImGui::SameLine();
        ImGui::SetNextItemWidth(170);
        ImGui::InputTextWithHint("##find","find",search,sizeof(search));
        ImGui::SameLine();
        ImGui::AlignTextToFramePadding();
        if (!note.empty()) ImGui::TextColored(ink(ImVec4(1,.72f,.4f,1)),"%s",note.c_str());
        else ImGui::TextDisabled(!all[chosen].is->live?"Works from the next start of the game":stage.link.open()?"Every change is seen at once":"Start the game to see the changes");
    }
    void body() {
        auto& t=at(chosen);
        if (!t.there) { ImGui::TextDisabled("This game has no such table"); return; }
        std::string low=search;
        _strlwr(low.data());
        bool open=true,table=false;
        std::string shown;
        for (int n=0;n<int(t.lines.size());++n) {
            const auto& l=t.lines[n];
            if (!l.has) continue;
            auto name=l.section+" "+l.key+" "+human(l.key);
            _strlwr(name.data());
            if (!low.empty() && name.find(low)==std::string::npos) continue;
            if (l.section!=shown) {
                if (table) { ImGui::EndTable(); table=false; }
                shown=l.section;
                std::string tip;
                for (auto& s:t.lines) if (!s.has && s.key.empty() && s.section==shown) tip=s.tip;
                if (!low.empty()) ImGui::SetNextItemOpen(true);
                open=ImGui::CollapsingHeader((human(shown)+"##"+shown).c_str(),ImGuiTreeNodeFlags_DefaultOpen);
                if (!tip.empty() && ImGui::IsItemHovered()) ImGui::SetTooltip("%s",Properties::read8(tip).c_str());
                if (open) table=ImGui::BeginTable("##rows",2,ImGuiTableFlags_SizingStretchProp);
                if (table) { ImGui::TableSetupColumn("##k",ImGuiTableColumnFlags_WidthStretch,.34f); ImGui::TableSetupColumn("##v",ImGuiTableColumnFlags_WidthStretch,.66f); }
            }
            if (table) row(chosen,n);
        }
        if (table) ImGui::EndTable();
    }
public:
    static Tuning& get() { static Tuning one; return one; }
    void open(const char* id) { begin(); for (int i=0;i<int(all.size());++i) if (!strcmp(all[i].is->id,id)) { chosen=i; front=true; } }
    void draw() {
        begin();
        panelOwners.insert(this);
        talk();
        if (auto* beside=ImGui::FindWindowByName("Timeline")) if (beside->DockId) ImGui::SetNextWindowDockID(beside->DockId,ImGuiCond_FirstUseEver);
        if (front) { front=false; ImGui::SetNextWindowFocus(); }
        if (ImGui::Begin("Tuning")) {
            bar();
            if (ImGui::BeginChild("##tables",ImVec2(230,0))) list();
            ImGui::EndChild();
            ImGui::SameLine();
            if (ImGui::BeginChild("##table")) body();
            ImGui::EndChild();
        }
        ImGui::End();
    }
    // {} tells the tables and sets; {"table":"mist"} its values; with "values":{"mist":{"low":0.03}} changes them; {"keep":"name"}, {"set":"name"}
    Json serve(const Json& a,std::string& error) {
        begin();
        auto str=[&](const char* k) { return a.contains(k) && a[k].is_string()?a[k].get<std::string>():std::string(); };
        if (a.value("show",Json(false))==Json(true)) front=true;
        if (!str("keep").empty()) { if (!keep(str("keep"))) error=note; return {{"kept",str("keep")}}; }
        if (!str("set").empty()) { if (!take(str("set"))) error=note; return {{"set",str("set")}}; }
        if (str("table").empty()) {
            Json out={{"tables",Json::array()},{"sets",looks()}};
            for (int i=0;i<int(all.size());++i) if (at(i).there) out["tables"].push_back({{"table",all[i].is->id},{"title",all[i].is->title},{"group",all[i].is->group},{"seen_at_once",all[i].is->live}});
            return out;
        }
        int i=0;
        while (i<int(all.size()) && str("table")!=all[i].is->id) ++i;
        if (i==int(all.size()) || !at(i).there) { error="There is no such table"; return {}; }
        chosen=i;
        auto& t=all[i];
        if (a.contains("values")) {
            const auto old=pack(t);
            if (!a["values"].is_object()) error="values is {section: {line: value}}";
            else for (auto& [section,keys]:a["values"].items()) {
                if (!keys.is_object()) { error="values is {section: {line: value}}"; break; }
                for (auto& [key,v]:keys.items()) {
                    auto l=std::find_if(t.lines.begin(),t.lines.end(),[&](auto& x) { return x.has && x.section==section && x.key==key; });
                    if (l==t.lines.end()) { error="There is no "+section+" / "+key; break; }
                    std::string to;
                    if (v.is_array()) { for (auto& x:v) to+=(to.empty()?"":", ")+(x.is_number()?print(x.get<float>()):x.is_string()?x.get<std::string>():""); }
                    else to=v.is_number()?print(v.get<float>()):v.is_boolean()?(v.get<bool>()?"true":"false"):v.is_string()?v.get<std::string>():"";
                    std::vector<float> x,y;
                    const bool was=numbers(l->value,x);
                    if (to.find_first_of(";\r\n[]")!=std::string::npos || (was && (!numbers(to,y) || y.size()!=x.size()))) { error=section+" / "+key+" has "+std::to_string(x.size())+" numbers"; break; }
                    l->value=Properties::write8(to);
                }
                if (!error.empty()) break;
            }
            if (!error.empty()) { parse(t,old); return {}; }
            record(i,old);
        }
        Json out={{"table",t.is->id},{"values",Json::object()},{"about",Json::object()}};
        for (auto& l:t.lines) if (l.has) { out["values"][l.section][l.key]=Properties::read8(l.value); if (!l.tip.empty()) out["about"][l.section+" / "+l.key]=Properties::read8(l.tip); }
        return out;
    }
};
inline Bridge::Task Bridge::tuningTask(const Json& args) { return [args](Json& reply,std::string& error) { reply=Tuning::get().serve(args,error); return true; }; }
inline const bool tuningPanel=[] { drawPanels.push_back([] { Tuning::get().draw(); }); return true; }();
}
