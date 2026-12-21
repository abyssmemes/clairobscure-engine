#pragma once
// Included by the editor entry point only. IX and AXR have incompatible
// engine globals. The only library shared here is the value protocol.
#include "../../engine/GammaPlayChannel.h"
#include <objbase.h>
#include <d3dx9.h>

ECORE_API void IXCapturePlayFrame();
namespace GammaSDK {
class PlayView {
    HANDLE job=nullptr, child=nullptr, mapping=nullptr;
    GammaIPC::Channel* link=nullptr;
    IDirect3DTexture9* texture=nullptr;
    bool captured=false,popup=false;
    bool checking=false,turned=false;
    unsigned pauseVisits=0,pauseFrames=0;
    void inspectPause() {
        releaseInput();
        char uuid[37]{};
        int id=0;
        auto* data=link->pauseData;
        if (sscanf_s(data,"%36s %d",uuid,37u,&id)!=2) { stop(); return; }
        auto* doc=Blueprint::locate(uuid,id);
        if (!doc) { stop(); return; }
        ImGui::SameLine();
        LONG command=ImGui::Button("Step")?2:0;
        ImGui::SameLine();
        if (ImGui::Button("Continue")) command=3;
        auto vars=strchr(data+37,' ');
        if (vars) {
            ImGui::BeginChild("##Values",{176.f,0},true);
            while (vars) {
                int slot,value;
                if (sscanf_s(vars," %d=%d",&slot,&value)!=2) { stop(); break; }
                char label[32];
                sprintf_s(label,"Slot %d",slot);
                ImGui::SetNextItemWidth(88.f);
                ImGui::InputInt(label,&value,0,0,ImGuiInputTextFlags_ReadOnly);
                vars=strchr(vars+1,' ');
            }
            ImGui::EndChild();
            ImGui::SameLine();
        }
        doc->suspended(id);
        if (link->checkpointTest && ++pauseFrames>=4) {
            if ((pauseVisits==0 && (id!=8 || data[38])) ||
                (pauseVisits==1 && (id!=9 || strcmp(data+38," 1=1"))) || pauseVisits>1) {
                Msg("! GRE unexpected breakpoint %.1023s",data);
                stop(); return;
            }
            if (pauseVisits && strstr(Core.Params,"-gamma-capture-tabs")) IXCapturePlayFrame();
            Msg("GRE graph suspended: %.1023s",data);
            command=pauseVisits++?3:2;
            pauseFrames=0;
        }
        if (command) InterlockedExchange(&link->pauseState,command);
    }
    float initialX=0;
    ULONGLONG stoppingAt=0;
    unsigned w=0,h=0,serial=0;
    DWORD lastExit=0;
    GammaPlay::Input in{};
    void releaseInput() {
        if (captured) SDL_SetWindowRelativeMouseMode(g_AppInfo.Window,false);
        captured=false;
        in={};
    }
    void cleanup() {
        releaseInput();
        if (texture) texture->Release();
        texture=nullptr;
        if (link && link->checkpointTest)
            Msg("GRE Blueprint checkpoint: stage %ld %.255s",link->graphStep,link->graphError);
        if (link) UnmapViewOfFile(link);
        link=nullptr;
        for (auto* handle:{&child,&mapping,&job}) {
            if (*handle) CloseHandle(*handle);
            *handle=nullptr;
        }
        w=h=0;
        stoppingAt=0;
    }
    bool fail(const char* source) {
        Msg("! GRE Play: %s, error=%u",source,unsigned(GetLastError()));
        cleanup();
        return false;
    }
    bool upload() {
        const unsigned width=link->width,height=link->height;
        if (!width || !height || width>4096 || height>2160 || link->serial!=serial+1) return false;
        if (!texture || w!=width || h!=height) {
            if (texture) texture->Release();
            texture=nullptr;
            const auto hr=REDevice->CreateTexture(width,height,1,0,D3DFMT_A8R8G8B8,D3DPOOL_MANAGED,&texture,nullptr);
            if (FAILED(hr)) { Msg("! GRE Play: texture %08x",hr); return false; }
            w=width; h=height;
        }
        D3DLOCKED_RECT rect{};
        if (FAILED(texture->LockRect(0,&rect,nullptr,0))) return false;
        for (unsigned y=0;y<h;++y) {
            auto* dst=static_cast<unsigned char*>(rect.pBits)+y*rect.Pitch;
            const auto* src=link->pixels+y*w*4;
            for (unsigned x=0;x<w*4;x+=4) {
                dst[x]=src[x+2]; dst[x+1]=src[x+1]; dst[x+2]=src[x]; dst[x+3]=255;
            }
        }
        if (FAILED(texture->UnlockRect(0))) return false;
        ++serial;
        if (checking) {
            if (serial==15 && link->graphs) Msg("GRE graph: %u started, clock %d -> %d",link->graphs,link->clockBefore,link->clockAfter);
            if (serial==1) initialX=link->camera.dx;
            if (serial==12) in.dx=124;
            if (serial>12 && !turned && fabsf(link->camera.dx-initialX)>.04f) {
                turned=true;
                Msg("GRE Play input: camera x=%f -> %f",initialX,link->camera.dx);
            }
        }
        if (serial==1) Msg("GRE Play frame: level=%s size=%ux%u tick=%u owner=%u population=%u",
            link->region,w,h,link->frame,link->owner,link->population);
        return true;
    }
public:
    bool running() const { return child!=nullptr; }
    void stop() {
        if (!child || stoppingAt) return;
        releaseInput();
        GammaIPC::signal(link->stopping);
        stoppingAt=GetTickCount64();
    }
    void shutdown() {
        stop();
        if (child) WaitForSingleObject(child,5000);
        cleanup();
    }
    bool start(const char* level) {
        if (running()) return false;
        unsigned graphs=0;
        if (!BP::build(graphs)) return false;
        checking=strstr(Core.Params,"-gamma-verify-play") || strstr(Core.Params,"-gamma-verify-graph");
        turned=false;
        string_path runtime;
        FS.update_path(runtime,"$gre_runtime$","GammaPlayHost.exe");
        const std::wstring exe=std::filesystem::path(runtime).wstring();
        GUID id{};
        wchar_t token[40]{};
        if (FAILED(CoCreateGuid(&id)) || !StringFromGUID2(id,token,40)) return fail("session");
        std::wstring name=std::wstring(L"Local\\GRE-")+token;
        mapping=CreateFileMappingW(INVALID_HANDLE_VALUE,nullptr,PAGE_READWRITE,0,sizeof(GammaIPC::Channel),name.c_str());
        if (!mapping || GetLastError()==ERROR_ALREADY_EXISTS) return fail("channel");
        link=static_cast<GammaIPC::Channel*>(MapViewOfFile(mapping,FILE_MAP_WRITE,0,0,sizeof(GammaIPC::Channel)));
        if (!link) return fail("view");
        link->graphs=graphs;
        pauseVisits=pauseFrames=0;
        if (!Blueprint::prepare(*link)) return fail("breakpoints or unsaved graph");
        link->checkpointTest=strstr(Core.Params,"-gamma-verify-graph")?1:0;
        link->session=id;
        link->abi=GammaPlay::version;
        link->version=GammaIPC::protocol;
        strcpy_s(link->region,level);
        if (!environment.selectScene() || environment.selected->invalid) return fail("weather source");
        if (environment.selected->enabled && !environment.selected->encode(link->weather)) return fail("weather profile");
        serial=lastExit=0;
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
        limits.BasicLimitInformation.LimitFlags=JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        job=CreateJobObjectW(nullptr,nullptr);
        if (!job || !SetInformationJobObject(job,JobObjectExtendedLimitInformation,&limits,sizeof(limits))) return fail("job");
        // Inherit the project directory, never the editor DLL search path.
        std::wstring cmd=L"\""+exe+L"\" "+token;
        if (!checking) cmd+=L" --gre-audio";
        STARTUPINFOW si{};
        si.cb=sizeof(si);
        si.dwFlags=STARTF_USESHOWWINDOW;
        si.wShowWindow=SW_HIDE;
        PROCESS_INFORMATION pi{};
        if (!CreateProcessW(exe.c_str(),cmd.data(),nullptr,nullptr,FALSE,CREATE_SUSPENDED|CREATE_NO_WINDOW,
            nullptr,nullptr,&si,&pi)) return fail("host");
        child=pi.hProcess;
        const bool launched=AssignProcessToJobObject(job,child) && ResumeThread(pi.hThread)!=DWORD(-1);
        CloseHandle(pi.hThread);
        if (!launched) { TerminateProcess(child,ERROR_PROCESS_ABORTED); return fail("attach"); }
        Msg("GRE Play started: pid=%u level=%s",unsigned(pi.dwProcessId),level);
        return true;
    }
    bool event(const SDL_Event& e) {
        if (!child) return false;
        if (e.type==SDL_EVENT_WINDOW_FOCUS_LOST) releaseInput();
        if (e.type==SDL_EVENT_KEY_DOWN || e.type==SDL_EVENT_KEY_UP) {
            if (e.type==SDL_EVENT_KEY_DOWN && !e.key.repeat) {
                if (e.key.scancode==SDL_SCANCODE_F8) releaseInput();
                if (e.key.scancode==SDL_SCANCODE_F5) stop();
            }
            return true;
        }
        if (!captured) return false;
        if (e.type==SDL_EVENT_MOUSE_MOTION) {
            in.dx+=int(e.motion.xrel); in.dy+=int(e.motion.yrel);
            return true;
        }
        if (e.type==SDL_EVENT_MOUSE_WHEEL) { in.wheel+=int(e.wheel.y*120); return true; }
        return e.type==SDL_EVENT_MOUSE_BUTTON_DOWN || e.type==SDL_EVENT_MOUSE_BUTTON_UP;
    }
    void pump() {
        if (!child) return;
        if (WaitForSingleObject(child,0)==WAIT_OBJECT_0) {
            GetExitCodeProcess(child,&lastExit);
            Msg("GRE Play stopped: exit=%u frames=%u",unsigned(lastExit),serial);
            cleanup();
            return;
        }
        if (stoppingAt) {
            if (GetTickCount64()-stoppingAt>15000) TerminateJobObject(job,ERROR_TIMEOUT);
            return;
        }
        if (captured && SDL_GetKeyboardFocus()!=g_AppInfo.Window) releaseInput();
        if (captured) {
            // AXR uses physical DirectInput scan codes, including E0 keys.
            for (unsigned scan=1;scan<256;++scan) {
                const UINT key=MapVirtualKeyW((scan&127)|(scan&128?0xe000:0),MAPVK_VSC_TO_VK_EX);
                in.keys[scan]=key && key!=VK_F5 && key!=VK_F8 && (GetAsyncKeyState(key)&0x8000);
            }
            in.buttons=((GetAsyncKeyState(VK_LBUTTON)&0x8000)?1:0)|
                ((GetAsyncKeyState(VK_RBUTTON)&0x8000)?2:0)|((GetAsyncKeyState(VK_MBUTTON)&0x8000)?4:0);
        }
        if (GammaIPC::lock(link->inputLock)) {
            if (captured || checking) {
                in.dx+=link->input.dx; in.dy+=link->input.dy; in.wheel+=link->input.wheel;
            }
            link->input=in;
            in.dx=in.dy=in.wheel=0;
            GammaIPC::unlock(link->inputLock);
        }
        if (GammaIPC::set(link->ready)) {
            if (!upload()) { Msg("! GRE Play: invalid frame or texture upload"); stop(); }
            GammaIPC::unlock(link->ready);
        }
    }
    void draw() {
        if (!child && !popup) return;
        // Modal inside the current ImGui viewport. No second native window
        // and no simultaneous edits of assets owned by the running world.
        if (!ImGui::IsPopupOpen("##GammaPlay")) {
            if (!child) { popup=false; return; }
            ImGui::OpenPopup("##GammaPlay");
        }
        popup=true;
        auto* v=ImGui::GetMainViewport();
        ImGui::SetNextWindowViewport(v->ID);
        ImGui::SetNextWindowSize({v->WorkSize.x*.92f,v->WorkSize.y*.92f});
        ImGui::SetNextWindowPos(v->GetWorkCenter(),ImGuiCond_Always,{.5f,.5f});
        if (ImGui::BeginPopupModal("##GammaPlay",nullptr,ImGuiWindowFlags_NoTitleBar|ImGuiWindowFlags_NoResize|
                ImGuiWindowFlags_NoMove|ImGuiWindowFlags_NoDocking|ImGuiWindowFlags_NoSavedSettings)) {
            if (!child) {
                ImGui::CloseCurrentPopup();
                ImGui::EndPopup();
                popup=false;
                return;
            }
            if (ImGui::Button("Stop  F5")) stop();
            if (captured) {
                ImGui::SameLine();
                if (ImGui::Button("Release mouse  F8")) releaseInput();
            }
            if (InterlockedCompareExchange(&link->pauseState,0,0)==1) inspectPause();
            else if (texture) {
                auto space=ImGui::GetContentRegionAvail();
                const float scale=(std::min)(space.x/w,space.y/h);
                if (scale>0) {
                    const ImVec2 size(w*scale,h*scale);
                    auto pos=ImGui::GetCursorPos();
                    ImGui::SetCursorPos({pos.x+(space.x-size.x)*.5f,pos.y+(space.y-size.y)*.5f});
                    ImGui::Image((void*)texture,size);
                    if (serial==10 && !link->checkpointTest && strstr(Core.Params,"-gamma-capture-tabs")) IXCapturePlayFrame();
                    if (!stoppingAt && !captured && ImGui::IsItemHovered() && ImGui::IsMouseReleased(0))
                        captured=SDL_SetWindowRelativeMouseMode(g_AppInfo.Window,true);
                }
            }
            ImGui::EndPopup();
        }
    }
    int verify() {
        if (!child) return !lastExit && serial>=16 && turned && !popup ? 0 : 64;
        if ((serial>=16 && turned) || serial>=120) stop();
        return -1;
    }
};
static PlayView game;
bool playing() { return game.running(); }
bool startGame(const char* level) { return game.start(level); }
void drawGame() { game.draw(); }
void shutdownGame() { game.shutdown(); }
int verifyGame() { return game.verify(); }
}
