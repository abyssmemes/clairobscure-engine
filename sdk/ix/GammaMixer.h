#pragma once
// The mixer of a project, as the audio buses of Godot with the snapshots of Unity: every sound goes through a bus, a bus
// through another one up to the first. Sounds find their bus by their folder, so nothing of the game has to be changed.
// The layout is gamedata/configs/gamma_ray/mixer.ltx, the engine reads the same text (monolith/src/xrSound/GammaMixer.cpp);
// with the running game every change is heard at once and the levels come back.
#include "GammaTimeline.h"

namespace GammaSDK {
class Mixer {
    using Json=nlohmann::json;
    static constexpr float silence=-60;
    struct Look { float volume=0,lows=0,highs=0; bool mute=false; float reverb=0,room=.5f,echo=0,delay=.15f; };
    struct Bus {
        std::string name,into,folders,duck;
        bool music=false,solo=false;
        float duckBy=-12;
        Look own;
        // heard in the game
        float level=0,shown=0,top=0,ducked=1;
        ULONGLONG topAt=0;
    };
    struct Mood { std::string name; std::vector<Look> looks; };
    struct Heard { std::string name,bus; float level=0; ULONGLONG at=0; };
    std::vector<Bus> buses;
    std::vector<Mood> moods;
    std::vector<Heard> heard;
    int chosen=0,mood=-1;
    bool front=false,loaded=false,waiting=false,changed=false,shownNow=false;
    ULONGLONG sent=0,asked=0;
    DWORD told=0; // the game that knows this layout
    std::string note,before;
    char typed[64]{};

    static fs::path file() { std::error_code ec; return fs::current_path(ec)/"gamedata"/"configs"/"gamma_ray"/"mixer.ltx"; }
    Look& look(int bus) { return mood>=0?moods[mood].looks[bus]:buses[bus].own; }
    int find(const std::string& name) const { for (int i=0;i<int(buses.size());++i) if (!_stricmp(buses[i].name.c_str(),name.c_str())) return i; return -1; }
    static bool good(const std::string& name) {
        return !name.empty() && name.size()<32 && name.front()!=' ' && name.back()!=' ' &&
            std::all_of(name.begin(),name.end(),[](unsigned char c){ return c<128 && (isalnum(c) || c==' ' || c=='_' || c=='-'); });
    }
    static std::vector<std::string> split(const std::string& text) {
        std::vector<std::string> out;
        std::istringstream in(text);
        for (std::string one;std::getline(in,one,',');) {
            one.erase(0,one.find_first_not_of(" \t\r\n"));
            one.erase(one.find_last_not_of(" \t\r\n")+1);
            for (auto& c:one) { if (c=='/') c='\\'; c=char(tolower((unsigned char)c)); if (strchr(";[]=\"",c)) c='_'; }
            if (!one.empty() && std::find(out.begin(),out.end(),one)==out.end()) out.push_back(one);
        }
        return out;
    }
    static std::string join(const std::vector<std::string>& list) { std::string out; for (auto& one:list) out+=(out.empty()?"":", ")+one; return out; }

    std::string pack(bool live=false) const {
        std::string out="; Mixer of Clair Obscure, made in the editor\r\n[mixer]\r\nbuses = "+std::to_string(buses.size())+"\r\nmoods = "+std::to_string(moods.size())+"\r\n";
        auto n=[](float v) { char s[32]; snprintf(s,sizeof(s),"%.4g",v); return std::string(s); };
        auto line=[&](const char* key,const std::string& value) { if (!value.empty()) out+=std::string(key)+" = "+value+"\r\n"; };
        for (size_t i=0;i<buses.size();++i) {
            const auto& b=buses[i];
            out+="\r\n[bus_"+std::to_string(i)+"]\r\n";
            line("name",b.name); line("into",b.into); line("folders",b.folders);
            if (b.music) line("music","on");
            if (b.solo && live) line("solo","on"); // only for listening
            line("volume",n(b.own.volume)); line("lows",n(b.own.lows)); line("highs",n(b.own.highs));
            if (b.own.mute) line("mute","on");
            line("reverb",n(b.own.reverb)); line("room",n(b.own.room)); line("echo",n(b.own.echo)); line("delay",n(b.own.delay));
            line("duck",b.duck); line("duck_by",n(b.duckBy));
        }
        for (size_t i=0;i<moods.size();++i) {
            out+="\r\n[mood_"+std::to_string(i)+"]\r\n";
            line("name",moods[i].name);
            for (size_t k=0;k<moods[i].looks.size();++k) {
                const auto& l=moods[i].looks[k];
                line(("look_"+std::to_string(k)).c_str(),n(l.volume)+", "+n(l.lows)+", "+n(l.highs)+", "+(l.mute?"1":"0")+", "+n(l.reverb)+", "+n(l.room)+", "+n(l.echo)+", "+n(l.delay));
            }
        }
        return out;
    }
    bool unpack(const std::string& text) {
        std::map<std::string,std::map<std::string,std::string>> all;
        std::istringstream in(text);
        std::string section;
        auto trim=[](std::string s) { s.erase(0,s.find_first_not_of(" \t\r")); s.erase(s.find_last_not_of(" \t\r")+1); return s; };
        for (std::string line;std::getline(in,line);) {
            line=trim(line.substr(0,line.find(';')));
            if (line.empty()) continue;
            if (line[0]=='[') { section=line.substr(1,line.find(']')-1); continue; }
            const auto eq=line.find('=');
            if (eq!=std::string::npos) all[section][trim(line.substr(0,eq))]=trim(line.substr(eq+1));
        }
        std::vector<Bus> read;
        const int count=atoi(all["mixer"]["buses"].c_str()),count2=atoi(all["mixer"]["moods"].c_str());
        for (int i=0;i<count && i<64;++i) {
            auto& s=all["bus_"+std::to_string(i)];
            Bus b;
            b.name=s["name"];
            if (b.name.empty()) return false;
            if (const int was=find(b.name);was>=0) b=buses[was]; // keeps what is heard
            auto num=[&](const char* key,float otherwise,float low,float high) { return s.count(key)?std::clamp(float(atof(s[key].c_str())),low,high):otherwise; };
            auto flag=[&](const char* key) { return s[key]=="on" || s[key]=="true" || s[key]=="1"; };
            b.into=s["into"]; b.folders=s["folders"]; b.duck=s["duck"];
            b.music=flag("music"); b.duckBy=num("duck_by",-12,silence,0);
            b.own={num("volume",0,silence,6),num("lows",0,silence,0),num("highs",0,silence,0),flag("mute"),num("reverb",0,0,1),num("room",.5f,0,1),num("echo",0,0,1),num("delay",.15f,.01f,.207f)};
            read.push_back(b);
        }
        if (read.empty()) return false;
        std::vector<Mood> readMoods;
        for (int i=0;i<count2 && i<64;++i) {
            auto& s=all["mood_"+std::to_string(i)];
            Mood m{s["name"],{}};
            for (size_t k=0;k<read.size();++k) {
                Look l=read[k].own;
                int mute=l.mute;
                sscanf_s(s["look_"+std::to_string(k)].c_str(),"%f,%f,%f,%d,%f,%f,%f,%f",&l.volume,&l.lows,&l.highs,&mute,&l.reverb,&l.room,&l.echo,&l.delay);
                l.mute=mute!=0;
                m.looks.push_back(l);
            }
            readMoods.push_back(std::move(m));
        }
        buses=std::move(read);
        moods=std::move(readMoods);
        chosen=std::clamp(chosen,0,int(buses.size())-1);
        if (mood>=int(moods.size())) mood=-1;
        return true;
    }
    // What the sounds of the pack ask for. Nothing is written until the author changes something
    void ordinary() {
        buses.clear(); moods.clear(); chosen=0; mood=-1;
        auto add=[&](const char* name,const char* folders,bool music=false) { Bus b; b.name=name; b.folders=folders; b.music=music; if (!buses.empty()) b.into=buses[0].name; buses.push_back(b); };
        add("Master","");
        add("Music","music",true);
        add("Voices","characters_voice");
        add("Weapons","weapons, eft_wp, casings");
        add("Beasts","monsters");
        add("World","ambient, anomaly, nature");
        add("Steps","material, actor");
        add("Interface","interface, device, detectors");
    }
    void load() {
        if (loaded) return;
        loaded=true;
        ordinary();
        if (const auto text=BP::contents(file());!text.empty() && !unpack(text)) note="mixer.ltx can not be read, this is the ordinary layout";
    }
    void write() {
        const auto text=pack();
        std::error_code ec;
        fs::create_directories(file().parent_path(),ec);
        CMemoryWriter out;
        out.w(text.data(),u32(text.size()));
        out.save_to(file().string().c_str());
        if (BP::contents(file())!=text) note="mixer.ltx can not be written";
    }
    void record(const std::string& old) {
        const auto text=pack();
        changed=true;
        if (text==old) return;
        note.clear();
        history.edit(this,0,old,text,[this](const std::string& t) { unpack(t); write(); changed=true; front=true; },false,History::Kind::Property);
        write();
    }
    // The widget before this call: a drag is one step of undo and is heard on the way
    void watch(bool edited) {
        static std::string first;
        static bool moved;
        if (ImGui::IsItemActivated()) { first=before; moved=false; }
        if (edited) { moved=true; changed=true; }
        if (ImGui::IsItemDeactivated() && moved) { moved=false; record(first); }
    }

    void talk() {
        if (!stage.link.open()) { told=0; waiting=false; for (auto& b:buses) b.level=0; return; }
        const auto t=GetTickCount64();
        if ((changed && t-sent>=40) || (shownNow && told!=stage.process && t-sent>=1000)) {
            changed=false;
            sent=t;
            stage.link.run("clair.mixer_load([==["+pack(true)+"]==])",[this,game=stage.process](bool ok,const std::string&) { if (ok) told=game; });
        }
        if (!shownNow || waiting || told!=stage.process || t-asked<50) return;
        waiting=true;
        asked=t;
        stage.link.run("clair.mixer_state()",[this](bool ok,const std::string& answer) {
            waiting=false;
            if (!ok) return;
            const auto t=GetTickCount64();
            std::istringstream in(answer);
            for (std::string line;std::getline(in,line);) {
                std::vector<std::string> part;
                std::istringstream cut(line);
                for (std::string one;std::getline(cut,one,'\t');) part.push_back(one);
                if (part.size()<4) continue;
                if (part[0]=="bus") {
                    const int i=find(part[1]);
                    if (i>=0) { buses[i].level=float(atof(part[2].c_str())); buses[i].ducked=float(atof(part[3].c_str())); }
                } else if (part[0]=="sound") {
                    auto at=std::find_if(heard.begin(),heard.end(),[&](auto& h){ return h.name==part[1]; });
                    if (at==heard.end()) { heard.push_back({part[1]}); at=heard.end()-1; }
                    at->bus=part[2]; at->level=float(atof(part[3].c_str())); at->at=t;
                }
            }
            heard.erase(std::remove_if(heard.begin(),heard.end(),[t](auto& h){ return t-h.at>4000; }),heard.end());
        });
    }
    static float part(float decibels) { return std::clamp((decibels-silence)/(6-silence),0.f,1.f); }
    static float decibels(float level) { return level>.001f?20*log10f(level):silence; }

    void choose(int which) {
        mood=which;
        if (stage.link.open()) stage.link.run("clair.sound_mood(\""+(mood<0?std::string():moods[mood].name)+"\", 0.5)");
    }
    bool addBus(const std::string& name) {
        if (!good(name) || find(name)>=0 || buses.size()>=64) { note="This name can not be used"; return false; }
        const auto old=pack();
        Bus b;
        b.name=name;
        b.into=buses[0].name;
        buses.push_back(b);
        for (auto& m:moods) m.looks.push_back(b.own);
        chosen=int(buses.size())-1;
        record(old);
        return true;
    }
    void removeBus(int i) {
        if (i<=0 || i>=int(buses.size())) return;
        const auto old=pack();
        const auto name=buses[i].name,into=buses[i].into;
        buses.erase(buses.begin()+i);
        for (auto& m:moods) m.looks.erase(m.looks.begin()+i);
        for (auto& b:buses) { if (b.into==name) b.into=into; if (b.duck==name) b.duck.clear(); }
        chosen=std::min(i,int(buses.size())-1);
        record(old);
    }
    bool rename(int i,const std::string& name) {
        if (name==buses[i].name) return true;
        if (!good(name) || (find(name)>=0 && find(name)!=i)) { note="This name can not be used"; return false; }
        const auto old=pack();
        const auto was=buses[i].name;
        for (auto& b:buses) { if (b.into==was) b.into=name; if (b.duck==was) b.duck=name; }
        buses[i].name=name;
        record(old);
        return true;
    }
    bool addMood(const std::string& name) {
        if (!good(name) || std::any_of(moods.begin(),moods.end(),[&](auto& m){ return !_stricmp(m.name.c_str(),name.c_str()); })) { note="This name can not be used"; return false; }
        const auto old=pack();
        Mood m{name,{}};
        for (int i=0;i<int(buses.size());++i) m.looks.push_back(look(i));
        moods.push_back(std::move(m));
        record(old);
        choose(int(moods.size())-1);
        return true;
    }
    // A folder or one sound belongs to one bus only
    void give(const std::string& what,int bus) {
        const auto old=pack();
        const auto one=join(split(what));
        for (int i=0;i<int(buses.size());++i) {
            auto list=split(buses[i].folders);
            list.erase(std::remove(list.begin(),list.end(),one),list.end());
            if (i==bus && bus>0) list.push_back(one); // what nobody takes goes into the first bus
            buses[i].folders=join(list);
        }
        record(old);
    }
    bool leads(int from,int to) const { // a ring is not possible
        for (int steps=0;from>=0 && steps<65;++steps) { if (from==to) return true; if (!from) return false; from=find(buses[from].into); }
        return false;
    }

    void bar() {
        ImGui::SetNextItemWidth(150);
        if (ImGui::BeginCombo("##mood",mood<0?"Usual":moods[mood].name.c_str())) {
            if (ImGui::Selectable("Usual",mood<0)) choose(-1);
            for (int i=0;i<int(moods.size());++i) if (ImGui::Selectable(moods[i].name.c_str(),mood==i)) choose(i);
            ImGui::Separator();
            ImGui::SetNextItemWidth(130);
            const bool enter=ImGui::InputTextWithHint("##new","new mood",typed,sizeof(typed),ImGuiInputTextFlags_EnterReturnsTrue);
            if (enter && addMood(typed)) { typed[0]=0; ImGui::CloseCurrentPopup(); }
            ImGui::EndCombo();
        }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("A mood is another position of all the sliders. A blueprint goes over to it, as in a cave or under fire");
        if (mood>=0) {
            ImGui::SameLine();
            if (ImGui::Button("Delete mood")) { const auto old=pack(); const int was=mood; choose(-1); moods.erase(moods.begin()+was); record(old); }
        }
        ImGui::SameLine();
        if (ImGui::Button("Add bus")) { typed[0]=0; ImGui::OpenPopup("##bus"); }
        if (ImGui::BeginPopup("##bus")) {
            if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
            if (ImGui::InputTextWithHint("##name","name",typed,sizeof(typed),ImGuiInputTextFlags_EnterReturnsTrue) && addBus(typed)) { typed[0]=0; ImGui::CloseCurrentPopup(); }
            ImGui::EndPopup();
        }
        ImGui::SameLine();
        ImGui::BeginDisabled(chosen<=0);
        if (ImGui::Button("Delete bus")) removeBus(chosen);
        ImGui::EndDisabled();
        ImGui::SameLine();
        ImGui::AlignTextToFramePadding();
        if (!note.empty()) ImGui::TextColored(ink(ImVec4(1,.72f,.4f,1)),"%s",note.c_str());
        else if (!stage.link.open()) ImGui::TextDisabled("Start the game to hear the changes");
        else ImGui::TextDisabled("Every change is heard at once");
    }
    void strip(int i) {
        constexpr float wide=104;
        auto& b=buses[i];
        auto& l=look(i);
        const auto from=ImGui::GetCursorScreenPos();
        const float tall=std::max(118.f,ImGui::GetContentRegionAvail().y);
        auto* draw=ImGui::GetWindowDrawList();
        ImGui::PushID(i);
        ImGui::BeginGroup();
        ImGui::SetNextItemAllowOverlap();
        if (ImGui::InvisibleButton("##strip",ImVec2(wide,tall))) chosen=i;
        if (ImGui::IsItemActive()) chosen=i;
        const bool over=ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenOverlappedByItem);
        if (ImGui::BeginDragDropTarget()) {
            if (auto* load=ImGui::AcceptDragDropPayload("GRE_NAME")) give(static_cast<const char*>(load->Data),i);
            ImGui::EndDragDropTarget();
        }
        draw->AddRectFilled(from,ImVec2(from.x+wide,from.y+tall),ImGui::GetColorU32(chosen==i?ImGuiCol_Header:over?ImGuiCol_FrameBgHovered:ImGuiCol_FrameBg),5);
        draw->PushClipRect(from,ImVec2(from.x+wide-4,from.y+tall),true);
        draw->AddText(ImVec2(from.x+8,from.y+5),ImGui::GetColorU32(ImGuiCol_Text),b.name.c_str());
        draw->PopClipRect();
        // The slider and the level beside it
        const float y0=from.y+26,h=tall-26-24;
        ImGui::SetCursorScreenPos(ImVec2(from.x+8,y0));
        ImGui::BeginDisabled(l.mute);
        watch(ImGui::VSliderFloat("##volume",ImVec2(22,h),&l.volume,silence,6,"",ImGuiSliderFlags_NoInput));
        if (ImGui::IsItemActivated()) chosen=i;
        if (ImGui::IsItemHovered() || ImGui::IsItemActive()) ImGui::SetTooltip(l.volume<=silence?"silence":"%.1f dB",l.volume);
        if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(0)) { const auto old=before; l.volume=0; record(old); }
        ImGui::EndDisabled();
        const float zero=y0+h*(1-part(0));
        draw->AddLine(ImVec2(from.x+31,zero),ImVec2(from.x+35,zero),ImGui::GetColorU32(ImGuiCol_TextDisabled));
        const auto now=GetTickCount64();
        const float want=part(decibels(b.level));
        b.shown=std::max(want,b.shown-ImGui::GetIO().DeltaTime*.6f);
        if (b.shown>=b.top || now-b.topAt>1500) { b.top=b.shown; b.topAt=now; }
        const ImVec2 m0(from.x+38,y0),m1(from.x+48,y0+h);
        draw->AddRectFilled(m0,m1,ink(IM_COL32(255,255,255,20)),2);
        const float loud=part(-12),over0=part(0);
        auto piece=[&](float a,float c,ImU32 color) { c=std::min(c,b.shown); if (c>a) draw->AddRectFilled(ImVec2(m0.x,y0+h*(1-c)),ImVec2(m1.x,y0+h*(1-a)),color); };
        piece(0,loud,tone(IM_COL32(92,168,98,255),IM_COL32(73,150,82,255)));
        piece(loud,over0,tone(IM_COL32(214,174,82,255),IM_COL32(204,150,40,255)));
        piece(over0,1,tone(IM_COL32(219,92,92,255),IM_COL32(204,64,64,255)));
        if (b.top>.01f) draw->AddLine(ImVec2(m0.x,y0+h*(1-b.top)),ImVec2(m1.x,y0+h*(1-b.top)),ImGui::GetColorU32(ImGuiCol_Text));
        // Mute and solo
        auto toggle=[&](const char* name,bool& on,float y,ImU32 color,const char* tip) {
            ImGui::SetCursorScreenPos(ImVec2(from.x+58,y));
            if (on) { ImGui::PushStyleColor(ImGuiCol_Button,color); ImGui::PushStyleColor(ImGuiCol_Text,IM_COL32(255,255,255,255)); }
            const bool was=on;
            ImGui::PushStyleVar(ImGuiStyleVar_FramePadding,ImVec2(0,0));
            const bool click=ImGui::Button(name,ImVec2(36,20));
            ImGui::PopStyleVar();
            if (was) ImGui::PopStyleColor(2);
            if (click) chosen=i;
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s",tip);
            return click;
        };
        if (toggle("M",l.mute,y0,IM_COL32(190,80,80,255),"Mute")) { const auto old=pack(); l.mute=!l.mute; record(old); }
        if (toggle("S",b.solo,y0+24,IM_COL32(190,145,50,255),"Solo: only this bus is heard. It is for listening and is not kept in the game")) { b.solo=!b.solo; changed=true; }
        if (b.ducked<.97f && !b.duck.empty()) draw->AddText(ImVec2(from.x+58,y0+50),ImGui::GetColorU32(ImGuiCol_TextDisabled),"ducked");
        // Where it goes
        if (i) {
            draw->PushClipRect(from,ImVec2(from.x+wide-4,from.y+tall),true);
            draw->AddText(ImVec2(from.x+8,from.y+tall-20),ImGui::GetColorU32(ImGuiCol_TextDisabled),("> "+(b.into.empty()?buses[0].name:b.into)).c_str());
            draw->PopClipRect();
        }
        ImGui::SetCursorScreenPos(ImVec2(from.x,from.y+tall));
        ImGui::Dummy(ImVec2(wide,0));
        ImGui::EndGroup();
        ImGui::PopID();
    }
    void details() {
        auto& b=buses[chosen];
        auto& l=look(chosen);
        const float side=ImGui::GetContentRegionAvail().x-112;
        auto row=[&](const char* title) { ImGui::AlignTextToFramePadding(); ImGui::TextUnformatted(title); ImGui::SameLine(104); ImGui::SetNextItemWidth(side); };
        ImGui::PushID(b.name.c_str());
        static char name[64],folders[2048];
        static int whose=-1;
        static std::string wasFolders,wasName;
        static bool writing=false;
        if (!writing && (whose!=chosen || wasFolders!=b.folders || wasName!=b.name)) {
            whose=chosen; wasFolders=b.folders; wasName=b.name;
            strncpy_s(name,b.name.c_str(),_TRUNCATE);
            strncpy_s(folders,b.folders.c_str(),_TRUNCATE);
        }
        writing=false;
        row("Name");
        ImGui::InputText("##name",name,sizeof(name));
        writing|=ImGui::IsItemActive();
        if (ImGui::IsItemDeactivatedAfterEdit() && !rename(chosen,name)) wasName.clear();
        if (chosen) {
            row("Goes into");
            if (ImGui::BeginCombo("##into",b.into.empty()?buses[0].name.c_str():b.into.c_str())) {
                for (int i=0;i<int(buses.size());++i) if (!leads(i,chosen) && ImGui::Selectable(buses[i].name.c_str(),buses[i].name==b.into)) { const auto old=pack(); b.into=buses[i].name; record(old); }
                ImGui::EndCombo();
            }
            row("Sounds");
            ImGui::InputTextWithHint("##folders","folders or sounds, with commas",folders,sizeof(folders));
            writing|=ImGui::IsItemActive();
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("Folders of sounds that go into this bus, the longest name wins.\nA sound can be dragged here from the library");
            if (ImGui::IsItemDeactivatedAfterEdit()) { const auto old=pack(); b.folders=join(split(folders)); wasFolders.clear(); record(old); }
            if (ImGui::BeginDragDropTarget()) {
                if (auto* load=ImGui::AcceptDragDropPayload("GRE_NAME")) give(static_cast<const char*>(load->Data),chosen);
                ImGui::EndDragDropTarget();
            }
            row("");
            bool music=b.music;
            if (ImGui::Checkbox("All the music of the game",&music)) { const auto old=pack(); if (music) for (auto& o:buses) o.music=false; b.music=music; record(old); }
        }
        row("Lows"); watch(ImGui::SliderFloat("##lows",&l.lows,silence,0,l.lows<=silence?"none":"%.0f dB"));
        row("Highs"); watch(ImGui::SliderFloat("##highs",&l.highs,silence,0,l.highs<=silence?"none":"%.0f dB"));
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Less highs is a sound behind a wall or under water, less lows is a small speaker");
        row("Reverb"); watch(ImGui::SliderFloat("##reverb",&l.reverb,0,1,l.reverb<=0?"off":"%.2f"));
        ImGui::BeginDisabled(l.reverb<=0);
        row("Room"); watch(ImGui::SliderFloat("##room",&l.room,0,1,l.room<.34f?"small, %.2f":l.room<.67f?"middle, %.2f":"great hall, %.2f"));
        ImGui::EndDisabled();
        row("Echo"); watch(ImGui::SliderFloat("##echo",&l.echo,0,1,l.echo<=0?"off":"%.2f"));
        ImGui::BeginDisabled(l.echo<=0);
        row("Delay"); watch(ImGui::SliderFloat("##delay",&l.delay,.01f,.207f,"%.2f s"));
        ImGui::EndDisabled();
        row("Gives way to");
        if (ImGui::BeginCombo("##duck",b.duck.empty()?"nobody":b.duck.c_str())) {
            if (ImGui::Selectable("nobody",b.duck.empty())) { const auto old=pack(); b.duck.clear(); record(old); }
            for (int i=0;i<int(buses.size());++i) if (i!=chosen && ImGui::Selectable(buses[i].name.c_str(),b.duck==buses[i].name)) { const auto old=pack(); b.duck=buses[i].name; record(old); }
            ImGui::EndCombo();
        }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("While that bus sounds this one is quieter, as music under a voice");
        if (!b.duck.empty()) { row("Quieter by"); watch(ImGui::SliderFloat("##by",&b.duckBy,silence,0,"%.0f dB")); }
        ImGui::PopID();
    }
    void hearing() {
        if (heard.empty()) { ImGui::TextDisabled(stage.link.open()?"Nothing sounds now":"Start the game to see what sounds"); return; }
        if (!ImGui::BeginTable("##heard",3,ImGuiTableFlags_RowBg)) return;
        ImGui::TableSetupColumn("sound",ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableSetupColumn("bus",ImGuiTableColumnFlags_WidthFixed,80);
        ImGui::TableSetupColumn("level",ImGuiTableColumnFlags_WidthFixed,54);
        std::string what;
        int where=-1;
        const auto t=GetTickCount64();
        for (auto& h:heard) {
            const bool now=t-h.at<300;
            ImGui::PushID(h.name.c_str());
            ImGui::TableNextColumn();
            ImGui::PushStyleColor(ImGuiCol_Text,ImGui::GetStyleColorVec4(now?ImGuiCol_Text:ImGuiCol_TextDisabled));
            if (ImGui::Selectable(h.name.c_str(),false,ImGuiSelectableFlags_SpanAllColumns)) ImGui::OpenPopup("##where");
            ImGui::PopStyleColor();
            if (ImGui::BeginPopup("##where")) {
                for (std::string piece=h.name;!piece.empty();) {
                    if (ImGui::BeginMenu((piece==h.name?"This sound into":piece+" into").c_str())) {
                        for (int i=0;i<int(buses.size());++i) if (ImGui::MenuItem(buses[i].name.c_str())) { what=piece; where=i; }
                        ImGui::EndMenu();
                    }
                    const auto cut=piece.rfind('\\');
                    if (cut==std::string::npos) break;
                    piece.resize(cut);
                }
                ImGui::EndPopup();
                h.at=t; // stays while the menu is open
            }
            ImGui::TableNextColumn();
            ImGui::TextDisabled("%s",h.bus.c_str());
            ImGui::TableNextColumn();
            const auto at=ImGui::GetCursorScreenPos();
            ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(at.x,at.y+5),ImVec2(at.x+50*(now?part(decibels(h.level)):0),at.y+12),tone(IM_COL32(92,168,98,255),IM_COL32(73,150,82,255)),2);
            ImGui::PopID();
        }
        ImGui::EndTable();
        if (where>=0) give(what,where);
    }
public:
    static Mixer& get() { static Mixer one; return one; }
    void draw() {
        load();
        talk();
        shownNow=false;
        if (auto* beside=ImGui::FindWindowByName("Timeline")) if (beside->DockId) ImGui::SetNextWindowDockID(beside->DockId,ImGuiCond_FirstUseEver);
        if (front) { front=false; ImGui::SetNextWindowFocus(); }
        if (ImGui::Begin("Mixer")) {
            shownNow=true;
            before=pack();
            bar();
            const float side=std::min(420.f,ImGui::GetContentRegionAvail().x*.45f);
            if (ImGui::BeginChild("##strips",ImVec2(-side-8,0),0,ImGuiWindowFlags_HorizontalScrollbar))
                for (int i=0;i<int(buses.size());++i) { if (i) ImGui::SameLine(0,6); strip(i); }
            ImGui::EndChild();
            ImGui::SameLine();
            if (ImGui::BeginChild("##side",ImVec2(0,0)) && ImGui::BeginTabBar("##what")) {
                if (ImGui::BeginTabItem("Bus")) { if (ImGui::BeginChild("##bus")) details(); ImGui::EndChild(); ImGui::EndTabItem(); }
                if (ImGui::BeginTabItem("Sounds now")) { if (ImGui::BeginChild("##now")) hearing(); ImGui::EndChild(); ImGui::EndTabItem(); }
                ImGui::EndTabBar();
            }
            ImGui::EndChild();
        }
        ImGui::End();
    }
    // {"add":"Radio"}, {"bus":"Music","volume":-12,"highs":-20,...}, {"remove":"Radio"}, {"give":"music\\peace","bus":"Radio"},
    // {"new_mood":"Cave"}, {"mood":"Cave"}, {"show":true}
    void serve(const Json& args,Json& reply,std::string& error) {
        load();
        note.clear();
        auto str=[&](const char* k) { return args.contains(k) && args[k].is_string()?args[k].get<std::string>():std::string(); };
        if (args.value("show",false)) front=true;
        if (const auto n=str("add");!n.empty() && !addBus(n)) { error=note; return; }
        if (const auto n=str("remove");!n.empty()) { if (find(n)<=0) { error="There is no such bus"; return; } removeBus(find(n)); }
        if (const auto n=str("new_mood");!n.empty() && !addMood(n)) { error=note; return; }
        if (args.contains("mood")) {
            const auto n=str("mood");
            int which=-1;
            for (int i=0;i<int(moods.size());++i) if (moods[i].name==n) which=i;
            if (which<0 && !n.empty()) { error="There is no such mood"; return; }
            choose(which);
        }
        if (const auto n=str("bus");!n.empty()) {
            const int i=find(n);
            if (i<0) { error="There is no such bus"; return; }
            chosen=i;
            if (const auto what=str("give");!what.empty()) give(what,i);
            const auto old=pack();
            auto& l=look(i);
            auto num=[&](const char* k,float& v,float low,float high) { if (args.contains(k) && args[k].is_number()) v=std::clamp(args[k].get<float>(),low,high); };
            num("volume",l.volume,silence,6); num("lows",l.lows,silence,0); num("highs",l.highs,silence,0);
            num("reverb",l.reverb,0,1); num("room",l.room,0,1); num("echo",l.echo,0,1); num("delay",l.delay,.01f,.207f);
            num("duck_by",buses[i].duckBy,silence,0);
            if (args.contains("mute")) l.mute=args.value("mute",false);
            if (args.contains("solo")) buses[i].solo=args.value("solo",false);
            if (args.contains("duck")) { const auto d=str("duck"); if (!d.empty() && find(d)<0) { error="There is no such bus"; return; } buses[i].duck=d; }
            if (args.contains("into")) { const int to=find(str("into")); if (!i || to<0 || leads(to,i)) { error="It can not go there"; return; } buses[i].into=buses[to].name; }
            record(old);
        }
        reply={{"mood",mood<0?"":moods[mood].name},{"heard",Json::array()}};
        for (auto& b:buses) reply["buses"].push_back({{"name",b.name},{"into",b.into},{"folders",b.folders},{"volume",look(int(&b-buses.data())).volume},{"level",b.level},{"ducked",b.ducked}});
        for (auto& h:heard) reply["heard"].push_back({{"name",h.name},{"bus",h.bus},{"level",h.level}});
    }
};
}
