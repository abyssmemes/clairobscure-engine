#pragma once
// One line of time for everything, as AnimationPlayer in Godot and Sequencer in Unreal: the camera, things, animations,
// sounds, words, darkness and moments for blueprints. A panel below the scene: the scene shows what stands under the cursor
// of time, and with the running game the game shows it. Files lie in rawdata/timelines, the game gets tl_<name>.script.
#include "GammaText.h"
#include "GammaGame.h"
#include "GammaCatalog.h"
#include "GammaGraphCompiler.h"

namespace GammaSDK {
class Timeline {
    using Json=nlohmann::json;
    static constexpr const char* mark="-- Timeline of Clair Obscure, built from rawdata/timelines/";
    struct Kind { const char *id,*title,*about; ImU32 color; bool target,words; };
    static const std::vector<Kind>& kinds() {
        static const std::vector<Kind> all={
            {"camera","Camera","The view goes through its keys",IM_COL32(110,170,255,255),false,false},
            {"object","Move a thing","The selected thing of the scene moves and turns. People and beasts are only put to the place of a key",IM_COL32(120,205,130,255),true,false},
            {"animation","Animation","The selected thing plays its motion, a person does an action such as wave or sit",IM_COL32(230,170,90,255),true,true},
            {"sound","Sound","A sound of the library",IM_COL32(200,130,220,255),false,true},
            {"text","Words","A line at the bottom of the screen",IM_COL32(235,225,140,255),false,true},
            {"light","Light","A light of its own: place, colour, power, range and beam change through its keys",IM_COL32(255,214,120,255),false,false},
            {"dark","Darkness","0 is a clear screen, 1 is black",IM_COL32(140,140,150,255),false,false},
            {"event","Moment","A blueprint hears it: the node Moment of a timeline",IM_COL32(240,110,110,255),false,true}};
        return all;
    }
    static const Kind* find(const std::string& id) { for (auto& k:kinds()) if (id==k.id) return &k; return nullptr; }
    struct Key { float t=0; std::vector<float> v; std::string s; bool cut=false; };
    struct Track { std::string kind,target; std::vector<Key> keys; };
    std::string name,note;
    float length=10,now=0;
    bool loop=false,hold=true;
    std::vector<Track> tracks;
    int track=-1,key=-1;
    // the look
    float scale=80,left=0; // pixels in a second
    bool shown=false,front=false,running=false,ingame=false,scrub=false,touched=false,sought=false;
    int dragging=-1;
    float grabbed=0,offset=0;
    std::string before,held; // the file before a change of a field and before a key was taken by the mouse
    ULONGLONG clock=0,sent=0;
    char typed[64]{};
    struct Pose { Fvector p,a; };
    std::map<std::string,Pose> rest_;

    static fs::path folder() { std::error_code ec; return fs::current_path(ec)/"rawdata"/"timelines"; }
    static fs::path script(const std::string& name) { std::error_code ec; return fs::current_path(ec)/"gamedata"/"scripts"/("tl_"+name+".script"); }
    std::string pack() const {
        Json out={{"length",length},{"loop",loop},{"hold",hold},{"tracks",Json::array()}};
        for (auto& t:tracks) {
            Json keys=Json::array();
            for (auto& k:t.keys) { Json one={{"t",k.t}}; if (!k.v.empty()) one["v"]=k.v; if (!k.s.empty()) one["s"]=k.s; if (k.cut) one["cut"]=true; keys.push_back(std::move(one)); }
            out["tracks"].push_back({{"kind",t.kind},{"target",t.target},{"keys",std::move(keys)}});
        }
        return out.dump(1,'\t');
    }
    static bool smooth(const std::string& kind) { return kind=="camera" || kind=="object" || kind=="dark" || kind=="light"; }
    static size_t size(const std::string& kind) { return kind=="light"?11:kind=="camera"?7:kind=="object"?6:kind=="dark" || kind=="text"?1:0; }
    bool unpack(const std::string& text) {
        const auto in=Json::parse(text,nullptr,false);
        if (!in.is_object() || !in.contains("tracks") || !in["tracks"].is_array()) return false;
        try {
            std::vector<Track> read;
            for (auto& t:in["tracks"]) {
                Track one{t.value("kind",""),t.value("target","")};
                if (!find(one.kind)) return false;
                for (auto& k:t.at("keys")) {
                    Key key{k.value("t",0.f),k.value("v",std::vector<float>()),k.value("s",""),k.value("cut",false)};
                    key.v.resize(size(one.kind));
                    one.keys.push_back(std::move(key));
                }
                read.push_back(std::move(one));
            }
            length=std::max(.1f,in.value("length",10.f)); loop=in.value("loop",false); hold=in.value("hold",true);
            tracks=std::move(read);
        } catch (...) { return false; }
        if (track>=int(tracks.size())) track=-1;
        if (track<0 || key>=int(tracks[track].keys.size())) key=-1;
        return true;
    }
    static float turned(float a,float near_) { while (a-near_>PI) a-=PI_MUL_2; while (a-near_<-PI) a+=PI_MUL_2; return a; }
    // Keys in the order of time, angles go the short way
    static void tidy(Track& t) {
        std::stable_sort(t.keys.begin(),t.keys.end(),[](const Key& a,const Key& b){ return a.t<b.t; });
        if (t.kind=="camera" || t.kind=="object") for (size_t i=1;i<t.keys.size();++i) for (int k=3;k<6;++k) t.keys[i].v[k]=turned(t.keys[i].v[k],t.keys[i-1].v[k]);
        if (t.kind=="light") for (size_t i=1;i<t.keys.size();++i) t.keys[i].v[3]=turned(t.keys[i].v[3],t.keys[i-1].v[3]);
    }
    std::string build() const {
        auto n=[](float v) { char s[32]; snprintf(s,sizeof(s),"%.5g",v); return std::string(s); };
        auto q=[](const std::string& s) { return BP::Compiler::quote(s); };
        std::string out=std::string(mark)+name+"\nfunction on_game_start() gre_time.add({name = "+q(name)+", length = "+n(length)+", loop = "+(loop?"true":"false")+", hold = "+(hold?"true":"false")+", tracks = {\n";
        for (auto& t:tracks) {
            out+="\t{kind = "+q(t.kind)+", target = "+q(t.target)+", keys = {\n";
            for (auto& k:t.keys) {
                if (find(t.kind)->words && k.s.empty()) continue; // not filled in yet
                out+="\t\t{t = "+n(k.t)+", v = {";
                for (float v:k.v) out+=n(v)+", ";
                out+="}, s = "+q(k.s)+(k.cut?", cut = true},\n":"},\n");
            }
            out+="\t}},\n";
        }
        return BP::native(out+"}}) end\n");
    }
    static bool put(const fs::path& to,const std::string& bytes) {
        if (BP::contents(to)==bytes) return true;
        std::error_code ec;
        fs::create_directories(to.parent_path(),ec);
        CMemoryWriter out;
        out.w(bytes.data(),u32(bytes.size()));
        out.save_to(to.string().c_str());
        return BP::contents(to)==bytes;
    }
    // Every finished change goes to the disk and into the running game
    void write() {
        if (name.empty()) return;
        for (auto& t:tracks) tidy(t);
        const bool fresh=!fs::exists(script(name));
        if (!put(folder()/(name+".grtl"),pack()) || !put(script(name),build())) { note="The file can not be written"; return; }
        if (fresh) GameView::tell("live.rescan()");
        GameView::saved(script(name));
    }
    void restore(const std::string& who,const std::string& text) {
        if (who!=name && !open(who)) return;
        unpack(text);
        write();
        show();
        if (!running && !GameView::live()) rest();
    }
    void record(const std::string& old) {
        for (auto& t:tracks) tidy(t);
        const auto text=pack();
        if (text==old || name.empty()) return;
        history.edit(this,0,old,text,[this,who=name](const std::string& t) { restore(who,t); front=true; },false,History::Kind::Property);
        note.clear();
        write();
    }

    static std::vector<float> sample(const Track& track,float t) {
        const auto& k=track.keys;
        if (k.empty()) return {};
        size_t i=0;
        while (i+1<k.size() && k[i+1].t<=t) ++i;
        if (i+1==k.size() || k[i].cut || t<=k[i].t) return k[i].v;
        const auto &a=k[i],&b=k[i+1];
        const Key* p=i && !k[i-1].cut?&k[i-1]:nullptr;
        const Key* n=i+2<k.size() && !b.cut?&k[i+2]:nullptr;
        const float span=b.t-a.t,u=(t-a.t)/span,u2=u*u,u3=u2*u;
        std::vector<float> out(a.v.size());
        for (size_t c=0;c<out.size();++c) {
            float m0=p?(b.v[c]-p->v[c])/(b.t-p->t)*span:0,m1=n?(n->v[c]-a.v[c])/(n->t-a.t)*span:0;
            if (!p && !n) m0=m1=b.v[c]-a.v[c];
            out[c]=(2*u3-3*u2+1)*a.v[c]+(u3-2*u2+u)*m0+(3*u2-2*u3)*b.v[c]+(u3-u2)*m1;
        }
        return out;
    }
    static CCustomObject* thing(const std::string& name) { return name.empty()?nullptr:Scene->FindObjectByName(name.c_str(),static_cast<CCustomObject*>(nullptr)); }
    static CCustomObject* selected() {
        CCustomObject* found=nullptr;
        for (auto* o:Scene->ListObj(OBJCLASS_SPAWNPOINT)) if (o->Selected()) { if (found) return nullptr; found=o; }
        return found;
    }
    // The scene as it is at this time. The things go back to their own places when the hand lets go
    void show() {
        if (name.empty()) return;
        if (GameView::live()) {
            if (GetTickCount64()-sent<40) { sought=true; return; }
            sent=GetTickCount64();
            sought=false;
            ingame=true;
            char code[160];
            snprintf(code,sizeof(code),"gre_time.seek(\"%s\",%.3f)",name.c_str(),now);
            GameView::tell(code);
            return;
        }
        if (playing()) return;
        for (auto& t:tracks) {
            const auto v=sample(t,now);
            if (v.empty()) continue;
            if (t.kind=="camera") UI->CurrentView().m_Camera.Set(Fvector().set(v[3],v[4],v[5]),Fvector().set(v[0],v[1],v[2]));
            else if (t.kind=="object") if (auto* o=thing(t.target)) {
                rest_.emplace(t.target,Pose{o->GetPosition(),o->GetRotation()});
                o->SetPosition(Fvector().set(v[0],v[1],v[2]));
                o->SetRotation(Fvector().set(v[3],v[4],v[5]));
            }
        }
        UI->RedrawScene();
    }
    // The lights stand in the scene as marks: how far they reach and where the beam goes
    void marks() {
        if (name.empty() || playing() || !shown) return;
        for (int i=0;i<int(tracks.size());++i) {
            const auto& t=tracks[i];
            if (t.kind!="light") continue;
            const auto v=sample(t,now);
            if (v.empty()) continue;
            const float lit=std::clamp(v[8],.25f,1.f);
            auto part=[&](int c) { return std::clamp(v[c]*lit,0.f,1.f); };
            const u32 color=color_rgba_f(part(5),part(6),part(7),1);
            const Fvector p=Fvector().set(v[0],v[1],v[2]);
            const float range=i==track?std::max(.1f,v[9]):.3f;
            if (v[10]>1) DU_impl.DrawSpotLight(p,Fvector().setHP(v[3],v[4]),range,deg2rad(std::min(v[10],170.f)),color);
            else if (i==track) DU_impl.DrawLineSphere(p,range,color,true);
            DU_impl.DrawPointLight(p,.15f,color);
        }
    }
    void rest() {
        if (rest_.empty()) return;
        for (auto& [who,pose]:rest_) if (auto* o=thing(who)) { o->SetPosition(pose.p); o->SetRotation(pose.a); }
        rest_.clear();
        UI->RedrawScene();
    }
    void play() {
        if (now>=length-.01f) now=0;
        running=true;
        clock=GetTickCount64();
        if (GameView::live()) {
            ingame=true;
            char code[160];
            snprintf(code,sizeof(code),"gre_time.play(\"%s\",%.3f)",name.c_str(),now);
            GameView::tell(code);
        } else show();
    }
    void pause() { running=false; if (ingame && GameView::live()) show(); else rest(); }
    void stop() {
        running=false;
        now=0;
        rest();
        if (ingame) { ingame=false; if (GameView::live()) GameView::tell("gre_time.stop(\""+name+"\")"); }
    }

    // Keys ------------------------------------------------------------------------------------------------------------
    bool look(Fvector& p,Fvector& a) {
        if (playing()) {
            Fvector d;
            if (!GameView::camera(p,d)) return false;
            float h,q;
            d.getHP(h,q);
            a.set(h,q,0);
        } else {
            auto& camera=UI->CurrentView().m_Camera;
            p=camera.GetPosition(); a=camera.GetHPB();
        }
        return true;
    }
    // A key at the cursor with what stands in the scene now, an old one there is written over
    bool stamp(int i,const std::string& words={}) {
        auto& t=tracks[i];
        Key k;
        k.t=roundf(now*100)/100;
        k.v.resize(size(t.kind));
        Fvector p,a;
        if (t.kind=="camera") {
            if (!look(p,a)) { note="The camera of the game is not known yet"; return false; }
            k.v={p.x,p.y,p.z,a.x,a.y,a.z,0};
        } else if (t.kind=="object") {
            auto* o=thing(t.target);
            if (!o) { note="There is no "+t.target+" in the scene"; return false; }
            p=o->GetPosition(); a=o->GetRotation();
            k.v={p.x,p.y,p.z,a.x,a.y,a.z};
        } else if (t.kind=="text") k.v={3};
        else if (t.kind=="light") {
            if (!t.keys.empty()) k.v=sample(t,now); // stays where it is, the button Here moves it
            else if (look(p,a)) k.v={p.x,p.y,p.z,a.x,a.y,1,.85f,.6f,1,10,0};
            else { note="The camera of the game is not known yet"; return false; }
        }
        const auto old=pack();
        const auto same=std::find_if(t.keys.begin(),t.keys.end(),[&](const Key& o){ return fabsf(o.t-k.t)<.02f; });
        if (t.kind=="dark") k.v={same!=t.keys.end()?same->v[0]:t.keys.empty()?0.f:sample(t,now)[0]};
        k.s=!words.empty()?words:same!=t.keys.end()?same->s:"";
        const float at=k.t;
        if (same!=t.keys.end()) { k.cut=same->cut; if (t.kind=="camera") k.v[6]=same->v[6]; if (t.kind=="text") k.v=same->v; *same=std::move(k); }
        else t.keys.push_back(std::move(k));
        tidy(t);
        track=i;
        key=-1;
        for (int n=0;n<int(t.keys.size());++n) if (t.keys[n].t==at) key=n;
        record(old);
        return true;
    }
    int add(const std::string& kind) {
        const auto* k=find(kind);
        if (!k || name.empty()) return -1;
        Track t{kind};
        if (k->target) {
            auto* o=selected();
            if (!o) { note="Select one thing in the scene first"; return -1; }
            t.target=o->GetName();
        }
        const auto old=pack();
        tracks.push_back(std::move(t));
        track=int(tracks.size())-1;
        key=-1;
        record(old);
        return track;
    }
    void erase() {
        if (track<0) return;
        const auto old=pack();
        if (key>=0) tracks[track].keys.erase(tracks[track].keys.begin()+key);
        else { tracks.erase(tracks.begin()+track); track=-1; }
        key=-1;
        record(old);
    }

    // The panel -------------------------------------------------------------------------------------------------------
    std::vector<std::string> files() const {
        std::vector<std::string> out;
        std::error_code ec;
        for (fs::directory_iterator it(folder(),ec),end;!ec && it!=end;it.increment(ec)) if (it->path().extension()==".grtl") out.push_back(it->path().stem().string());
        std::sort(out.begin(),out.end());
        return out;
    }
    void bar() {
        ImGui::SetNextItemWidth(170);
        if (ImGui::BeginCombo("##which",name.empty()?"Timeline":name.c_str())) {
            for (auto& f:files()) if (ImGui::Selectable(f.c_str(),f==name)) { stop(); open(f); }
            ImGui::Separator();
            ImGui::SetNextItemWidth(150);
            const bool enter=ImGui::InputTextWithHint("##new","new name",typed,sizeof(typed),ImGuiInputTextFlags_EnterReturnsTrue);
            ImGui::SameLine();
            if (ImGui::Button("Create") || enter) { if (create(typed)) { typed[0]=0; ImGui::CloseCurrentPopup(); } }
            ImGui::EndCombo();
        }
        if (name.empty()) { ImGui::SameLine(); ImGui::TextDisabled("Make one or open one: camera, things, animations, sounds and words on one line of time"); return; }
        ImGui::SameLine();
        if (ImGui::Button(running?"Pause":"Play")) { if (running) pause(); else play(); }
        ImGui::SameLine();
        if (ImGui::Button("Stop")) stop();
        ImGui::SameLine();
        if (ImGui::Button("Add track")) ImGui::OpenPopup("##track");
        if (ImGui::BeginPopup("##track")) {
            for (auto& k:kinds()) { if (ImGui::MenuItem(k.title)) add(k.id); if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s",k.about); }
            ImGui::EndPopup();
        }
        ImGui::SameLine();
        ImGui::BeginDisabled(track<0);
        if (ImGui::Button("Key")) stamp(track);
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("A key at the cursor of time: the camera or the thing as it stands now");
        ImGui::SameLine();
        if (ImGui::Button("Delete")) erase();
        ImGui::EndDisabled();
        ImGui::SameLine();
        ImGui::SetNextItemWidth(80);
        static std::string first;
        ImGui::DragFloat("s",&length,.1f,.1f,3600,"%.1f");
        if (ImGui::IsItemActivated()) first=pack();
        length=std::max(.1f,length);
        if (ImGui::IsItemDeactivatedAfterEdit()) record(first);
        ImGui::SameLine();
        auto old=pack();
        if (ImGui::Checkbox("Repeat",&loop)) record(old);
        ImGui::SameLine();
        if (ImGui::Checkbox("Hold the player",&hold)) record(old);
        if (!note.empty()) { ImGui::SameLine(); ImGui::TextColored(ink(ImVec4(1,.72f,.4f,1)),"%s",note.c_str()); }
    }
    void chosenKey() {
        if (track<0 || key<0) { // the line stays, otherwise the tracks would jump under the pointer
            ImGui::AlignTextToFramePadding();
            ImGui::TextDisabled(tracks.empty()?"Add a track to begin":"A double click on a track makes a key, the wheel changes the scale");
            return;
        }
        auto& t=tracks[track];
        auto& k=t.keys[key];
        static std::string first;
        static bool changed;
        auto watch=[&](bool edited) { if (ImGui::IsItemActivated()) { first=before; changed=false; } changed|=edited; if (ImGui::IsItemDeactivated() && changed) { touched=true; changed=false; } };
        before=pack();
        ImGui::AlignTextToFramePadding();
        ImGui::TextDisabled("Key"); ImGui::SameLine();
        ImGui::SetNextItemWidth(70);
        watch(ImGui::DragFloat("##t",&k.t,.02f,0,length,"%.2f"));
        const auto* kind=find(t.kind);
        if (kind->words) {
            ImGui::SameLine();
            ImGui::SetNextItemWidth(360);
            char text[512];
            strncpy_s(text,k.s.c_str(),_TRUNCATE);
            const char* hint=t.kind=="sound"?"drag a sound out of the library":t.kind=="text"?"words":t.kind=="event"?"name of the moment":"name of the animation";
            const bool edited=ImGui::InputTextWithHint("##s",hint,text,sizeof(text));
            if (edited) k.s=text;
            watch(edited);
            if (ImGui::BeginDragDropTarget()) {
                if (auto* load=ImGui::AcceptDragDropPayload("GRE_NAME")) { k.s=static_cast<const char*>(load->Data); record(before); }
                ImGui::EndDragDropTarget();
            }
        }
        if (t.kind=="text") { ImGui::SameLine(); ImGui::SetNextItemWidth(70); watch(ImGui::DragFloat("seconds",&k.v[0],.05f,.1f,60,"%.1f")); }
        if (t.kind=="dark") { ImGui::SameLine(); ImGui::SetNextItemWidth(140); watch(ImGui::SliderFloat("darkness",&k.v[0],0,1,"%.2f")); }
        if (t.kind=="camera") {
            ImGui::SameLine(); ImGui::SetNextItemWidth(80);
            watch(ImGui::DragFloat("angle of view",&k.v[6],.5f,0,120,k.v[6]>0?"%.0f":"own"));
        }
        if (t.kind=="light") {
            ImGui::SameLine(); watch(ImGui::ColorEdit3("##color",&k.v[5],ImGuiColorEditFlags_NoInputs));
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("Colour");
            ImGui::SameLine(); ImGui::SetNextItemWidth(80); watch(ImGui::DragFloat("power",&k.v[8],.02f,0,20,"%.2f"));
            ImGui::SameLine(); ImGui::SetNextItemWidth(80); watch(ImGui::DragFloat("range",&k.v[9],.1f,.1f,200,"%.1f m"));
            ImGui::SameLine(); ImGui::SetNextItemWidth(100); watch(ImGui::DragFloat("beam",&k.v[10],.5f,0,170,k.v[10]>1?"%.0f deg":"all around"));
            ImGui::SameLine();
            const auto old=before;
            Fvector p,a;
            if (ImGui::Button("Here") && look(p,a)) { k.v[0]=p.x; k.v[1]=p.y; k.v[2]=p.z; k.v[3]=a.x; k.v[4]=a.y; record(old); }
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("The light of this key goes to the place of the camera and shines where it looks");
        }
        if (smooth(t.kind)) {
            ImGui::SameLine();
            const auto old=before;
            if (ImGui::Checkbox("Cut",&k.cut)) record(old);
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("Stays here until the next key and jumps to it");
        }
        if (touched) { touched=false; const float at=tracks[track].keys[key].t; record(first); key=-1; for (int n=0;n<int(tracks[track].keys.size());++n) if (tracks[track].keys[n].t==at) key=n; }
    }
    void lanes() {
        constexpr float names=210,high=24,ruler=22;
        const auto from=ImGui::GetCursorScreenPos();
        const auto room=ImGui::GetContentRegionAvail();
        if (room.x<names+60) return;
        const float x0=from.x+names,wide=room.x-names;
        const float tall=ruler+high*std::max<size_t>(tracks.size(),1);
        auto* draw=ImGui::GetWindowDrawList();
        ImGui::InvisibleButton("##lanes",ImVec2(room.x,std::max(room.y,tall)));
        const bool over=ImGui::IsItemHovered();
        const auto m=ImGui::GetIO().MousePos;
        if (over && m.x>x0 && ImGui::GetIO().MouseWheel) { // the wheel changes the scale around the pointer
            const float t=left+(m.x-x0)/scale;
            scale=std::clamp(scale*powf(1.2f,ImGui::GetIO().MouseWheel),4.f,800.f);
            left=std::max(0.f,t-(m.x-x0)/scale);
        }
        if (over && ImGui::IsMouseDragging(2,0)) left=std::max(0.f,left-ImGui::GetIO().MouseDelta.x/scale);
        auto place=[&](float t) { return x0+(t-left)*scale; };
        draw->AddRectFilled(ImVec2(x0,from.y),ImVec2(x0+wide,from.y+ruler),tone(IM_COL32(50,52,56,255),IM_COL32(211,213,219,255)));
        draw->PushClipRect(ImVec2(x0,from.y),ImVec2(x0+wide,from.y+std::max(room.y,tall)),true);
        draw->AddRectFilled(ImVec2(place(0),from.y+ruler),ImVec2(place(length),from.y+tall),ink(IM_COL32(255,255,255,9)));
        float step=.1f;
        for (float s:{.1f,.2f,.5f,1.f,2.f,5.f,10.f,30.f,60.f,300.f}) { step=s; if (s*scale>=54) break; }
        for (float t=floorf(left/step)*step;place(t)<x0+wide;t+=step) {
            char s[16];
            snprintf(s,sizeof(s),step<1?"%.1f":"%.0f",t);
            draw->AddLine(ImVec2(place(t),from.y+14),ImVec2(place(t),from.y+tall),ink(IM_COL32(255,255,255,24)));
            draw->AddText(ImVec2(place(t)+3,from.y+2),ink(IM_COL32(170,175,190,255)),s);
        }
        int hitTrack=-1,hitKey=-1;
        for (int i=0;i<int(tracks.size());++i) {
            const auto& t=tracks[i];
            const float y=from.y+ruler+i*high,c=y+high*.5f;
            const auto color=find(t.kind)->color;
            if (i==track) draw->AddRectFilled(ImVec2(x0,y),ImVec2(x0+wide,y+high),ink(IM_COL32(255,255,255,14)));
            if (smooth(t.kind)) for (size_t k=0;k+1<t.keys.size();++k)
                if (!t.keys[k].cut) draw->AddLine(ImVec2(place(t.keys[k].t),c),ImVec2(place(t.keys[k+1].t),c),(color&0xffffff)|0x60000000,3);
            for (int k=0;k<int(t.keys.size());++k) {
                const float x=place(t.keys[k].t);
                if (t.kind=="text") draw->AddRectFilled(ImVec2(x,y+4),ImVec2(place(t.keys[k].t+t.keys[k].v[0]),y+high-4),(color&0xffffff)|0x40000000,3);
                const bool on=i==track && k==key;
                const ImVec2 rhomb[]={{x-6,c},{x,c-6},{x+6,c},{x,c+6}};
                draw->AddConvexPolyFilled(rhomb,4,on?ink(IM_COL32(255,255,255,255)):color);
                if (find(t.kind)->words && !t.keys[k].s.empty()) draw->AddText(ImVec2(x+9,y+4),ink(IM_COL32(215,218,228,255)),t.kind=="sound"?t.keys[k].s.substr(t.keys[k].s.rfind('\\')+1).c_str():t.keys[k].s.c_str());
                if (fabsf(m.x-x)<8 && m.y>=y && m.y<y+high && m.x>x0) { hitTrack=i; hitKey=k; }
            }
        }
        draw->AddLine(ImVec2(place(now),from.y),ImVec2(place(now),from.y+std::max(room.y,tall)),ink(IM_COL32(255,190,80,255)),1.5f);
        draw->AddTriangleFilled(ImVec2(place(now)-6,from.y),ImVec2(place(now)+6,from.y),ImVec2(place(now),from.y+9),ink(IM_COL32(255,190,80,255)));
        draw->PopClipRect();
        for (int i=0;i<int(tracks.size());++i) {
            const float y=from.y+ruler+i*high;
            if (i==track) draw->AddRectFilled(ImVec2(from.x,y),ImVec2(x0-4,y+high),ink(IM_COL32(255,255,255,22)));
            draw->AddRectFilled(ImVec2(from.x,y+3),ImVec2(from.x+3,y+high-3),find(tracks[i].kind)->color);
            draw->PushClipRect(ImVec2(from.x,y),ImVec2(x0-6,y+high),true);
            draw->AddText(ImVec2(from.x+9,y+4),ink(IM_COL32(215,218,228,255)),(tracks[i].target.empty()?std::string(find(tracks[i].kind)->title):tracks[i].target+(tracks[i].kind=="animation"?" plays":"")).c_str());
            draw->PopClipRect();
        }
        const float at=std::clamp(left+(m.x-x0)/scale,0.f,length);
        const int row=m.y<from.y+ruler?-1:int((m.y-from.y-ruler)/high);
        if (ImGui::IsItemClicked(0)) {
            if (hitKey>=0) { track=hitTrack; key=hitKey; dragging=hitKey; grabbed=m.x; held=pack(); offset=tracks[track].keys[key].t; }
            else if (m.x>x0) { scrub=true; running=false; if (row>=0 && row<int(tracks.size())) { track=row; key=-1; } }
            else { track=row<int(tracks.size())?row:-1; key=-1; }
        }
        if (over && ImGui::IsMouseDoubleClicked(0) && m.x>x0 && hitKey<0 && row>=0 && row<int(tracks.size())) { scrub=false; now=at; stamp(row); }
        if (dragging>=0) {
            auto& k=tracks[track].keys[key];
            if (ImGui::IsMouseDown(0)) { if (fabsf(m.x-grabbed)>3 || k.t!=offset) k.t=std::clamp(roundf((offset+(m.x-grabbed)/scale)*20)/20,0.f,length); }
            else {
                dragging=-1;
                const float t=k.t;
                record(held);
                key=-1;
                for (int n=0;n<int(tracks[track].keys.size());++n) if (tracks[track].keys[n].t==t) key=n;
            }
        }
        if (scrub) {
            if (ImGui::IsMouseDown(0)) { if (now!=at || rest_.empty()) { now=at; show(); } }
            else { scrub=false; if (!GameView::live()) rest(); }
        }
        if (ImGui::BeginDragDropTarget()) { // a sound from the library makes its key
            if (auto* load=ImGui::AcceptDragDropPayload("GRE_NAME")) {
                const std::string got=static_cast<const char*>(load->Data);
                if (row>=0 && row<int(tracks.size()) && find(tracks[row].kind)->words) { now=at; stamp(row,got); }
                else note="Drop it on a track with sounds or animations";
            }
            ImGui::EndDragDropTarget();
        }
        if (ImGui::IsWindowFocused() && !ImGui::GetIO().WantTextInput) {
            if (ImGui::IsKeyPressed(ImGuiKey_Delete)) erase();
            if (ImGui::IsKeyPressed(ImGuiKey_Space)) { if (running) pause(); else play(); }
        }
    }
public:
    static Timeline& get() { static Timeline one; return one; }
    bool open(const std::string& wanted) {
        const auto old=name;
        name=wanted;
        track=key=-1;
        if (!unpack(BP::contents(folder()/(wanted+".grtl")))) { name=old; note="The timeline can not be read"; return false; }
        now=0;
        note.clear();
        front=true;
        return true;
    }
    bool create(const std::string& wanted) {
        std::error_code ec;
        if (!TextDocument::validName(wanted.c_str()) || fs::exists(folder()/(wanted+".grtl"),ec)) { note="This name can not be used"; return false; }
        stop();
        name=wanted; tracks.clear(); track=key=-1; length=10; loop=false; hold=true;
        note.clear();
        front=true;
        write();
        return true;
    }
    void close() { rest(); running=false; }
    void draw() {
        if (!drawInScene) drawInScene=[this]{ marks(); };
        if (!beforeSceneSave) beforeSceneSave=[this]{ running=false; rest(); };
        if (running) {
            const auto t=GetTickCount64();
            now+=(t-clock)/1000.f;
            clock=t;
            if (now>=length) {
                if (loop) now=fmodf(now,length);
                else { now=length; running=false; if (ingame) ingame=false; else { show(); rest(); } }
            }
            if (running && !ingame) show();
        }
        if (sought && GetTickCount64()-sent>=40) show();
        if (ingame && !playing()) { ingame=false; running=false; }
        if (auto* beside=ImGui::FindWindowByName("Library")) if (beside->DockId) ImGui::SetNextWindowDockID(beside->DockId,ImGuiCond_FirstUseEver);
        if (front) { front=false; ImGui::SetNextWindowFocus(); }
        if ((shown=ImGui::Begin("Timeline"))) {
            bar();
            if (!name.empty()) {
                chosenKey();
                if (ImGui::BeginChild("##time",ImVec2(0,0),0,ImGuiWindowFlags_NoScrollWithMouse)) lanes();
                ImGui::EndChild();
            }
        }
        ImGui::End();
    }
    void serve(const Json& args,Json& reply,std::string& error) {
        auto str=[&](const char* k) { return args.contains(k) && args[k].is_string()?args[k].get<std::string>():std::string(); };
        if (const auto n=str("new");!n.empty() && !create(n)) { error=note; return; }
        if (const auto n=str("open");!n.empty() && !open(n)) { error=note; return; }
        if (args.contains("length")) { const auto old=pack(); length=args["length"].get<float>(); record(old); }
        if (const auto k=str("add");!k.empty() && add(k)<0) { error=note.empty()?"There is no such track":note; return; }
        if (args.contains("track")) { track=args["track"].get<int>(); if (track<0 || track>=int(tracks.size())) { track=-1; error="There is no such track"; return; } }
        if (args.contains("time")) { now=std::clamp(args["time"].get<float>(),0.f,length); if (!args.contains("key")) show(); }
        if (args.contains("key") && track>=0) {
            if (!stamp(track,str("key"))) { error=note; return; }
            if (args.contains("value")) { const auto old=pack(); tracks[track].keys[key].v=args["value"].get<std::vector<float>>(); tracks[track].keys[key].v.resize(size(tracks[track].kind)); record(old); }
        }
        if (args.value("play",false)) play();
        if (args.value("stop",false)) stop();
        if (args.value("rest",false)) rest();
        reply={{"timeline",name},{"now",now},{"running",running},{"length",length}};
        for (auto& t:tracks) reply["tracks"].push_back({{"kind",t.kind},{"target",t.target},{"keys",t.keys.size()}});
    }
};
}
