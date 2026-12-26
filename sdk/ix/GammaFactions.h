#pragma once
// Factions and what they think of each other: a table of colours, as the matrix of physics layers in Unity and Godot, where
// a cell is clicked. It lies over the settings of the game like every property (GammaProperties.h), in a running game the
// change works at once. A new faction starts as a likeness of another one, with its squads; sdk/world/scripts are not needed,
// the small script that makes the pack know it goes into the project.
#include "GammaTuning.h"

namespace GammaSDK {
class Factions {
    using Json=nlohmann::json;
    static constexpr const char *book="communities_relations",*rules="game_relations";
    struct Name { const char *id,*title; };
    static std::string title(const std::string& id) {
        static const Name names[]={{"stalker","Loners"},{"bandit","Bandits"},{"dolg","Duty"},{"freedom","Freedom"},{"csky","Clear Sky"},{"killer","Mercenaries"},{"army","Military"},{"ecolog","Ecologists"},
            {"monolith","Monolith"},{"renegade","Renegades"},{"greh","Sin"},{"isg","UNISG"},{"zombied","Zombified"},{"monster","Beasts"},{"trader","Traders"},{"actor","Player"},{"army_npc","Military of the plot"},
            {"greh_npc","Sin of the plot"},{"arena_enemy","Arena"}};
        if (!id.compare(0,6,"actor_")) return "Player, "+title(id.substr(6));
        for (auto& n:names) if (id==n.id) return n.title;
        return Properties::human(id);
    }
    std::vector<std::string> all; // in the order of the columns
    std::map<std::string,std::vector<int>> table;
    ULONGLONG readAt=0;
    int from=-1,to=-1,level=0;
    bool both=true,player=true,plot=false,front=false;
    std::string chosen="stalker",note;
    char typed[32]{},called[64]{};

    static std::vector<std::string> cut(const std::string& s) { std::vector<std::string> out; std::istringstream in(s); for (std::string one;std::getline(in,one,',');) { one.erase(0,one.find_first_not_of(" \t")); one.erase(one.find_last_not_of(" \t")+1); if (!one.empty()) out.push_back(one); } return out; }
    void read() {
        const auto t=GetTickCount64();
        if (!all.empty() && t-readAt<500) return;
        readAt=t;
        all.clear(); table.clear();
        auto& p=Properties::get();
        const auto list=cut(p.value(rules,"communities"));
        for (size_t i=0;i+1<list.size();i+=2) all.push_back(list[i]);
        for (auto& name:all) { auto& row=table[name]; for (auto& n:cut(p.value(book,name))) row.push_back(atoi(n.c_str())); row.resize(all.size()); }
    }
    int index(const std::string& id) const { const auto it=std::find(all.begin(),all.end(),id); return it==all.end()?-1:int(it-all.begin()); }
    static std::string pack(const std::vector<int>& row) { std::string out; for (int n:row) out+=(out.empty()?"":", ")+std::to_string(n); return out; }
    static bool usual(const std::string& id) { return id.compare(0,5,"actor") && id!="army_npc" && id!="greh_npc" && id!="arena_enemy"; }
    // All pairs that follow from one: the other way round and the player of that faction
    void put(const std::string& a,const std::string& b,int value,bool drag=false) {
        read();
        value=std::clamp(value,-5000,5000);
        std::set<std::string> rows;
        std::vector<std::pair<std::string,std::string>> pairs;
        auto one=[&](const std::string& x,const std::string& y) { const int i=index(x),k=index(y); if (i<0 || k<0) return; table[x][k]=value; rows.insert(x); pairs.push_back({x,y}); };
        auto two=[&](const std::string& x,const std::string& y) { one(x,y); if (both) one(y,x); };
        two(a,b);
        if (player && usual(a) && usual(b)) { two("actor_"+a,b); if (a!=b) two(a,"actor_"+b); }
        std::vector<Properties::Change> changes;
        for (auto& r:rows) changes.push_back({book,r,pack(table[r])});
        panelOwners.insert(this);
        Properties::get().change(this,1000+index(a)*100+index(b),changes,drag,[this] { readAt=0; front=true; live(); });
        for (auto& [x,y]:pairs) GameView::tell("relation_registry.set_community_relation(\""+x+"\",\""+y+"\","+std::to_string(value)+")");
    }
    void live() { // after undo the whole table goes into the game
        read();
        std::string code;
        for (auto& a:all) for (size_t k=0;k<all.size();++k) code+="r(\""+a+"\",\""+all[k]+"\","+std::to_string(table[a][k])+")\n";
        GameView::tell("(function() local r=relation_registry.set_community_relation "+code+" return 'true' end)()");
    }
    static ImVec4 colour(int v) { const float k=std::clamp(fabsf(float(v))/1000,0.f,1.f); return v<=-1000?ImVec4(.72f,.25f,.22f,1):v>=1000?ImVec4(.22f,.62f,.32f,1):v<0?ImVec4(.45f,.38f-.1f*k,.32f-.1f*k,1):v>0?ImVec4(.34f-.1f*k,.45f+.08f*k,.36f-.05f*k,1):ImVec4(.45f,.45f,.47f,.55f); }
    static const char* word(int v) { return v<=-1000?"enemies":v>=1000?"friends":v>0?"neutral, warm":v<0?"neutral, cold":"neutral"; }
    std::vector<std::string> squads(const std::string& id) const { return Properties::get().having("faction",id,"_squad"); }

    void matrix() {
        std::vector<int> shown;
        for (int i=0;i<int(all.size());++i) if (plot || usual(all[i])) shown.push_back(i);
        const float cell=ImGui::GetFrameHeight(),left=150;
        auto* draw=ImGui::GetWindowDrawList();
        const auto o=ImGui::GetCursorScreenPos();
        const float top=86;
        const auto ink_=ImGui::GetColorU32(ImGuiCol_Text);
        for (size_t c=0;c<shown.size();++c) { // the names of the columns stand upright
            const auto name=title(all[shown[c]]);
            const auto size=ImGui::CalcTextSize(name.c_str());
            const int first=draw->VtxBuffer.Size;
            const ImVec2 at(o.x+left+c*cell+(cell-size.y)/2,o.y+top-6);
            draw->AddText(at,ink_,name.size()>14?name.substr(0,13).c_str():name.c_str());
            for (int v=first;v<draw->VtxBuffer.Size;++v) { auto& p=draw->VtxBuffer[v].pos; const float x=p.x-at.x,y=p.y-at.y; p=ImVec2(at.x+y,at.y-x); }
        }
        for (size_t r=0;r<shown.size();++r) {
            const auto& a=all[shown[r]];
            ImGui::PushID(int(r));
            ImGui::SetCursorScreenPos(ImVec2(o.x,o.y+top+r*cell));
            if (ImGui::Selectable(title(a).c_str(),chosen==a,0,ImVec2(left-6,cell-2))) chosen=a;
            for (size_t c=0;c<shown.size();++c) {
                const auto& b=all[shown[c]];
                const ImVec2 at(o.x+left+c*cell,o.y+top+r*cell);
                ImGui::SetCursorScreenPos(at);
                ImGui::PushID(int(c));
                if (ImGui::InvisibleButton("##c",ImVec2(cell,cell))) { from=shown[r]; to=shown[c]; level=table[a][to]; ImGui::OpenPopup("##pair"); }
                const int v=table[a][shown[c]];
                draw->AddRectFilled(ImVec2(at.x+1,at.y+1),ImVec2(at.x+cell-1,at.y+cell-1),ImGui::GetColorU32(colour(v)),3);
                if (ImGui::IsItemHovered()) { draw->AddRect(at,ImVec2(at.x+cell,at.y+cell),ink_,3); ImGui::SetTooltip("%s to %s: %s, %d",title(a).c_str(),title(b).c_str(),word(v),v); }
                if (ImGui::BeginPopup("##pair")) {
                    ImGui::Text("%s and %s",title(a).c_str(),title(b).c_str());
                    if (ImGui::Button("Enemies")) { put(a,b,-2000); level=-2000; }
                    ImGui::SameLine();
                    if (ImGui::Button("Neutral")) { put(a,b,0); level=0; }
                    ImGui::SameLine();
                    if (ImGui::Button("Friends")) { put(a,b,2000); level=2000; }
                    ImGui::SetNextItemWidth(220);
                    ImGui::SliderInt("##level",&level,-2000,2000);
                    if (ImGui::IsItemDeactivatedAfterEdit()) put(a,b,level);
                    ImGui::Checkbox("Both ways",&both);
                    ImGui::Checkbox("Also the player of this faction",&player);
                    ImGui::EndPopup();
                }
                ImGui::PopID();
            }
            ImGui::PopID();
        }
        ImGui::SetCursorScreenPos(ImVec2(o.x,o.y+top+shown.size()*cell+4));
        ImGui::Dummy(ImVec2(left+shown.size()*cell,1));
    }
    void ranks() {
        ImGui::SeparatorText("Experience");
        static const char* names[]={"Novice","Trainee","Experienced","Professional","Veteran","Expert","Master"};
        auto list=cut(Properties::get().value(rules,"rating"));
        if (list.size()<14) return;
        for (int i=0;i<7;++i) {
            int v=atoi(list[i*2+1].c_str());
            ImGui::PushID(i);
            ImGui::SetNextItemWidth(110);
            if (ImGui::InputInt((std::string(names[i])+" up to").c_str(),&v,0,0,ImGuiInputTextFlags_EnterReturnsTrue) || ImGui::IsItemDeactivatedAfterEdit()) rank(i,v);
            ImGui::PopID();
        }
        if (ImGui::Button("What experience gives")) Tuning::get().open("people");
        ImGui::SameLine();
        if (ImGui::Button("How relations change in play")) Tuning::get().open("relations");
    }
    bool rank(int i,int value) {
        auto list=cut(Properties::get().value(rules,"rating")),words=cut(Properties::get().value(rules,"rating_names"));
        if (i<0 || i>6 || list.size()<14) return false;
        if ((i && value<=atoi(list[i*2-1].c_str())) || (i<6 && value>=atoi(list[i*2+3].c_str())) || value<1) { note="A rank ends after the one before it and before the next one"; return false; }
        note.clear();
        auto all_=[&](std::vector<std::string> l) { l[i*2+1]=std::to_string(value); std::string out; for (auto& s:l) out+=(out.empty()?"":", ")+s; return out; };
        std::vector<Properties::Change> c={{rules,"rating",all_(list)}};
        if (words.size()>=14) c.push_back({rules,"rating_names",all_(words)});
        panelOwners.insert(this);
        Properties::get().change(this,1+i,c,false,[this] { front=true; });
        return true;
    }
    void side() {
        if (index(chosen)<0) return;
        ImGui::SeparatorText(title(chosen).c_str());
        int friends=0,enemies=0;
        for (size_t k=0;k<all.size();++k) if (usual(all[k]) && all[k]!=chosen) { const int v=table[chosen][k]; friends+=v>=1000; enemies+=v<=-1000; }
        ImGui::Text("%d friends, %d enemies",friends,enemies);
        const auto mine=squads(chosen);
        ImGui::Text("%d squads",int(mine.size()));
        if (ImGui::BeginChild("##squads",ImVec2(0,150),ImGuiChildFlags_Border)) for (auto& s:mine) if (ImGui::Selectable(s.c_str())) { if (Properties::get().show(s)) Workspace::get().showThing(); }
        ImGui::EndChild();
        ImGui::SetNextItemWidth(130);
        ImGui::InputTextWithHint("##id","rangers",typed,sizeof(typed));
        ImGui::SameLine();
        ImGui::SetNextItemWidth(130);
        ImGui::InputTextWithHint("##called","Rangers",called,sizeof(called));
        if (ImGui::Button("New faction like this") && make(typed,chosen,called)) { typed[0]=called[0]=0; }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("A name of small Latin letters and the name that people read. It gets the relations and copies of the squads");
    }
    static const char* script() { return R"lua(-- Factions that were made in the editor: the pack counts them among its own and their squads wear the name
local names = {}
local function is_new(name) return names[name] end

local function known()
	local ini = ini_file("clair\\factions.ltx")
	if not ini:section_exist("factions") then return end
	for i = 0, ini:line_count("factions") - 1 do
		local _, name = ini:r_line("factions", i, "", "")
		names[name] = true
		local function add(list, one)
			for _, n in ipairs(list) do if n == one then return end end
			list[#list + 1] = one
		end
		add(game_relations.factions_table, name)
		add(game_relations.factions_table_all, name)
	end
end

local function born(npc)
	local squad = get_object_squad(npc)
	local side = squad and squad.player_id
	if side and is_new(side) and npc:character_community() ~= side then npc:set_character_community(side, 0, 0) end
end

function on_game_start()
	known()
	if next(names) then RegisterScriptCallback("npc_on_net_spawn", born) end
end
)lua"; }
    static void file(const fs::path& to,const std::string& body) { std::error_code ec; fs::create_directories(to.parent_path(),ec); CMemoryWriter out; out.w(body.data(),u32(body.size())); out.save_to(to.string().c_str()); }
public:
    static Factions& get() { static Factions one; return one; }
    bool make(const std::string& id,const std::string& like,std::string name) {
        read();
        if (id.empty() || id.size()>24 || !isalpha((unsigned char)id[0]) || id.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789_")!=std::string::npos) { note="Small Latin letters, digits and _ make a name"; return false; }
        const int parent=index(like);
        if (index(id)>=0 || parent<0 || !usual(like)) { note=index(id)>=0?"There is already "+id:"There is no "+like; return false; }
        if (name.empty()) name=Properties::human(id);
        if (name.find_first_of("<>&\"")!=std::string::npos) { note="The name can not have < > & in it"; return false; }
        auto& p=Properties::get();
        auto list=cut(p.value(rules,"communities"));
        int last=0;
        for (size_t i=1;i<list.size();i+=2) last=std::max(last,atoi(list[i].c_str()));
        std::string who;
        for (auto& s:list) who+=(who.empty()?"":", ")+s;
        std::vector<Properties::Change> c={{rules,"communities",who+", "+id+", "+std::to_string(last+1)}};
        for (auto& a:all) { auto row=table[a]; row.push_back(a==like?1000:row[parent]); c.push_back({book,a,pack(row)}); }
        auto row=table[like];
        row[parent]=1000;
        row.push_back(table[like][parent]);
        c.push_back({book,id,pack(row)});
        for (auto* also:{"communities_sympathy"}) if (const auto v=p.value(also,like);!v.empty()) c.push_back({also,id,v});
        const auto old=squads(like);
        p.change(nullptr,0,c,false,{});
        std::vector<std::pair<std::string,std::string>> copies;
        for (auto& s:old) { // duty_sim_squad_novice becomes rangers_sim_squad_novice, the squads of the plot stay alone
            const auto at=s.find("_sim_squad_");
            if (at==std::string::npos) continue;
            copies.push_back({id+s.substr(at),s});
        }
        const int made=p.copies(copies,"faction",id);
        std::error_code ec;
        const auto root=fs::current_path(ec)/"gamedata";
        auto book_=BP::contents(root/"configs"/"clair"/"factions.ltx");
        if (book_.empty()) book_="; Factions that were made in the editor\r\n[factions]\r\n";
        const auto xml=root/"configs"/"text"/"eng"/"st_clair_factions.xml";
        auto words=BP::contents(xml);
        if (words.empty()) words="<?xml version=\"1.0\" encoding=\"windows-1251\"?>\r\n<string_table>\r\n</string_table>\r\n";
        const auto read_=Properties::write8(name);
        std::string more;
        for (auto& key:{id,"st_faction_"+id,"actor_"+id}) more+="\t<string id=\""+key+"\"><text>"+read_+"</text></string>\r\n";
        words.insert(words.rfind("</string_table>"),more);
        file(root/"configs"/"clair"/"factions.ltx",book_+id+" = "+std::to_string(last+1)+"\r\n");
        for (auto* tongue:{"eng","rus"}) file(root/"configs"/"text"/tongue/"st_clair_factions.xml",words);
        file(root/"scripts"/"clair_factions.script",script());
        p.finish();
        readAt=0;
        chosen=id;
        note=title(id)+" is ready with "+std::to_string(made)+" squads"+(stage.link.open()?", start the game again":"");
        return true;
    }
    void draw() {
        if (auto* beside=ImGui::FindWindowByName("Timeline")) if (beside->DockId) ImGui::SetNextWindowDockID(beside->DockId,ImGuiCond_FirstUseEver);
        if (front) { front=false; ImGui::SetNextWindowFocus(); }
        if (ImGui::Begin("Factions")) {
            read();
            ImGui::Checkbox("Player and the plot",&plot);
            ImGui::SameLine();
            if (!note.empty()) ImGui::TextColored(ink(ImVec4(1,.72f,.4f,1)),"%s",note.c_str());
            else ImGui::TextDisabled(stage.link.open()?"A click on a cell changes it, the game knows at once":"A click on a cell changes it");
            if (all.empty()) ImGui::TextDisabled("This game has no factions");
            else {
                if (ImGui::BeginChild("##matrix",ImVec2(-330,0),0,ImGuiWindowFlags_HorizontalScrollbar)) matrix();
                ImGui::EndChild();
                ImGui::SameLine();
                if (ImGui::BeginChild("##side")) { side(); ranks(); }
                ImGui::EndChild();
            }
        }
        ImGui::End();
    }
    // {} the table; {"a":"dolg","b":"freedom","value":-2000|"enemy"} changes a pair; {"rank":"novice","up_to":4000}; {"new":"rangers","like":"dolg","name":"Rangers"}; {"squads":"dolg"}
    Json serve(const Json& a,std::string& error) {
        readAt=0;
        read();
        auto str=[&](const char* k) { return a.contains(k) && a[k].is_string()?a[k].get<std::string>():std::string(); };
        if (a.value("show",Json(false))==Json(true)) front=true;
        if (!str("new").empty()) { if (!make(str("new"),str("like").empty()?"stalker":str("like"),str("name"))) { error=note; return {}; } return {{"made",str("new")},{"squads",squads(str("new"))},{"note",note}}; }
        if (!str("squads").empty()) return {{"squads",squads(str("squads"))}};
        if (!str("rank").empty()) {
            static const char* names[]={"novice","trainee","experienced","professional","veteran","expert","master"};
            int i=0;
            while (i<7 && str("rank")!=names[i]) ++i;
            if (i==7 || !a.contains("up_to") || !a["up_to"].is_number() || !rank(i,a["up_to"].get<int>())) { error=note.empty()?"rank is novice .. master with up_to":note; return {}; }
        }
        if (!str("a").empty()) {
            if (index(str("a"))<0 || index(str("b"))<0) { error="There is no such faction"; return {}; }
            if (a.contains("value")) {
                const auto w=str("value");
                if (!a["value"].is_number() && w!="enemy" && w!="neutral" && w!="friend") { error="value is enemy, neutral, friend or a number from -2000 to 2000"; return {}; }
                const bool wasBoth=both,wasPlayer=player;
                both=a.value("both_ways",Json(true))!=Json(false);
                player=a.value("player_too",Json(true))!=Json(false);
                put(str("a"),str("b"),w=="enemy"?-2000:w=="friend"?2000:w=="neutral"?0:a["value"].get<int>());
                both=wasBoth; player=wasPlayer;
            }
            return {{"a",str("a")},{"b",str("b")},{"value",table[str("a")][index(str("b"))]},{"back",table[str("b")][index(str("a"))]}};
        }
        Json out={{"factions",Json::array()},{"relations",Json::object()},{"rating",Properties::get().value(rules,"rating")}};
        for (auto& x:all) if (usual(x)) {
            out["factions"].push_back({{"faction",x},{"title",title(x)},{"squads",squads(x).size()}});
            for (size_t k=0;k<all.size();++k) if (usual(all[k]) && table[x][k]) out["relations"][x][all[k]]=table[x][k];
        }
        return out;
    }
};
inline Bridge::Task Bridge::factionsTask(const Json& args) { return [args](Json& reply,std::string& error) { reply=Factions::get().serve(args,error); return true; }; }
inline const bool factionsPanel=[] { drawPanels.push_back([] { Factions::get().draw(); }); return true; }();
}
