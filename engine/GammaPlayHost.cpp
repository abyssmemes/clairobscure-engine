#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <objbase.h>
#include <algorithm>
#include <cstring>
#include <string>
#include "GammaPlayChannel.h"
#include "GammaR4Session.h"

namespace {
using namespace GammaIPC;
int play(Channel& link,const wchar_t* dll) {
    unsigned error=0;
    auto* game=GammaR4::open(dll,"gre.play.ltx",&error);
    if (!game) return int(error ? error : ERROR_DLL_INIT_FAILED);
    struct Close {
        GammaR4::Session* game;
        ~Close(){ GammaR4::close(game); }
    } guard{game};
    if (link.weather[0] && !GammaR4::profile(game,reinterpret_cast<const unsigned char*>(link.weather),sizeof(link.weather)))
        return ERROR_INVALID_DATA;
    bool checked=false;
    LARGE_INTEGER frequency,last;
    QueryPerformanceFrequency(&frequency);
    QueryPerformanceCounter(&last);
    while (!set(link.stopping)) {
        // The editor updates absolute key states and accumulates mouse motion
        // between ticks. Don't keep a lock across the AXR fiber switch.
        if (lock(link.inputLock)) {
            auto in=link.input;
            link.input.dx=link.input.dy=link.input.wheel=0;
            unlock(link.inputLock);
            GammaR4::input(game,in);
        }
        GammaR4::Tick tick{};
        LARGE_INTEGER now;
        QueryPerformanceCounter(&now);
        double dt=std::clamp(double(now.QuadPart-last.QuadPart)/frequency.QuadPart,.0001,.1);
        last=now;
        if (!GammaR4::step(game,dt,tick)) return set(link.stopping)?0:ERROR_PROCESS_ABORTED;
        if (!tick.ready || tick.loading) continue;
        if (!checked) {
            GammaPlay::Reply result{};
            if (!GammaR4::direct(game,"return level.name()",result) || result.status ||
                strcmp(result.text,link.region)) return ERROR_INVALID_DATA;
            if (link.graphs) {
                const char* code="local m=60*level.get_time_hours()+level.get_time_minutes() "
                    "local n=gre_blueprints.start() return n..' '..m";
                unsigned ran=0;
                if (!GammaR4::direct(game,code,result) || result.status ||
                    sscanf_s(result.text,"%u %d",&ran,&link.clockBefore)!=2 || ran!=link.graphs) return ERROR_INVALID_DATA;
            }
            checked=true;
        }
        if (set(link.ready)) { Sleep(1); continue; }
        if (link.graphs && link.serial==14) {
            GammaPlay::Reply result{};
            if (!GammaR4::direct(game,"return level.get_time_hours()*60+level.get_time_minutes()",result) ||
                result.status || sscanf_s(result.text,"%d",&link.clockAfter)!=1) return ERROR_INVALID_DATA;
        }
        unsigned dim[3]{};
        GammaPlay::Camera camera{};
        if (!GammaR4::image(game,dim,nullptr,0,&camera,nullptr)) continue;
        if (camera.rgba16f || !dim[0] || !dim[1] || dim[0]>4096 || dim[1]>2160)
            return ERROR_NOT_SUPPORTED;
        if (!GammaR4::image(game,dim,link.pixels,pixelBytes,&camera,nullptr)) return ERROR_READ_FAULT;
        GammaPlay::State state{};
        GammaR4::state(game,state);
        link.width=dim[0]; link.height=dim[1];
        link.camera=camera;
        link.frame=tick.frame; link.owner=tick.thread; link.population=state.population;
        ++link.serial;
        signal(link.ready);
    }
    return 0;
}
}

int wmain(int argc,wchar_t** argv) {
    if (argc<2 || argc>3) return ERROR_INVALID_PARAMETER;
    GUID id{};
    if (FAILED(CLSIDFromString(argv[1],&id))) return ERROR_INVALID_PARAMETER;
    const auto name=std::wstring(L"Local\\GRE-")+argv[1];
    HANDLE mapping=OpenFileMappingW(FILE_MAP_WRITE,FALSE,name.c_str());
    if (!mapping) return GetLastError();
    auto* link=static_cast<Channel*>(MapViewOfFile(mapping,FILE_MAP_WRITE,0,0,sizeof(Channel)));
    CloseHandle(mapping);
    if (!link) return ERROR_INVALID_HANDLE;
    wchar_t exe[MAX_PATH]{};
    DWORD len=GetModuleFileNameW(nullptr,exe,MAX_PATH);
    int result=ERROR_REVISION_MISMATCH;
    if (len && len<MAX_PATH && link->version==protocol && link->abi==GammaPlay::version &&
        IsEqualGUID(link->session,id) && link->region[0] && !link->region[63]) {
        const std::wstring path(exe);
        const auto dll=path.substr(0,path.find_last_of(L"\\/")+1)+L"GammaXR.dll";
        result=play(*link,dll.c_str());
    }
    UnmapViewOfFile(link);
    return result;
}
