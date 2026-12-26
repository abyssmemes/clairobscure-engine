#pragma once
// The page of the running game. The engine is a process of its own, its borderless window belongs to the editor and is
// kept exactly over the page, like the embedded game of Godot 4.4. A fall of the scene does not close the editor.
#include "GammaAsset.h"
#include "GammaLink.h"
#include "GammaProgress.h"
#include "imgui_internal.h"

namespace GammaSDK {
bool playing();
bool startGame(const char* level);
void stopGame();
const char* worldFolder();

// Where the game stands, shared with PlayView which starts and ends the process.
struct Stage {
    HWND host=nullptr,window=nullptr;
    DWORD process=0;
    RECT rect{};
    Link link;
    std::string level; // the scene that the game was started from, nothing for the big world
    bool fell=false; // the last run ended with an error
    void reset() { link.close(); window=nullptr; process=0; }
};
inline Stage stage;

// Opens a script of the running game at a line, set by the workspace
inline std::function<void(const std::string& file,const std::string& path,int line,const std::string& mark)> openScript;

class GameView: public Asset {
    using Json=nlohmann::json;
    Json state,things=Json::array(),thing,errors=Json::array(),news;
    int revision=0,chosenError=0,chosenPlace=0;
    bool stopOnError=true;
    ULONGLONG nextErrors=0;
    std::string note;
    char filter[64]{},section[128]{},command[256]{};
    int kind=0;
    Progress progress;
    bool forward=false; // the scene takes the keys when it comes out
    float hour=12,speed=1,radius=100;
    bool wanted=false,shown=false,placed=false,hourHeld=false;
    std::string level;
    ULONGLONG nextState=0,nextThings=0,nextThing=0,nextLook=0;
    std::string region;
    static inline GameView* self=nullptr;

    static std::string text(const Json& from,const char* key) {
        auto it=from.find(key);
        return it!=from.end() && it->is_string()?it->get<std::string>():std::string();
    }
    static double number(const Json& from,const char* key,double other=0) {
        auto it=from.find(key);
        return it!=from.end() && it->is_number()?it->get<double>():other;
    }
    static bool flag(const Json& from,const char* key) {
        auto it=from.find(key);
        return it!=from.end() && it->is_boolean() && it->get<bool>();
    }
    static std::string quote(const std::string& s) {
        std::string out="\"";
        for (char c:s) { if (c=='"' || c=='\\') out+='\\'; if (c!='\n' && c!='\r') out+=c; }
        return out+'"';
    }
    void ask(const std::string& code) {
        stage.link.run(code,[](bool ok,const std::string& answer) {
            if (!self) return;
            const auto reply=Json::parse(answer,nullptr,false);
            if (!ok) self->note=answer;
            else if (reply.is_object() && reply.contains("error")) self->note=text(reply,"error");
            else self->note.clear();
            self->nextState=self->nextThings=self->nextThing=0;
        });
    }
    void fetch(const std::string& code,Json GameView::* target) {
        stage.link.run(code,[target](bool ok,const std::string& answer) {
            if (!self || !ok) return;
            auto reply=Json::parse(answer,nullptr,false);
            if (!reply.is_discarded()) self->*target=std::move(reply);
        });
    }
    bool ready() const { return flag(state,"ready"); }

    void poll() {
        const auto now=GetTickCount64();
        if (stage.process && !stage.link.open()) stage.link.connect(stage.process);
        stage.link.pump();
        if (!stage.link.open()) { state=Json(); things=Json::array(); thing=Json(); return; }
        if (progress.on || stage.link.busy()>6) return; // loading, the game will answer when it can
        if (now>=nextErrors) { nextErrors=now+250; fetch("live.errors("+std::to_string(revision)+")",&GameView::news); }
        if (news.is_object()) learn();
        if (now>=nextState) { nextState=now+250; fetch("gre_live and gre_live.state()",&GameView::state); }
        if (!ready()) return;
        if (now>=nextThings) {
            nextThings=now+1500;
            static const char* kinds[]={"nil","\"person\"","\"beast\"","\"anomaly\"","\"thing\""};
            fetch("gre_live.near("+std::to_string(int(radius))+","+kinds[kind]+")",&GameView::things);
        }
        const int chosen=int(number(state,"chosen",-1));
        if (chosen<0) thing=Json();
        else if (now>=nextThing) { nextThing=now+400; fetch("gre_live.about("+std::to_string(chosen)+")",&GameView::thing); }
    }

    void learn() {
        const auto was=errors.size();
        revision=int(number(news,"revision"));
        stopOnError=flag(news,"stop");
        errors=news.value("errors",Json::array());
        news=Json();
        if (errors.size()>was) { chosenError=int(errors.size())-1; chosenPlace=0; }
        chosenError=std::min(chosenError,std::max(int(errors.size())-1,0));
    }
    static std::string where(const Json& place) {
        return text(place,"file")+":"+std::to_string(int(number(place,"line")));
    }
    static std::string brief(const Json& error) { // without the path in front, the place stands beside
        const auto all=text(error,"text");
        const auto end=all.find(": ",3);
        return end!=std::string::npos && end && isdigit((unsigned char)all[end-1])?all.substr(end+2):all;
    }
    void go(const Json& error,const Json& place) {
        if (openScript) openScript(text(place,"file"),text(place,"path"),int(number(place,"line")),brief(error));
    }
    // Errors of scripts under the picture: the list, the way to the error and the values there, as in Godot
    void trouble(float height) {
        if (!ImGui::BeginChild("##errors",ImVec2(0,height),ImGuiChildFlags_Borders)) { ImGui::EndChild(); return; }
        int all=0;
        for (auto& e:errors) all+=int(number(e,"count"));
        ImGui::AlignTextToFramePadding();
        ImGui::Text("Script errors: %d",all);
        ImGui::SameLine();
        if (ImGui::Button("Clear")) {
            if (stage.link.open()) ask("live.forget()");
            errors=Json::array();
            chosenError=chosenPlace=0;
        }
        ImGui::SameLine();
        ImGui::BeginDisabled(!stage.link.open());
        if (ImGui::Checkbox("Pause on error",&stopOnError)) ask(stopOnError?"live.stop_on_error(true)":"live.stop_on_error(false)");
        ImGui::EndDisabled();
        if (errors.empty()) { ImGui::EndChild(); return; }
        if (ImGui::BeginTable("##trouble",3,ImGuiTableFlags_Resizable|ImGuiTableFlags_BordersInnerV,ImVec2(0,ImGui::GetContentRegionAvail().y))) {
            ImGui::TableSetupColumn("list",ImGuiTableColumnFlags_WidthStretch,2.2f);
            ImGui::TableSetupColumn("way",ImGuiTableColumnFlags_WidthStretch,1.2f);
            ImGui::TableSetupColumn("values",ImGuiTableColumnFlags_WidthStretch,1.2f);
            ImGui::TableNextColumn();
            ImGui::BeginChild("##list");
            for (int i=int(errors.size())-1;i>=0;--i) {
                const auto& e=errors[i];
                const auto& way=e["way"];
                const int count=int(number(e,"count"));
                const auto line=(way.empty()?std::string():where(way[0])+"  ")+brief(e)+(count>1?"  x"+std::to_string(count):"");
                ImGui::PushID(i);
                if (ImGui::Selectable(line.c_str(),i==chosenError,ImGuiSelectableFlags_AllowDoubleClick)) {
                    chosenError=i;
                    chosenPlace=0;
                    if (ImGui::IsMouseDoubleClicked(0) && !way.empty()) go(e,way[0]);
                }
                if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s",text(e,"text").c_str());
                ImGui::PopID();
            }
            ImGui::EndChild();
            const auto& e=errors[chosenError];
            const auto& way=e["way"];
            chosenPlace=std::min(chosenPlace,std::max(int(way.size())-1,0));
            ImGui::TableNextColumn();
            ImGui::BeginChild("##way");
            for (int i=0;i<int(way.size());++i) {
                const auto name=text(way[i],"name");
                ImGui::PushID(i);
                if (ImGui::Selectable((where(way[i])+(name.empty()?"":"  "+name)).c_str(),i==chosenPlace)) { chosenPlace=i; go(e,way[i]); }
                ImGui::PopID();
            }
            ImGui::EndChild();
            ImGui::TableNextColumn();
            ImGui::BeginChild("##values");
            if (!way.empty()) for (auto& v:way[chosenPlace]["values"])
                ImGui::TextUnformatted((v[0].get<std::string>()+" = "+v[1].get<std::string>()).c_str());
            ImGui::EndChild();
            ImGui::EndTable();
        }
        ImGui::EndChild();
    }

    static BOOL CALLBACK find(HWND window,LPARAM) {
        DWORD process=0;
        GetWindowThreadProcessId(window,&process);
        if (process!=stage.process || GetWindow(window,GW_OWNER)!=stage.host) return TRUE;
        stage.window=window;
        return FALSE;
    }
    // Menus of the editor open under a window that belongs to it, so their places are cut out of the picture.
    void cut(const RECT& at) {
        static std::vector<RECT> last;
        static HWND lastWindow=nullptr;
        std::vector<RECT> holes;
        auto& context=*ImGui::GetCurrentContext();
        const auto* root=ImGui::GetCurrentWindow()->RootWindowDockTree;
        const POINT origin=toScreen({0,0});
        for (auto* w:context.Windows) {
            if (!w->WasActive || w->Hidden || w->ParentWindow && !(w->Flags&ImGuiWindowFlags_Popup) && !(w->Flags&ImGuiWindowFlags_ChildMenu)) continue;
            if (w->RootWindowDockTree==root || w->DockIsActive || w->DockNodeAsHost || w->Flags&ImGuiWindowFlags_NoBringToFrontOnFocus) continue;
            RECT r{LONG(w->Pos.x)+origin.x,LONG(w->Pos.y)+origin.y,LONG(w->Pos.x+w->Size.x)+origin.x,LONG(w->Pos.y+w->Size.y)+origin.y},in;
            if (!IntersectRect(&in,&r,&at)) continue;
            OffsetRect(&in,-at.left,-at.top);
            holes.push_back(in);
        }
        const bool same=lastWindow==stage.window && holes.size()==last.size() &&
            (holes.empty() || !memcmp(holes.data(),last.data(),holes.size()*sizeof(RECT)));
        if (same) return;
        last=holes;
        lastWindow=stage.window;
        if (holes.empty()) { SetWindowRgn(stage.window,nullptr,TRUE); return; }
        HRGN whole=CreateRectRgn(0,0,at.right-at.left,at.bottom-at.top);
        for (auto& r:holes) {
            HRGN hole=CreateRectRgnIndirect(&r);
            CombineRgn(whole,whole,hole,RGN_DIFF);
            DeleteObject(hole);
        }
        SetWindowRgn(stage.window,whole,TRUE);
    }
    static POINT toScreen(ImVec2 at) {
        POINT p{LONG(at.x),LONG(at.y)};
        if (!(ImGui::GetIO().ConfigFlags&ImGuiConfigFlags_ViewportsEnable)) ClientToScreen(stage.host,&p);
        else if (at.x==0 && at.y==0) p={0,0};
        return p;
    }
    void look() {
        if (!stage.process || IsWindow(stage.window) || GetTickCount64()<nextLook) return;
        stage.window=nullptr;
        nextLook=GetTickCount64()+100;
        EnumWindows(find,0);
        if (stage.window) shown=placed=false;
    }
    void conceal() {
        if (stage.window && (shown || IsWindowVisible(stage.window))) ShowWindowAsync(stage.window,SW_HIDE);
        shown=false;
    }
    // A save loaded inside the game goes the same way as the start
    void load(const std::string& name) {
        progress.begin((std::filesystem::current_path()/"play"/("loading_"+name+".txt")).string());
        forward=true;
    }
    void watch() {
        look();
        if (!stage.window) return;
        const int step=int(INT_PTR(GetPropA(stage.window,"clair.loading")));
        if (!progress.on && step && step<Progress::Ready) load("save");
        progress.at(step);
    }
    void line(ImVec2 at,ImVec2 size) {
        const float share=progress.share(),width=std::min(size.x*.5f,480.f),x=at.x+(size.x-width)*.5f,y=at.y+size.y*.5f;
        auto* draw=ImGui::GetWindowDrawList();
        draw->AddRectFilled(at,ImVec2(at.x+size.x,at.y+size.y),IM_COL32(10,10,11,255));
        draw->AddRectFilled(ImVec2(x,y),ImVec2(x+width,y+4),IM_COL32(50,50,52,255));
        draw->AddRectFilled(ImVec2(x,y),ImVec2(x+width*share,y+4),IM_COL32(210,210,210,255));
        char number[8];
        snprintf(number,sizeof(number),"%d%%",int(share*100));
        const auto wide=ImGui::CalcTextSize(number);
        draw->AddText(ImVec2(at.x+(size.x-wide.x)*.5f,y-wide.y-10),IM_COL32(210,210,210,255),number);
    }
    void keepOver(ImVec2 at,ImVec2 size) {
        stage.host=HWND(ImGui::GetMainViewport()->PlatformHandleRaw);
        const POINT p=toScreen(at);
        RECT now{p.x,p.y,p.x+LONG(size.x),p.y+LONG(size.y)};
        const bool moved=memcmp(&now,&stage.rect,sizeof(now))!=0;
        stage.rect=now;
        look();
        if (!stage.window) return;
        if (progress.on) {
            // still loading: only the size is told, the page shows the line
            if (moved || !placed) SetWindowPos(stage.window,HWND_BOTTOM,now.left,now.top,now.right-now.left,now.bottom-now.top,
                SWP_NOZORDER|SWP_NOACTIVATE|SWP_ASYNCWINDOWPOS);
            placed=true;
            conceal();
            return;
        }
        if (moved || !shown) SetWindowPos(stage.window,HWND_BOTTOM,now.left,now.top,now.right-now.left,now.bottom-now.top,
            SWP_NOZORDER|SWP_NOACTIVATE|SWP_ASYNCWINDOWPOS);
        if (!shown) ShowWindowAsync(stage.window,SW_SHOWNA);
        shown=true;
        if (forward && IsWindowVisible(stage.window)) {
            forward=false;
            if (GetForegroundWindow()==stage.host) SetForegroundWindow(stage.window);
        }
        cut(now);
    }
    void button(const char* name,const char* tip,const std::string& code) {
        if (ImGui::Button(name)) ask(code);
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s",tip);
        ImGui::SameLine();
    }
    void bar() {
        if (!playing()) {
            if (worldFolder()) { if (ImGui::Button("Play world")) start(""); ImGui::SameLine(); }
            if (!region.empty()) { if (ImGui::Button("Play level")) start(region); ImGui::SameLine(); }
            ImGui::NewLine();
            return;
        }
        if (ImGui::Button("Stop")) stopGame();
        ImGui::SameLine();
        ImGui::BeginDisabled(!ready());
        const bool paused=flag(state,"paused"),free=flag(state,"free");
        button(paused?"Resume###pause":"Pause###pause","The world stands still, the camera flies on",paused?"live.pause(false)":"live.pause(true)");
        ImGui::BeginDisabled(!paused);
        button("Step","One frame forward","live.step(1)");
        ImGui::EndDisabled();
        button(free?"Player###eject":"Free camera###eject","F8 in the picture. Right button and WASD fly, left button chooses and drags",
            free?"gre_live.fly(false)":"gre_live.fly(true)");
        bool immortal=flag(state,"immortal");
        if (ImGui::Checkbox("Immortal",&immortal)) ask(immortal?"live.immortal(true)":"live.immortal(false)");
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Nothing hurts the player");
        ImGui::SameLine();
        ImGui::SetNextItemWidth(90);
        if (ImGui::SliderFloat("Speed",&speed,.1f,10.f,"x%.1f",ImGuiSliderFlags_Logarithmic)) ask("gre_live.set(\"speed\","+std::to_string(speed)+")");
        else if (!ImGui::IsItemActive()) speed=float(number(state,"speed",1));
        ImGui::SameLine();
        ImGui::SetNextItemWidth(110);
        ImGui::SliderFloat("Hour",&hour,0,23.98f,"%.1f");
        if (ImGui::IsItemDeactivatedAfterEdit()) ask("gre_live.set(\"hour\","+std::to_string(hour)+")");
        else if (!ImGui::IsItemActive()) hour=float(number(state,"hour")+number(state,"minute")/60);
        ImGui::SameLine();
        ImGui::SetNextItemWidth(150);
        const auto weather=text(state,"weather");
        if (ImGui::BeginCombo("Weather",weather.c_str())) {
            for (const char* name:{"w_clear1","w_partly1","w_cloudy1","w_cloudy2_dark","w_foggy1","w_rain1","w_storm1"})
                if (ImGui::Selectable(name,weather==name)) ask("gre_live.set(\"weather\",\""+std::string(name)+"\")");
            ImGui::EndCombo();
        }
        ImGui::SameLine();
        if (ImGui::Button("Reload")) ImGui::OpenPopup("##reload");
        if (ImGui::BeginPopup("##reload")) {
            if (ImGui::MenuItem("Settings (.ltx)")) ask("gre_live.reload_settings()");
            if (ImGui::MenuItem("Weather")) ask("gre_live.reload_weather()");
            ImGui::EndPopup();
        }
        ImGui::SameLine();
        button("Undo","Takes the last change of the scene back","gre_live.undo()");
        button("Keep changes","Without this the changes are gone when the game stops","gre_live.keep("+quote((std::filesystem::current_path()/"gamedata"/"configs"/"gre_edits.ltx").generic_string())+")");
        ImGui::EndDisabled();
        ImGui::AlignTextToFramePadding();
        if (flag(state,"dead")) ImGui::TextColored(ink(ImVec4(1,.45f,.4f,1)),"The player is dead, so scripts and blueprints stand still. Stop and play again");
        else ImGui::TextDisabled("Shift+F1 frees the mouse, a click returns it");
    }
public:
    // For the library: whether the scene runs, what lies under the pointer and the way to say something to the game
    static bool live() { return self && stage.link.open() && self->ready(); }
    static bool camera(Fvector& p,Fvector& d) { // the eyes of the running game
        if (!live() || !self->state.contains("place") || !self->state.contains("look")) return false;
        const auto &a=self->state["place"],&b=self->state["look"];
        if (a.size()!=3 || b.size()!=3) return false;
        p.set(a[0].get<float>(),a[1].get<float>(),a[2].get<float>());
        d.set(b[0].get<float>(),b[1].get<float>(),b[2].get<float>());
        return true;
    }
    static void tell(const std::string& code) { if (self && stage.link.open()) self->ask(code); }
    static bool under(float& x,float& y) {
        if (!live() || !self->shown || self->progress.on) return false;
        POINT p;
        GetCursorPos(&p);
        const auto& r=stage.rect;
        if (!PtInRect(&r,p)) return false;
        x=float(p.x-r.left)/(r.right-r.left);
        y=float(p.y-r.top)/(r.bottom-r.top);
        return true;
    }
    GameView() { self=this; }
    ~GameView() override { if (self==this) self=nullptr; if (stage.process) stopGame(); }
    void level_(const char* name) { region=name?name:""; }
    void start(const std::string& name) { level=name; wanted=true; note.clear(); errors=Json::array(); revision=chosenError=chosenPlace=0; }
    // The page is not in front: nobody has to draw the picture, the world goes on.
    void hide() {
        conceal();
    }
    void tick() {
        if (stage.fell) { stage.fell=false; note="The game has stopped because of an error"; }
        if (stage.process) watch(); else progress.on=false;
        if (stage.process || stage.link.open()) poll(); else if (!state.is_null()) { state=Json(); things=Json::array(); thing=Json(); }
    }
    // A saved script goes into the running scene at once
    static void saved(const std::filesystem::path& file) {
        if (!self || !stage.link.open()) return;
        const auto type=file.extension().string();
        if (type==".script") self->ask("gre_live.reload("+quote(file.stem().string())+")");
        else if (type==".ltx") self->ask(file.generic_string().find("/environment/")!=std::string::npos?
            "gre_live.reload_weather()":"gre_live.reload_settings()");
    }

    bool dirty() override { return false; }
    bool save() override { return true; }
    bool verifyEdit() override { return true; }
    void tools() override {}
    void center() override {
        bar();
        const auto at=ImGui::GetCursorScreenPos();
        auto size=ImGui::GetContentRegionAvail();
        if (!note.empty()) size.y-=ImGui::GetTextLineHeightWithSpacing();
        const float strip=errors.empty()?0.f:std::min(size.y*.35f,190.f);
        if (strip) size.y-=strip+ImGui::GetStyle().ItemSpacing.y;
        if (size.x>=100 && size.y>=100) {
            keepOver(at,size);
            if (wanted) {
                wanted=false;
                if (!startGame(level.empty()?nullptr:level.c_str())) note="The game did not start";
                else load(level.empty()?"world":level);
            }
        } else hide();
        ImGui::Dummy(size);
        if (progress.on && stage.process && size.x>=100 && size.y>=100) line(at,size);
        if (strip) trouble(strip);
        if (!note.empty()) ImGui::TextUnformatted(note.c_str());
    }
    void inspect() override {
        if (!ready()) return;
        if (thing.is_object()) {
            const auto id=std::to_string(int(number(thing,"id")));
            ImGui::TextUnformatted(text(thing,"name").c_str());
            if (ImGui::BeginTable("##thing",2,ImGuiTableFlags_RowBg|ImGuiTableFlags_BordersInnerV|ImGuiTableFlags_Resizable)) {
                auto row=[](const char* name,const std::string& value) {
                    if (value.empty()) return;
                    ImGui::TableNextRow();
                    ImGui::TableNextColumn(); ImGui::TextUnformatted(name);
                    ImGui::TableNextColumn(); ImGui::TextUnformatted(value.c_str());
                };
                auto digits=[](double v,const char* format) { char b[32]; snprintf(b,sizeof(b),format,v); return std::string(b); };
                row("Section",text(thing,"section"));
                row("Name",text(thing,"called"));
                row("Side",text(thing,"side"));
                if (thing.contains("rank")) row("Rank",digits(number(thing,"rank"),"%.0f"));
                if (number(thing,"health",-1)>=0) row("Health",digits(number(thing,"health")*100,"%.0f"));
                row("Job",text(thing,"job"));
                row("Scheme",text(thing,"scheme"));
                row("Now",text(thing,"goes"));
                row("Weapon",text(thing,"weapon"));
                if (thing.contains("enemy")) row("Enemy",text(thing["enemy"],"name")+", "+digits(number(thing["enemy"],"far"),"%.0f m"));
                if (thing.contains("squad")) {
                    row("Squad",text(thing["squad"],"name")+", "+digits(number(thing["squad"],"count"),"%.0f"));
                    row("Goes to",text(thing["squad"],"target"));
                }
                ImGui::EndTable();
            }
            if (ImGui::Button("Look")) ask("gre_live.look_at("+id+")");
            ImGui::SameLine();
            if (ImGui::Button("Remove")) ask("gre_live.remove("+id+")");
            ImGui::SameLine();
            if (ImGui::Button("Deselect")) ask("gre_live.choose()");
            ImGui::Separator();
        }
        ImGui::SetNextItemWidth(-60);
        const bool enter=ImGui::InputTextWithHint("##section","section, for example wpn_ak74",section,sizeof(section),ImGuiInputTextFlags_EnterReturnsTrue);
        ImGui::SameLine();
        if ((ImGui::Button("Create") || enter) && section[0]) ask("gre_live.spawn_at("+quote(section)+",.5,.5)");
        ImGui::SetNextItemWidth(110);
        if (ImGui::Combo("##kind",&kind,"Everything\0People\0Beasts\0Anomalies\0Things\0")) nextThings=0;
        ImGui::SameLine();
        ImGui::SetNextItemWidth(90);
        ImGui::SliderFloat("##radius",&radius,10,500,"%.0f m");
        ImGui::SameLine();
        ImGui::SetNextItemWidth(-1);
        ImGui::InputTextWithHint("##filter","find",filter,sizeof(filter));
        const int chosen=int(number(state,"chosen",-1));
        if (ImGui::BeginChild("##things",ImVec2(0,-ImGui::GetFrameHeightWithSpacing()))) {
            for (auto& item:things) {
                auto name=text(item,"called");
                if (name.empty()) name=text(item,"name");
                if (filter[0] && name.find(filter)==std::string::npos) continue;
                const int id=int(number(item,"id"));
                ImGui::PushID(id);
                char line[256];
                snprintf(line,sizeof(line),"%s  %.0f m",name.c_str(),number(item,"far"));
                if (ImGui::Selectable(line,id==chosen,ImGuiSelectableFlags_AllowDoubleClick)) {
                    ask("gre_live.choose("+std::to_string(id)+")");
                    if (ImGui::IsMouseDoubleClicked(0)) ask("gre_live.look_at("+std::to_string(id)+")");
                }
                ImGui::PopID();
            }
        }
        ImGui::EndChild();
        ImGui::SetNextItemWidth(-1);
        if (ImGui::InputTextWithHint("##command","Lua",command,sizeof(command),ImGuiInputTextFlags_EnterReturnsTrue) && command[0]) {
            stage.link.run(command,[](bool,const std::string& answer) { if (self) self->note=answer.substr(0,300); });
            command[0]=0;
        }
    }
};
}
