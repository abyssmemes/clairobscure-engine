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
    unsigned steps=0,saveRequest=0;
    constexpr char slot[]="gre_0123456789abcdef_01_0";
    auto run=[&](const char* code,GammaPlay::Reply& reply) {
        if (!GammaR4::direct(game,code,reply) || reply.status) {
            strncpy_s(link.graphError,reply.text,_TRUNCATE);
            return false;
        }
        return true;
    };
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
                if (link.breakCount>64) return ERROR_INVALID_DATA;
                std::string code="local m=60*level.get_time_hours()+level.get_time_minutes() "
                    "local n=gre_blueprints.start(";
                if (link.breakCount) {
                    code+="{";
                    for (unsigned i=0;i<link.breakCount;++i) {
                        const auto* key=link.breaks[i];
                        if (key[47] || !key[0] || strspn(key,"0123456789abcdefABCDEF-:")!=strlen(key))
                            return ERROR_INVALID_DATA;
                        code+="['"; code+=key; code+="']=true,";
                    }
                    code+="}";
                }
                code+=") return n..' '..m";
                unsigned ran=0;
                if (!run(code.c_str(),result) ||
                    sscanf_s(result.text,"%u %d",&ran,&link.clockBefore)!=2 || ran!=link.graphs) return ERROR_INVALID_DATA;
            }
            checked=true;
        }
        if (link.breakCount) {
            char name[96],data[1024];
            while (GammaR4::pop_event(game,name,data)) {
                if (strcmp(name,"gre_break")) continue;
                strcpy_s(link.pauseData,data);
                signal(link.pauseState);
                LONG command;
                while ((command=InterlockedCompareExchange(&link.pauseState,0,0))==1) {
                    if (set(link.stopping)) return 0;
                    Sleep(2);
                }
                if (command!=2 && command!=3) return ERROR_INVALID_DATA;
                unlock(link.pauseState);
                GammaPlay::Reply result{};
                if (!run(command==2?"gre_blueprints.resume(true) return 'ok'":
                    "gre_blueprints.resume(false) return 'ok'",result)) return ERROR_INVALID_DATA;
                QueryPerformanceCounter(&last);
            }
        }
        if (set(link.ready)) { Sleep(1); continue; }
        // Only the private graph integration project requests a checkpoint.
        if (link.checkpointTest && link.serial==8 && link.graphStep!=5) {
            GammaPlay::Reply result{};
            if (++steps>600) return ERROR_TIMEOUT;
            switch (link.graphStep) {
            case 0: {
                char project[MAX_PATH]{},current[MAX_PATH]{};
                if (!GetEnvironmentVariableA("GRE_SAVE_CHECK",project,MAX_PATH) ||
                    !GetCurrentDirectoryA(MAX_PATH,current) || _stricmp(project,current) ||
                    !strstr(current,"\\gre-check-sdk\\run-")) return ERROR_BAD_PATHNAME;
                if (!run("return level.get_time_hours()*60+level.get_time_minutes()",result) ||
                    sscanf_s(result.text,"%d",&link.clockAfter)!=1) return ERROR_INVALID_DATA;
                saveRequest=GammaR4::submit(game,-1,"assert(not game.get_saves_lock_status()) "
                    "get_console():execute('save gre_0123456789abcdef_01_0') return 'ok'");
                if (!saveRequest) return ERROR_INVALID_DATA;
                link.graphStep=1;
                break;
            }
            case 1: {
                if (saveRequest) {
                    if (!GammaR4::poll(game,result)) break;
                    if (result.status || strcmp(result.text,"ok")) {
                        strncpy_s(link.graphError,result.text,_TRUNCATE);
                        return ERROR_INVALID_DATA;
                    }
                    saveRequest=0;
                }
                wchar_t path[1024]{};
                if (!GammaR4::checkpoint_path(game,slot,path,1024)) break;
                if (!GammaR4::leave_world(game) ||
                    !GammaR4::start_world(game,slot)) return ERROR_INVALID_DATA;
                link.graphStep=2;
                break;
            }
            case 2:
                if (!run("assert(gre_blueprints.start()==2) level.change_game_time(0,0,21) return 'ok'",result))
                    return ERROR_INVALID_DATA;
                link.graphStep=3;
                steps=0;
                break;
            case 3:
                if (steps<12) break;
                if (!run("return level.get_time_hours()*60+level.get_time_minutes()",result)) return ERROR_INVALID_DATA;
                if ((atoi(result.text)-link.clockAfter+1440)%1440!=28) {
                    strncpy_s(link.graphError,result.text,_TRUNCATE);
                    return ERROR_INVALID_DATA;
                }
                link.graphStep=4;
                steps=0;
                break;
            case 4:
                if (steps<12) break;
                if (!run("return level.get_time_hours()*60+level.get_time_minutes()",result) ||
                    (atoi(result.text)-link.clockAfter+1440)%1440!=28) return ERROR_INVALID_DATA;
                link.graphStep=5;
                break;
            }
            continue;
        }
        if (link.graphs && link.serial==14 && !link.checkpointTest) {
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
