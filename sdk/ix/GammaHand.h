#pragma once
// A second pointer inside the window: a tool, a lesson or a film shows where to press and presses the real buttons, while
// the mouse of the user stays free. The events go into the same queue of ImGui that the mouse fills, so every control
// takes them as usual. Unity has this in its Test Framework (InputEventTrace), Unreal in the Automation Driver.
#include "GammaBridge.h"
#include <imgui_internal.h>

namespace GammaSDK {

class Hand {
    using Json=nlohmann::json;
    bool on=false,left=false,right=false,hooked=false;
    ImVec2 at{200,200};
    double pressed=-10; ImVec2 mark{0,0};
    std::vector<std::function<void(ImGuiIO&)>> todo;
    struct Flight { bool on=false; Fvector from,to,a,b; double begin=0,length=1; } flight;

    static double now() { return ImGui::GetTime(); }
    static float ease(double t) { t=std::clamp(t,0.,1.); return float(t*t*t*(t*(t*6-15)+10)); }

    static void before(ImGuiContext* context,ImGuiContextHook* hook) { // NewFrame has not read the events yet
        auto& h=*static_cast<Hand*>(hook->UserData);
        if (!h.on) return;
        auto& queue=context->InputEventsQueue;
        for (int i=queue.Size-1;i>=0;i--) {
            const auto type=queue[i].Type;
            if (type==ImGuiInputEventType_MousePos || type==ImGuiInputEventType_MouseButton || type==ImGuiInputEventType_MouseWheel || type==ImGuiInputEventType_Focus) queue.erase(queue.Data+i);
        }
        auto& io=ImGui::GetIO();
        io.AddMousePosEvent(h.at.x,h.at.y);
        for (auto& act:h.todo) act(io);
        h.todo.clear();
    }
    void take() {
        if (!hooked) { ImGuiContextHook hook; hook.Type=ImGuiContextHookType_NewFramePre; hook.Callback=before; hook.UserData=this; ImGui::AddContextHook(ImGui::GetCurrentContext(),&hook); hooked=true; }
        if (!on) { ImGui::GetIO().ClearInputMouse(); on=true; }
    }
    void leave() {
        if (!on) return;
        auto& io=ImGui::GetIO();
        if (left) io.AddMouseButtonEvent(0,false);
        if (right) io.AddMouseButtonEvent(1,false);
        left=right=false; on=false; todo.clear();
    }
    void press(int button,bool down) {
        (button?right:left)=down;
        todo.push_back([button,down](ImGuiIO& io) { io.AddMouseButtonEvent(button,down); });
        if (down) { pressed=now(); mark=at; }
    }

public:
    static Hand& get() { static Hand one; return one; }

    // The pointer itself, above everything
    void draw() {
        if (flight.on) {
            const double t=(now()-flight.begin)/flight.length;
            const float k=ease(t);
            Fvector p,a;
            p.lerp(flight.from,flight.to,k);
            a.lerp(flight.a,flight.b,k);
            UI->CurrentView().m_Camera.Set(a,p);
            UI->RedrawScene();
            if (t>=1) flight.on=false;
        }
        if (!on) return;
        auto* list=ImGui::GetForegroundDrawList(ImGui::GetMainViewport());
        const float since=float(now()-pressed);
        if (since<.45f) list->AddCircle(mark,10+since*60,IM_COL32(255,196,90,int(230*(1-since/.45f))),0,3);
        if (left || right) list->AddCircleFilled(at,13,IM_COL32(255,196,90,90));
        const ImVec2 arrow[]={{0,0},{0,25},{5.6f,19.6f},{9.6f,28.8f},{13.6f,27},{9.7f,18.1f},{17.6f,17.6f}};
        ImVec2 p[7];
        for (int i=0;i<7;i++) p[i]={at.x+arrow[i].x*1.15f,at.y+arrow[i].y*1.15f};
        list->AddConcavePolyFilled(p,7,IM_COL32(250,250,250,255));
        list->AddPolyline(p,7,IM_COL32(15,15,18,255),ImDrawFlags_Closed,2);
    }

    // The camera of the scene goes to a place smoothly
    void fly(const Fvector& to,const Fvector& angles,double seconds) {
        auto& camera=UI->CurrentView().m_Camera;
        flight.from=camera.GetPosition(); flight.a=camera.GetHPB(); flight.to=to; flight.b=angles;
        flight.b.x=flight.a.x+std::remainder(angles.x-flight.a.x,PI_MUL_2);
        flight.begin=now(); flight.length=seconds; flight.on=true;
    }

    // to: a point of the window; click: how many times; drag: where to pull; text and key go to the control that has the focus
    Bridge::Task serve(const Json& a) {
        const auto fail=[](std::string why) { return Bridge::Task([why](Json&,std::string& error) { error=why; return true; }); };
        const auto point=[&](const char* key,ImVec2& p) { if (!a.contains(key)) return true; const auto& v=a[key]; if (!v.is_array() || v.size()!=2 || !v[0].is_number() || !v[1].is_number()) return false; p={v[0].get<float>(),v[1].get<float>()}; return true; };
        const auto number=[&](const char* key,double otherwise) { return a.contains(key) && a[key].is_number() ? a[key].get<double>() : otherwise; };
        if (a.contains("off")) { leave(); return [](Json& reply,std::string&) { reply={{"off",true}}; return true; }; }
        static const std::map<std::string,ImGuiKey> keys={{"enter",ImGuiKey_Enter},{"escape",ImGuiKey_Escape},{"delete",ImGuiKey_Delete},{"tab",ImGuiKey_Tab},{"backspace",ImGuiKey_Backspace},{"down",ImGuiKey_DownArrow},{"up",ImGuiKey_UpArrow},{"a",ImGuiKey_A},{"s",ImGuiKey_S},{"z",ImGuiKey_Z},{"y",ImGuiKey_Y},{"f",ImGuiKey_F}};
        ImVec2 to=at,pull;
        if (!point("to",to) || !point("drag",pull)) return fail("to and drag are two numbers");
        const auto key=a.contains("key") && a["key"].is_string() ? a["key"].get<std::string>() : std::string();
        if (!key.empty() && !keys.count(key)) return fail("No such key");
        const auto text=a.contains("text") && a["text"].is_string() ? a["text"].get<std::string>() : std::string();
        const bool dragged=a.contains("drag"),ctrl=a.contains("ctrl") && a["ctrl"]==true;
        const int clicks=(int)number("click",0),button=a.contains("right") && a["right"]==true;
        const double wheel=number("scroll",0),seconds=std::clamp(number("seconds",.7),.01,30.),hold=std::clamp(number("pull_seconds",1.2),.05,30.);
        take();
        struct Step { double begin; int stage=0,done=0; size_t letter=0; ImVec2 from; };
        auto step=std::make_shared<Step>(); step->begin=now(); step->from=at;
        return [=,this](Json& reply,std::string&) {
            const double t=now()-step->begin;
            const auto next=[&]{ step->stage++; step->begin=now(); };
            switch (step->stage) {
            case 0: { const float k=ease(t/seconds); at={step->from.x+(to.x-step->from.x)*k,step->from.y+(to.y-step->from.y)*k}; if (t>=seconds) next(); return false; }
            case 1: if (t<.12) return false; if (dragged) { press(button,true); next(); } else if (step->done<clicks) { press(button,true); step->stage=2; step->begin=now(); } else step->stage=5; return false;
            case 2: if (dragged) { if (t<.15) return false; const float k=ease((t-.15)/hold); at={to.x+(pull.x-to.x)*k,to.y+(pull.y-to.y)*k}; if (t<hold+.35) return false; press(button,false); step->stage=5; return false; }
                if (t<.07) return false; press(button,false); step->done++; step->stage=step->done<clicks?3:5; step->begin=now(); return false;
            case 3: if (t<.05) return false; step->stage=1; step->begin=now()-.2; return false;
            case 5: { // text letter by letter, so that it is seen
                if (wheel!=0 && step->done>=0) { const float w=(float)wheel; todo.push_back([w](ImGuiIO& io) { io.AddMouseWheelEvent(0,w); }); step->done=-1; }
                if (step->letter<text.size()) { if (t<.05) return false; size_t n=1; while (step->letter+n<text.size() && (text[step->letter+n]&0xC0)==0x80) n++; const auto c=text.substr(step->letter,n); todo.push_back([c](ImGuiIO& io) { io.AddInputCharactersUTF8(c.c_str()); }); step->letter+=n; step->begin=now(); return false; }
                if (!key.empty()) { const auto k=keys.at(key); todo.push_back([k,ctrl](ImGuiIO& io) { if (ctrl) { io.AddKeyEvent(ImGuiMod_Ctrl,true); io.AddKeyEvent(ImGuiKey_LeftCtrl,true); } io.AddKeyEvent(k,true); }); }
                step->stage=6; step->begin=now(); return false; }
            case 6: if (t<.08) return false; if (!key.empty()) { const auto k=keys.at(key); todo.push_back([k,ctrl](ImGuiIO& io) { io.AddKeyEvent(k,false); if (ctrl) { io.AddKeyEvent(ImGuiKey_LeftCtrl,false); io.AddKeyEvent(ImGuiMod_Ctrl,false); } }); }
                step->stage=7; step->begin=now(); return false;
            default: if (t<.05) return false; reply={{"at",{at.x,at.y}}}; return true;
            }
        };
    }
};

inline Bridge::Task Bridge::handTask(const Json& args) { return Hand::get().serve(args); }
inline void Bridge::fly(const Fvector& to,const Fvector& angles,double seconds) { Hand::get().fly(to,angles,seconds); }
inline const bool handPanel=[] { drawPanels.push_back([] { Hand::get().draw(); }); return true; }();

}
