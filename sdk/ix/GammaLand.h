#pragma once
// The land between the regions of the big world. As the layers of a landscape in Unreal: below lies what is calculated,
// slopes up to the edges of the regions, above it the strokes of the author, and a new calculation does not wipe them.
// The rules and the strokes are rawdata/land.json of the project, tools/world-land.mjs makes the ground out of them.
// The ground inside of a region belongs to the region and does not change.
#include "GammaNature.h"

namespace GammaSDK {
class Land {
    using Json=nlohmann::json;
    enum Kind { Raise,Lower,Flat,Calm };
    static constexpr const char* names[]={"Raise","Lower","Level","Smooth"};
    struct Stroke { std::string kind; float x=0,z=0,r=0,v=0; };
    struct Fault { bool hole=false; float x=0,y=0,z=0,high=0; int area=0; std::string who; };
    static constexpr int NX=1120,NZ=2464; // the grid of world-cut.mjs
    static constexpr float CELL=4,X0=-1920,Z0=-1072;
    std::vector<Stroke> strokes;
    std::vector<Fault> faults;
    std::vector<float> ground,shape; // calculated, and with the strokes
    std::vector<u8> fixed;
    float slope=.5f,high=14,trees=1.1f,radius=14,power=1.5f,level=0;
    int kind=Raise,chosen=-1,built=0;
    bool known=false,paint=false,stroke=false,front=false,later=false,good=false;
    std::string before,note,step;
    Fvector last{};
    HANDLE process=nullptr;
    fs::path report;
    float part=0;

    static fs::path tools() { string_path root; FS.update_path(root,"$gre_nodes$",""); std::error_code ec; return fs::weakly_canonical(fs::path(root)/".."/".."/"tools",ec); }
    static fs::path work() { return tools()/".."/".build"/"world"; }
    static fs::path file() { return fs::current_path()/"rawdata"/"land.json"; }
    template<class T> static std::vector<T> numbers(const char* name) {
        std::vector<T> out;
        std::ifstream in(work()/"land"/name,std::ios::binary);
        out.resize(size_t(NX)*NZ);
        if (!in || !in.read(reinterpret_cast<char*>(out.data()),out.size()*sizeof(T))) out.clear();
        return out;
    }
    std::string pack() const {
        Json j={{"slope",slope},{"high",high},{"trees",trees},{"strokes",Json::array()}};
        auto round=[](float v) { return std::round(v*100.f)/100.; };
        for (auto& s:strokes) j["strokes"].push_back({s.kind,round(s.x),round(s.z),round(s.r),round(s.v)});
        for (auto* k:{"slope","high","trees"}) j[k]=round(j[k].get<float>());
        return j.dump();
    }
    void unpack(const std::string& text) {
        const auto j=Json::parse(text,nullptr,false);
        if (!j.is_object()) return;
        auto rule=[&](const char* k,float& v) { if (j.contains(k) && j[k].is_number()) v=j[k].get<float>(); };
        rule("slope",slope); rule("high",high); rule("trees",trees);
        strokes.clear();
        if (j.contains("strokes") && j["strokes"].is_array()) for (auto& s:j["strokes"]) if (s.is_array() && s.size()==5 && s[0].is_string()) strokes.push_back({s[0].get<std::string>(),s[1].get<float>(),s[2].get<float>(),s[3].get<float>(),s[4].get<float>()});
        shape=ground;
        for (auto& s:strokes) press(s);
        UI->RedrawScene();
    }
    bool write() {
        std::error_code ec;
        fs::create_directories(file().parent_path(),ec);
        std::ofstream out(file(),std::ios::binary|std::ios::trunc);
        out<<pack();
        return bool(out);
    }
    void read() {
        known=true;
        ground=numbers<float>("height.auto.bin");
        fixed=numbers<u8>("known.bin");
        if (fixed.empty()) ground.clear();
        shape=ground;
        std::ifstream in(file(),std::ios::binary);
        if (in) unpack(std::string(std::istreambuf_iterator<char>(in),{}));
        built=int(strokes.size());
        look();
    }
    void look() {
        faults.clear(); chosen=-1;
        std::ifstream in(work()/"seams.json",std::ios::binary);
        const auto j=in?Json::parse(in,nullptr,false):Json();
        if (j.is_array()) for (auto& e:j) {
            if (e.value("edge",0)) continue;
            Fault f;
            f.hole=e.value("kind",std::string())=="hole"; f.x=e.value("x",0.f); f.y=e.value("y",0.f); f.z=e.value("z",0.f); f.high=e.value("h",0.f); f.area=e.value("squares",0)*4;
            if (e.contains("who")) for (auto& w:e["who"]) f.who+=(f.who.empty()?"":" ")+w.get<std::string>();
            faults.push_back(std::move(f));
        }
    }
    // The same as in world-rims.mjs
    void press(const Stroke& s) {
        if (shape.empty() || s.r<=0) return;
        const int i0=std::max(1,int(ceilf((s.x-s.r-X0)/CELL))),i1=std::min(NX-2,int(floorf((s.x+s.r-X0)/CELL))),j0=std::max(1,int(ceilf((s.z-s.r-Z0)/CELL))),j1=std::min(NZ-2,int(floorf((s.z+s.r-Z0)/CELL)));
        std::vector<std::pair<int,float>> put;
        for (int j=j0;j<=j1;++j) for (int i=i0;i<=i1;++i) {
            const int q=j*NX+i;
            const float d=hypotf(X0+i*CELL-s.x,Z0+j*CELL-s.z)/s.r;
            if (d>=1 || fixed[q]) continue;
            const float t=1-d,w=t*t*(3-2*t),h=shape[q];
            put.push_back({q,s.kind=="raise"?h+s.v*w:s.kind=="flat"?h+(s.v-h)*std::min(1.f,w*2):h+((shape[q-1]+shape[q+1]+shape[q-NX]+shape[q+NX])/4-h)*w});
        }
        for (auto& [q,y]:put) shape[q]=y;
    }
    float height(float x,float z) const {
        if (shape.empty()) return 0;
        const float u=std::clamp((x-X0)/CELL,0.f,NX-1.001f),v=std::clamp((z-Z0)/CELL,0.f,NZ-1.001f);
        const int i=int(u),j=int(v),q=j*NX+i;
        const float a=u-i,b=v-j;
        return (shape[q]*(1-a)+shape[q+1]*a)*(1-b)+(shape[q+NX]*(1-a)+shape[q+NX+1]*a)*b;
    }
    void add(int what,float x,float z,float r,float v) {
        Stroke s{what==Flat?"flat":what==Calm?"calm":"raise",x,z,r,what==Lower?-v:v};
        strokes.push_back(s);
        press(s);
        UI->RedrawScene();
    }
    void finish() {
        const auto now=pack();
        if (now==before) return;
        history.edit(this,0,before,now,[this](const std::string& t) { unpack(t); write(); },false,History::Kind::Property);
        if (!write()) note="rawdata/land.json can not be written";
    }

    // The calculation, a process beside the editor ------------------------------------------------------------------------
    bool launch(const wchar_t* what) {
        if (process) { note="It is calculated already"; return false; }
        if (wcscmp(what,L"check") && playing()) { note="Stop the game first, it holds the world"; return false; }
        const auto tool=tools()/"world-land.mjs";
        std::error_code ec;
        if (!fs::exists(tool,ec) || !fs::exists(work()/"land"/"height.bin",ec)) { note="The whole world is not prepared"; return false; }
        if (!write()) { note="rawdata/land.json can not be written"; return false; }
        report=fs::temp_directory_path(ec)/("clair-land-"+std::to_string(GetCurrentProcessId())+".txt");
        SECURITY_ATTRIBUTES inherit{sizeof(inherit),nullptr,TRUE};
        const HANDLE log=CreateFileW(report.c_str(),GENERIC_WRITE,FILE_SHARE_READ|FILE_SHARE_WRITE,&inherit,CREATE_ALWAYS,0,nullptr);
        STARTUPINFOW si{sizeof(si)};
        si.dwFlags=STARTF_USESTDHANDLES;
        si.hStdOutput=si.hStdError=log;
        PROCESS_INFORMATION pi{};
        auto line=L"node \""+tool.wstring()+L"\" \""+file().wstring()+L"\" "+what;
        const BOOL begun=CreateProcessW(nullptr,line.data(),nullptr,nullptr,TRUE,CREATE_NO_WINDOW|BELOW_NORMAL_PRIORITY_CLASS,nullptr,nullptr,&si,&pi);
        if (log!=INVALID_HANDLE_VALUE) CloseHandle(log);
        if (!begun) { note="Node did not start, it has to be installed"; return false; }
        CloseHandle(pi.hThread);
        process=pi.hProcess;
        later=wcscmp(what,L"check")!=0; good=false; step="Starting"; part=0; paint=false;
        note.clear();
        return true;
    }
    void wait() {
        if (!process) return;
        static ULONGLONG looked=0;
        const bool over=WaitForSingleObject(process,0)==WAIT_OBJECT_0;
        if (!over && GetTickCount64()-looked<300) return;
        looked=GetTickCount64();
        std::ifstream in(report,std::ios::binary);
        std::string bad;
        bool done=false;
        for (std::string l;std::getline(in,l);) {
            while (!l.empty() && isspace(u8(l.back()))) l.pop_back();
            int a=0,b=0,at=0;
            if (sscanf_s(l.c_str(),"step %d/%d %n",&a,&b,&at)==2 && b) { step=l.substr(at); part=float(a-1)/b; }
            else if (l=="done") done=true;
            else if (l.rfind("failed",0)==0) bad=l.substr(6);
        }
        if (!over) return;
        CloseHandle(process);
        process=nullptr;
        good=done;
        if (!done) { note="Not finished:"+(bad.empty()?std::string(" Node has stopped"):bad); return; }
        note=later?"The land is ready, the game takes it with the next start":"";
        read();
        if (later) Regions::get().again();
    }

    // The scene ----------------------------------------------------------------------------------------------------------
    static bool point(const Fvector& p,ImVec2& out) {
        const auto& r=MainForm->GetRenderForm()->GetRect();
        Fvector4 o;
        EDevice->mFullTransform.transform(o,Fvector4().set(p.x,p.y,p.z,1));
        if (o.w<=.1f) return false;
        Fvector s;
        EDevice->mFullTransform.transform(s,p);
        if (s.z<=0 || s.z>=1) return false;
        out=ImVec2(r.left+(s.x*.5f+.5f)*r.right,r.top+(.5f-s.y*.5f)*r.bottom);
        return true;
    }
    // The new ground as a net, until it is made
    void net(ImDrawList* draw) const {
        if (int(strokes.size())<=built || shape.empty()) return;
        const auto eye=EDevice->vCameraPosition;
        std::set<int> all;
        for (size_t k=built;k<strokes.size() && all.size()<5000;++k) {
            const auto& s=strokes[k];
            if (hypotf(s.x-eye.x,s.z-eye.z)>s.r+250) continue;
            for (int j=int((s.z-s.r-Z0)/CELL);j<=int((s.z+s.r-Z0)/CELL)+1;++j) for (int i=int((s.x-s.r-X0)/CELL);i<=int((s.x+s.r-X0)/CELL)+1;++i) if (i>0 && j>0 && i<NX-1 && j<NZ-1) all.insert(j*NX+i);
        }
        for (const int q:all) {
            const Fvector a=Fvector().set(X0+q%NX*CELL,shape[q]+.1f,Z0+q/NX*CELL);
            ImVec2 p,r;
            if (!point(a,p)) continue;
            for (const int e:{1,NX}) if (all.count(q+e) && point(Fvector().set(X0+(q+e)%NX*CELL,shape[q+e]+.1f,Z0+(q+e)/NX*CELL),r)) draw->AddLine(p,r,fabsf(shape[q]-ground[q])>.05f?IM_COL32(240,190,90,220):IM_COL32(200,200,200,90),1.2f);
        }
    }
    void brush() {
        const auto& io=ImGui::GetIO();
        if (!sceneShown || !sceneShown() || UI->IsPlayInEditor()) { paint=paint && UI->ViewID==0; return; }
        if (!paint && int(strokes.size())<=built) return;
        const auto& r=MainForm->GetRenderForm()->GetRect();
        const bool works=paint && !io.KeyShift && !ImGui::IsMouseDown(1) && !ImGui::IsMouseDown(2);
        if (paint && ImGui::IsKeyPressed(ImGuiKey_Escape)) { paint=false; return; }
        Ivector2 at;
        const bool over=works && Placer::under(at);
        ImGui::SetNextWindowPos(ImVec2(float(r.left),float(r.top)));
        ImGui::SetNextWindowSize(ImVec2(float(r.right),float(r.bottom)));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding,ImVec2(0,0));
        ImGuiWindowFlags flags=ImGuiWindowFlags_NoDecoration|ImGuiWindowFlags_NoBackground|ImGuiWindowFlags_NoDocking|ImGuiWindowFlags_NoMove|ImGuiWindowFlags_NoSavedSettings|ImGuiWindowFlags_NoFocusOnAppearing;
        if (!over && !stroke) flags|=ImGuiWindowFlags_NoInputs;
        if (ImGui::Begin("##land",nullptr,flags)) {
            net(ImGui::GetWindowDrawList());
            if (over || stroke) {
                ImGui::InvisibleButton("##area",ImVec2(std::max(1.f,float(r.right)),std::max(1.f,float(r.bottom))));
                const bool held=ImGui::IsItemActive();
                if (ImGui::IsItemHovered() && io.MouseWheel) radius=std::clamp(radius*powf(1.15f,io.MouseWheel),6.f,120.f);
                Fvector from,along,p,n;
                UI->CurrentView().m_Camera.MouseRayFromPoint(from,along,at);
                if (Regions::get().hit(from,along,p,n)) {
                    const int now=io.KeyCtrl && kind<=Lower?Raise+Lower-kind:kind;
                    if (held) {
                        if (!stroke) { stroke=true; before=pack(); last.set(1e9f,0,0); level=height(p.x,p.z); }
                        if (p.distance_to(last)>radius*.5f) { last=p; add(now,p.x,p.z,radius,now==Flat?level:power); }
                    }
                    ImVec2 line[49];
                    int count=0;
                    for (int k=0;k<48;++k) { const float a=k/48.f*PI_MUL_2,x=p.x+cosf(a)*radius,z=p.z+sinf(a)*radius; if (point(Fvector().set(x,height(x,z)+.3f,z),line[count])) ++count; }
                    if (count>2) ImGui::GetWindowDrawList()->AddPolyline(line,count,IM_COL32(240,190,90,255),count==48?ImDrawFlags_Closed:0,2.5f);
                }
                if (stroke && !held) { stroke=false; finish(); }
            }
        }
        ImGui::End();
        ImGui::PopStyleVar();
    }
    void go(int k) { chosen=k; Regions::get().fly(faults[k].x,faults[k].z); }
    static ImU32 color(const Fault& f) { return f.hole?IM_COL32(230,110,90,255):IM_COL32(240,190,90,255); }
public:
    static Land& get() { static Land one; return one; }
    void draw() {
        if (!Project::get().world()) return;
        if (!known) read();
        wait();
        if (auto* beside=ImGui::FindWindowByName("Library")) if (beside->DockId) ImGui::SetNextWindowDockID(beside->DockId,ImGuiCond_FirstUseEver);
        if (front) { front=false; ImGui::SetNextWindowFocus(); }
        if (ImGui::Begin("Land")) {
            if (process) {
                ImGui::ProgressBar(part,ImVec2(-1,0),step.c_str());
            } else {
                if (ImGui::Button("Join the regions")) launch(L"join");
                if (ImGui::IsItemHovered()) ImGui::SetTooltip("Slopes up to every open edge, no land on roofs and rocks, no trees in the air. Some minutes, the game has to be stopped");
                const int fresh=int(strokes.size())-built;
                ImGui::SameLine(); ImGui::BeginDisabled(!fresh);
                if (ImGui::Button("Make the strokes")) launch(L"strokes");
                ImGui::EndDisabled();
                ImGui::SameLine(); if (ImGui::Button("Look for faults")) launch(L"check");
                auto rule=[&](const char* id,float& v,float a,float b,const char* f,const char* tip) { ImGui::SameLine(); ImGui::SetNextItemWidth(150); if (ImGui::IsItemActivated()) before=pack(); ImGui::SliderFloat(id,&v,a,b,f); if (ImGui::IsItemActivated()) before=pack(); if (ImGui::IsItemDeactivatedAfterEdit()) finish(); if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s",tip); };
                rule("##slope",slope,.2f,1.2f,"slope %.2f","How steep the land climbs to an edge");
                rule("##high",high,0,30,"edges up to %.0f m","A higher edge is a rock and stays one");
                rule("##trees",trees,.3f,5,"trees from %.1f m","A tree that hangs higher is taken away");
                if (!note.empty()) { ImGui::SameLine(); ImGui::TextUnformatted(note.c_str()); }
            }
            ImGui::BeginDisabled(process || ground.empty());
            if (ImGui::Checkbox("Paint",&paint) && paint) note.clear();
            for (int k=0;k<4;++k) { ImGui::SameLine(); if (ImGui::RadioButton(names[k],kind==k)) kind=k; }
            ImGui::SameLine(); ImGui::SetNextItemWidth(130); ImGui::SliderFloat("##radius",&radius,6,120,"radius %.0f m");
            if (kind<=Lower) { ImGui::SameLine(); ImGui::SetNextItemWidth(130); ImGui::SliderFloat("##power",&power,.2f,10,"by %.1f m"); }
            ImGui::EndDisabled();
            ImGui::SameLine(); ImGui::TextDisabled("%d strokes. Ctrl turns it over, the wheel changes the radius, Shift flies",int(strokes.size()));
            if (ImGui::BeginChild("##faults")) {
                if (faults.empty()) ImGui::TextDisabled("No faults");
                ImGuiListClipper clip;
                clip.Begin(int(faults.size()));
                while (clip.Step()) for (int k=clip.DisplayStart;k<clip.DisplayEnd;++k) {
                    const auto& f=faults[k];
                    ImGui::PushID(k);
                    const auto p=ImGui::GetCursorScreenPos();
                    ImGui::GetWindowDrawList()->AddCircleFilled(ImVec2(p.x+7,p.y+ImGui::GetTextLineHeight()*.5f),4,color(f));
                    ImGui::SetCursorPosX(ImGui::GetCursorPosX()+18);
                    char text[200];
                    if (f.hole) snprintf(text,sizeof(text),"Hole, %d m2   %.0f, %.0f   %s",f.area,f.x,f.z,f.who.c_str());
                    else snprintf(text,sizeof(text),"Step of %.1f m, %d m2   %.0f, %.0f   %s",f.high,f.area,f.x,f.z,f.who.c_str());
                    if (ImGui::Selectable(text,chosen==k)) go(k);
                    ImGui::PopID();
                }
            }
            ImGui::EndChild();
        }
        ImGui::End();
        brush();
    }
    // {} rules, strokes and faults; rules slope high trees; {"raise"|"lower"|"level"|"smooth":[x,z],"radius":m,"by":m,"to":y}; "make":"join"|"strokes"|"check"
    Bridge::Task serve(const Json& a) {
        auto fail=[](std::string why) { return Bridge::Task([why](Json&,std::string& error) { error=why; return true; }); };
        if (!Project::get().world()) return fail("This project does not stand on the big world");
        if (!known) read();
        if (a.value("show",Json(false))==Json(true)) front=true;
        if (process) return fail("It is calculated already: "+step);
        auto number=[&](const char* k,float& v,float lo,float hi) { if (a.contains(k) && a[k].is_number()) { v=std::clamp(a[k].get<float>(),lo,hi); return true; } return false; };
        before=pack();
        number("slope",slope,.2f,1.2f); number("high",high,0,30); number("trees",trees,.3f,5);
        number("radius",radius,6,120); number("by",power,.2f,10);
        constexpr const char* keys[]={"raise","lower","level","smooth"};
        for (int k=0;k<4;++k) if (a.contains(keys[k])) {
            const auto& p=a[keys[k]];
            if (!p.is_array() || p.size()!=2 || !p[0].is_number() || !p[1].is_number()) return fail("x and z are needed");
            if (ground.empty()) return fail("Join the regions first");
            const float x=p[0].get<float>(),z=p[1].get<float>();
            float to=height(x,z);
            number("to",to,-300,500);
            add(k,x,z,radius,k==Flat?to:power);
        }
        finish();
        const auto make=a.contains("make") && a["make"].is_string()?a["make"].get<std::string>():"";
        if (!make.empty() && !launch(make=="join"?L"join":make=="strokes"?L"strokes":L"check")) return fail(note);
        const int limit=a.contains("faults") && a["faults"].is_number()?std::clamp(a["faults"].get<int>(),0,500):20;
        return [this,limit,begun=!make.empty()](Json& reply,std::string& error) {
            wait();
            if (process) return false;
            if (begun && !good) { error=note; return true; }
            int holes=0;
            for (auto& f:faults) holes+=f.hole;
            reply={{"slope",slope},{"high",high},{"trees",trees},{"strokes",strokes.size()},{"not_made",int(strokes.size())-built},{"holes",holes},{"steps",int(faults.size())-holes},{"faults",Json::array()}};
            for (auto& f:faults) { if (int(reply["faults"].size())>=limit) break; reply["faults"].push_back({{"what",f.hole?"hole":"step"},{"x",f.x},{"y",f.y},{"z",f.z},{"high",f.high},{"area",f.area},{"regions",f.who}}); }
            return true;
        };
    }
};
inline Bridge::Task Bridge::landTask(const Json& args) { return Land::get().serve(args); }
inline const bool landPanel=[] { drawPanels.push_back([] { Land::get().draw(); }); return true; }();
}
