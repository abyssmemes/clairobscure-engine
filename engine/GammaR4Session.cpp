#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <array>
#include <atomic>
#include <algorithm>
#include <mutex>
#include <vector>
#include <memory>
#include <string>
#include <cstring>
#include <cmath>
#include "GammaR4Session.h"

#include <cstdio>
namespace GammaR4 {
#include "GammaWeatherProfile.inl"
using Run=int(*)(GammaPlay::Host*,const char*);
// One XR core per process. Level sessions can end and restart inside it.
static std::atomic_flag claimed=ATOMIC_FLAG_INIT;
struct Session {
    GammaPlay::Host host{};
    std::vector<GammaPlay::VisualEdit> visuals;
    // WinMain_impl and xrGame require a large stack and frame-spanning
    // locals. A fiber provides that stack, never a second game thread.
    DWORD owner=GetCurrentThreadId();
    LPVOID hostStack=nullptr,gameStack=nullptr;
    bool converted=false,finished=false,inside=false;
    struct Event {char name[96],data[1024];};
    std::array<Event,128> events{};
    unsigned writeEvent=0,readEvent=0;
    static void emit(void* raw,const char* name,const char* data){
        auto& s=*static_cast<Session*>(raw);
        if(s.writeEvent-s.readEvent>=s.events.size())return;
        auto &e=s.events[s.writeEvent++%s.events.size()];
        strcpy_s(e.name,name);strcpy_s(e.data,data);
    }
    static void yieldFrame(void* raw){
        auto &s=*static_cast<Session*>(raw);
        SwitchToFiber(s.hostStack);
    }
    bool onHost() const{
        return owner==GetCurrentThreadId()&&IsThreadAFiber()&&GetCurrentFiber()==hostStack&&!inside;
    }
    void resume(){
        inside=true;
        SwitchToFiber(gameStack);
        inside=false;
    }
    Run run=nullptr;
    char fs[240]{};
    std::atomic<bool> quit{false},waiting{false},retiring{false};
    std::atomic<float> sun{1},fog{1};
    std::mutex stateMutex,screenMutex,control;
    GammaPlay::Input keys{};
    static constexpr unsigned slots=32;
    GammaPlay::Command commands[slots]{};
    GammaPlay::Reply replies[slots]{};
    unsigned submitted=0,consumed=0,answered=0,collected=0;
    float colors[9]={1,1,1,1,1,1,1,1,1};
    static void readInput(void* raw,GammaPlay::Input* input){
        auto& s=*static_cast<Session*>(raw);
        std::lock_guard<std::mutex> guard(s.control);
        *input=s.keys;
        s.keys.dx=s.keys.dy=s.keys.wheel=0;
    }
    static bool next(void* raw,GammaPlay::Command* c){
        auto& s=*static_cast<Session*>(raw);
        std::lock_guard<std::mutex> guard(s.control);
        if(s.consumed==s.submitted)return false;
        *c=s.commands[s.consumed++%slots];
        return true;
    }
    static void reply(void* raw,const GammaPlay::Reply* response){
        auto& s=*static_cast<Session*>(raw);
        std::lock_guard<std::mutex> guard(s.control);
        s.replies[s.answered++%slots]=*response;
    }
    std::mutex collisionMutex;
    GammaPlay::Window wanted{};
    bool terrain=false,queued=false,complete=false;
    std::vector<GammaPlay::CollisionFace> authored;
    std::vector<GammaPlay::CollisionFace> faces;
    unsigned count=0;
    static bool requestWindow(void *raw,GammaPlay::Window *window){
        auto &s=*static_cast<Session*>(raw);
        std::lock_guard<std::mutex> lock(s.collisionMutex);
        if(!s.queued||!s.terrain)return false;
        *window=s.wanted;s.queued=false;return true;
    }
    static void publishWindow(void *raw,GammaPlay::Window window,const GammaPlay::CollisionFace* data,unsigned n) noexcept{
        auto &s=*static_cast<Session*>(raw);
        std::lock_guard<std::mutex> lock(s.collisionMutex);
        if(!s.terrain||s.wanted.epoch!=window.epoch)return;
        try{
            s.faces.clear();
            if(n&&data&&n<=GammaPlay::maxFaces)s.faces.assign(data,data+n);
            s.count=n;
        }catch(...){s.count=GammaPlay::maxFaces+1;}
        s.complete=true;
    }
    GammaPlay::State last{};
    std::vector<unsigned char> rgba;
    std::vector<unsigned short> depth;
    std::atomic<bool> wantsZ{false};
    GammaPlay::Camera camera{};
    WeatherProfile weather{};
    bool hasWeather=false;
    static bool needsDepth(void* raw){return static_cast<Session*>(raw)->wantsZ.load();}
    static bool readProfile(void* raw,int* dest,unsigned count){
        auto& s=*static_cast<Session*>(raw);
        std::lock_guard<std::mutex> guard(s.control);
        if(!s.hasWeather||count!=WeatherProfile::Count)return false;
        memcpy(dest,s.weather.values,sizeof(s.weather.values));
        return true;
    }
    unsigned width=0,height=0;
    void* graphicsQueue=nullptr;
    void* gpuColor=nullptr;
    void* gpuZ=nullptr;
    static bool surface(void* raw,void* query,void* color,void* z,unsigned long long size,const GammaPlay::Camera* view){
        auto& s=*static_cast<Session*>(raw);
        if(s.host.simulationOnly||!s.graphicsQueue||s.owner!=GetCurrentThreadId())return false;
        if(query){*static_cast<void**>(query)=s.graphicsQueue;return true;}
        if(!view||!color||!requested(raw))return false;
        s.width=unsigned(size>>32);s.height=unsigned(size);
        s.camera=*view;s.gpuColor=color;s.gpuZ=z;s.waiting=true;
        return true;
    }
    static void WINAPI entry(void* raw){
        auto& s=*static_cast<Session*>(raw);
        s.run(&s.host,s.fs);
        s.finished=true;
        SwitchToFiber(s.hostStack);
    }
    static bool stop(void* raw){
        auto* s=static_cast<Session*>(raw);
        return s->retiring.load()||s->quit.load();
    }
    static bool requested(void* raw){
        auto& s=*static_cast<Session*>(raw);
        return !s.host.simulationOnly && !s.quit && !s.waiting;
    }
    static void publish(void* raw,const GammaPlay::State* snapshot){
        auto& s=*static_cast<Session*>(raw);
        std::lock_guard<std::mutex> guard(s.stateMutex);
        s.last=*snapshot;
    }
    static void apply(void* raw,float* color,float* density,float* ambient,float* fogColor){
        auto& s=*static_cast<Session*>(raw);
        const float factor=s.sun;
        std::lock_guard<std::mutex> guard(s.control);
        for(int i=0;i<3;i++){
            color[i]*=factor*s.colors[i];
            ambient[i]*=s.colors[i+3];
            fogColor[i]*=s.colors[i+6];
        }
        *density=std::clamp(*density*s.fog.load(),0.f,1.f);
    }
    static void push(void* raw,const void* data,unsigned w,unsigned h,unsigned stride,bool bgra,const GammaPlay::Camera* cam,const void* z,unsigned zPitch) noexcept{
        auto& s=*static_cast<Session*>(raw);
        const unsigned row=w*(cam->rgba16f?8u:4u);
        if(!w||!h||w>4096||h>2160||stride<row||(cam->rgba16f&&bgra))return;
        try{
            std::lock_guard<std::mutex> guard(s.screenMutex);
            s.rgba.resize(row*h);
            s.camera=*cam;
            if(z&&zPitch>=w*8){
                s.depth.resize(w*h);
                for(unsigned y=0;y<h;++y){
                    const auto* src=reinterpret_cast<const unsigned short*>(static_cast<const unsigned char*>(z)+y*zPitch);
                    for(unsigned x=0;x<w;++x)s.depth[y*w+x]=src[x*4+2];
                }
            }else s.depth.clear();
            for(unsigned y=0;y<h;y++){
                auto* dst=s.rgba.data()+y*row;
                auto* src=static_cast<const unsigned char*>(data)+y*stride;
                if(cam->rgba16f){memcpy(dst,src,row);continue;}
                for(unsigned x=0;x<w*4;x+=4){
                    dst[x]=src[x+(bgra?2:0)];dst[x+1]=src[x+1];dst[x+2]=src[x+(bgra?0:2)];dst[x+3]=255;
                }
            }
            s.width=w;s.height=h;s.waiting=true;
        }catch(...){s.quit=true;}
    }
};
Session* open(const wchar_t* dll,const char* fs,unsigned* error,
              const char* level,const GammaPlay::CollisionFace* faces,unsigned count,SessionABI<GammaPlay::version>) noexcept{
    if(count && (!faces || count>GammaPlay::maxAuthoredFaces || !level || !*level || strlen(level)>=64)){
        *error=ERROR_INVALID_DATA;return nullptr;
    }
    if(!fs||!fs[0]||strlen(fs)>220||strchr(fs,' ')||GetFileAttributesA(fs)==INVALID_FILE_ATTRIBUTES){
        *error=ERROR_BAD_PATHNAME;return nullptr;
    }
    if(claimed.test_and_set()){*error=ERROR_ALREADY_INITIALIZED;return nullptr;}
    HMODULE module=LoadLibraryExW(dll,nullptr,LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR|LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
    if(!module){*error=GetLastError();claimed.clear();return nullptr;}
    // xrGame resolves this legacy dependency by basename on first use.
    // Load our own copy from the private runtime directory before starting it.
    std::wstring gamespy(dll);
    gamespy.resize(gamespy.find_last_of(L"\\/")+1);
    gamespy+=L"xrGameSpy.dll";
    // The Modded Exes engine is one module and has no such file.
    if(GetFileAttributesW(gamespy.c_str())!=INVALID_FILE_ATTRIBUTES&&
       !LoadLibraryExW(gamespy.c_str(),nullptr,LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR|LOAD_LIBRARY_SEARCH_DEFAULT_DIRS)){
        *error=GetLastError();FreeLibrary(module);claimed.clear();return nullptr;
    }
    auto run=reinterpret_cast<Run>(GetProcAddress(module,"GammaPlayRun"));
    if(!run){*error=ERROR_PROC_NOT_FOUND;FreeLibrary(module);claimed.clear();return nullptr;}
    auto s=std::unique_ptr<Session>(new(std::nothrow) Session);
    if(!s){*error=ERROR_OUTOFMEMORY;return nullptr;}
    s->host={GammaPlay::version,s.get(),Session::stop,Session::requested,Session::push,Session::needsDepth,Session::readProfile,Session::publish,Session::apply,Session::readInput,Session::next,Session::reply,Session::requestWindow,Session::publishWindow};
    if(count){
        try{s->authored.assign(faces,faces+count);}
        catch(...){*error=ERROR_OUTOFMEMORY;claimed.clear();return nullptr;}
        s->host.authored=s->authored.data();s->host.authoredCount=count;
        strcpy_s(s->host.level,level);
    }
    strcpy_s(s->fs,fs);s->run=run;
    s->host.coverDistance=36;
    s->host.finishStep=Session::yieldFrame;
    s->host.event=Session::emit;
    s->host.surface=Session::surface;
    s->host.seconds=1.0/60;
    s->converted=!IsThreadAFiber();
    s->hostStack=s->converted?ConvertThreadToFiberEx(nullptr,FIBER_FLAG_FLOAT_SWITCH):GetCurrentFiber();
    if(!s->hostStack){*error=GetLastError();claimed.clear();return nullptr;}
    s->gameStack=CreateFiberEx(0,8*1024*1024,FIBER_FLAG_FLOAT_SWITCH,Session::entry,s.get());
    if(!s->gameStack){
        *error=GetLastError();
        if(s->converted)ConvertFiberToThread();
        claimed.clear();return nullptr;
    }
    return s.release();
}
// During the closing yield, allow the last pose transfer but never run another tick.
void begin_shutdown(Session* s) noexcept{
    if(s&&s->onHost())s->retiring=true;
}
void close(Session* s) noexcept{
    if(!s)return;
    if(!s->onHost())return;
    s->quit=true;
    if(!s->finished&&s->host.owner)s->resume();
    if(!s->host.owner)claimed.clear();
    DeleteFiber(s->gameStack);
    if(s->converted)ConvertFiberToThread();
    delete s;
}
bool running(Session* s) noexcept{return s&&s->onHost()&&!s->finished&&!s->quit;}
bool set_visual_edits(Session* s,const GammaPlay::VisualEdit* data,unsigned count) noexcept{
    if(!running(s)||s->host.owner||count>65536||(count&&!data))return false;
    try{
        std::vector<GammaPlay::VisualEdit> next;
        if(count)next.assign(data,data+count);
        s->visuals.swap(next);
        s->host.visuals=s->visuals.data();
        s->host.visualCount=count;
        return true;
    }catch(...){return false;}
}
bool visual_report(Session* s,unsigned& applied,unsigned& rejected) noexcept{
    if(!running(s))return false;
    applied=s->host.appliedVisuals;
    rejected=s->host.rejectedVisuals;
    return true;
}
bool set_simulation_only(Session* s,bool enabled) noexcept{
    if(!running(s)||s->host.owner)return false;
    s->host.simulationOnly=enabled;
    return true;
}
bool simulation_only(Session* s) noexcept{
    return running(s)&&s->host.simulationOnly;
}
bool prop_spawn(Session* s,bool enabled) noexcept{
    if(!running(s)||s->host.owner)return false;
    s->host.spawnPropsInJolt=enabled;
    return true;
}
bool player_spawn(Session* s,bool enabled) noexcept{
    if(!running(s)||s->host.owner)return false;
    s->host.spawnPlayerInJolt=enabled;
    return true;
}
bool spawn_window(Session* s,float x,float y,float z,float radius,unsigned slots,bool ready,bool directRigs) noexcept{
    if(!running(s)||s->retiring||slots>GammaPlay::spawnCapacity||!std::isfinite(radius)||radius<0||radius>12||
       !std::isfinite(x)||!std::isfinite(y)||!std::isfinite(z))return false;
    auto& h=s->host;
    h.spawnEye[0]=x;h.spawnEye[1]=y;h.spawnEye[2]=-z;
    h.spawnRadius=radius;h.spawnSlots=slots;h.spawnEyeReady=ready;h.directRigs=directRigs&&ready;
    return true;
}
unsigned pending_characters(Session* s,unsigned* ids,unsigned capacity) noexcept{
    if(!service_ready(s)||!ids)return 0;
    const auto& h=s->host;
    const unsigned count=std::min(capacity,std::min(h.pendingCount,GammaPlay::spawnCapacity));
    std::copy_n(h.pendingCharacters,count,ids);
    return count;
}
bool set_gradient(Session* s,const unsigned* table,float strength) noexcept{
    if(!running(s)||!std::isfinite(strength)||strength<0||strength>1||(!table&&strength>0))return false;
    if(strength>0)std::memcpy(s->host.gradient,table,sizeof(s->host.gradient));
    s->host.gradientWeight=strength;
    return true;
}
bool cover_distance(Session* s,unsigned metres) noexcept{
    if(!running(s)||metres>56)return false;
    s->host.coverDistance=metres;
    return true;
}
bool horizon(Session* s,const int* options,unsigned count,char (&out)[1024]) noexcept{
    if(!running(s)||!s->host.horizon||(count!=0&&(count!=4||!options)))return false;
    return s->host.horizon(options,count,out,sizeof(out))!=0;
}
bool service_ready(Session* s) noexcept{
    return running(s)&&s->host.owner==s->owner&&s->host.script!=nullptr;
}
bool can_leave(Session* s) noexcept{
    return service_ready(s)&&!s->host.loading&&s->host.world==GammaPlay::WorldPhase::Running;
}
bool leave_world(Session* s) noexcept{
    if(!can_leave(s))return false;
    auto& h=s->host;
    // All loans have been retired. Resume only to disconnect the level.
    s->retiring=false;
    h.world=GammaPlay::WorldPhase::Leave;
    s->resume();
    if(!running(s)||h.world!=GammaPlay::WorldPhase::Menu)return false;
    // Keep tokens monotonic across games. No stale answer or input can
    // address a new resident reusing a slot from the previous game.
    {
        std::lock_guard<std::mutex> guard(s->control);
        s->consumed=s->answered=s->collected=s->submitted;
        s->keys={};
    }
    {
        std::lock_guard<std::mutex> guard(s->stateMutex);
        s->last={};
    }
    {
        std::lock_guard<std::mutex> guard(s->screenMutex);
        s->waiting=false;
        s->gpuColor=s->gpuZ=nullptr;
        s->width=s->height=0;
        s->camera={};
        s->rgba.clear();s->depth.clear();
    }
    {
        std::lock_guard<std::mutex> guard(s->collisionMutex);
        s->complete=s->queued=s->terrain=false;
        s->count=0;s->faces.clear();
        ++s->wanted.epoch;
    }
    h.spawnEyeReady=h.pendingCount=h.firstAuthored=0;
    h.loadStage=h.loadTotal=h.loadDraws=h.loading=0;
    s->readEvent=s->writeEvent;
    return true;
}
bool boot_menu(Session* s) noexcept{
    if(!running(s)||s->retiring||s->host.owner)return false;
    s->host.world=GammaPlay::WorldPhase::Menu;
    s->resume();
    return running(s)&&s->host.owner==s->owner&&s->host.world==GammaPlay::WorldPhase::Menu&&s->host.checkSave;
}
bool checkpoint_path(Session* s,const char* name,wchar_t* path,unsigned size) noexcept{
    // Verify a selected checkpoint before retiring the current level. Both
    // menu and live requests run on the owning thread at a host yield.
    if(!running(s)||s->retiring||GetCurrentThreadId()!=s->owner||
       (s->host.world!=GammaPlay::WorldPhase::Menu&&!can_leave(s))||
       !s->host.checkSave||!path||!size||!name)return false;
    // Only paired campaign slots, never paths or arbitrary launch options.
    if(strlen(name)!=25||strncmp(name,"gre_",4)||name[20]!='_'||name[23]!='_'||
       strspn(name+4,"0123456789abcdef")!=16||strspn(name+21,"0123456789")!=2||
       (name[24]!='0'&&name[24]!='1'))return false;
    return s->host.checkSave(name,path,size);
}
bool start_world(Session* s,const char* name) noexcept{
    if(!running(s)||s->retiring||s->host.world!=GammaPlay::WorldPhase::Menu)return false;
    if(name){
        wchar_t path[1024];
        if(!checkpoint_path(s,name,path,1024))return false;
        strcpy_s(s->host.checkpoint,name);
    }else s->host.checkpoint[0]=0;
    s->host.world=GammaPlay::WorldPhase::Start;
    return true;
}
bool step(Session* s,double seconds,Tick& tick,const GammaFrame12::Scene* scene) noexcept{
    if(!running(s)||s->retiring||s->host.world==GammaPlay::WorldPhase::Menu||!std::isfinite(seconds)||seconds<=0)return false;
    s->host.seconds=std::min(seconds,.1);
    s->host.scene=scene;
    s->host.coverDraws=s->host.coverInstances=0;
    s->host.pendingCount=0;
    s->host.savedCheckpoint[0]=0;
    s->resume();
    s->host.scene=nullptr;
    if(!running(s)||s->host.owner!=s->owner)return false;
    const auto& h=s->host;
    tick={h.gameFrame,h.gameTime,h.owner,service_ready(s),h.loadCycle,h.loadStage,h.loadTotal,h.loadDraws,h.loading!=0,h.directPasses,h.legacyPasses,h.directPrecache,h.legacyPrecache,h.horizon!=nullptr,h.coverDraws,h.coverInstances,{},h.observer};
    if(*h.savedCheckpoint)strcpy_s(tick.savedCheckpoint,h.savedCheckpoint);
    return true;
}
unsigned objects(Session* s,GammaPlay::Object* out,unsigned count) noexcept{
    if(!service_ready(s)||!s->host.objects||s->host.loading)return 0;
    return s->host.objects(out,count);
}
unsigned long long identity(Session* s,unsigned slot) noexcept{
    if(!service_ready(s)||!s->host.identity||s->host.loading||slot>=65535)return 0;
    return s->host.identity(slot);
}
int resolve(Session* s,unsigned long long id) noexcept{
    if(!service_ready(s)||!s->host.resolve||s->host.loading||!id)return -1;
    return s->host.resolve(id);
}
unsigned residents(Session* s,unsigned first,GammaPlay::Resident* out,unsigned limit) noexcept{
    if(!service_ready(s)||!s->host.residents||limit>256)return 0;
    return s->host.residents(first,out,limit);
}
bool body(Session* s,unsigned id,GammaPlay::Body& info,float x,float y,float z) noexcept{
    return service_ready(s)&&s->host.body&&s->host.body(id,&info,x,y,z);
}
GammaPlay::Water water_at(Session* s,float x,float y,float z,float* bed) noexcept{
    if(!service_ready(s)||s->host.loading||!s->host.waterAt||
       !(std::abs(x)<=1.e6f&&std::abs(y)<=1.e6f&&std::abs(z)<=1.e6f))return {};
    return s->host.waterAt(x,y,z,bed);
}
bool controller(Session* s,unsigned id,GammaPlay::Ownership mode,GammaPlay::Controller& c) noexcept{
    return service_ready(s)&&s->host.controller&&s->host.controller(id,mode,&c);
}
bool rig(Session* s,unsigned id,GammaPlay::Ownership mode,GammaPlay::Rig& r) noexcept{
    return service_ready(s)&&s->host.rig&&s->host.rig(id,mode,&r);
}
bool entity(Session* s,unsigned id,unsigned first,GammaPlay::Entity& out) noexcept{
    return service_ready(s)&&s->host.entity&&s->host.entity(id,first,&out);
}
bool transfer(Session* s,unsigned id,GammaPlay::Ownership mode,GammaPlay::Dynamics& pose) noexcept{
    return service_ready(s)&&s->host.dynamics&&s->host.dynamics(id,mode,&pose);
}
bool direct(Session* s,const char* source,GammaPlay::Reply& out) noexcept{
    if(!service_ready(s)||!source||!*source||strlen(source)>=8192)return false;
    GammaPlay::Command request{};
    request.lookup=-1;
    strcpy_s(request.code,source);
    s->host.script(&request,&out);
    return true;
}
bool pop_event(Session* s,char (&name)[96],char (&data)[1024]) noexcept{
    if(!running(s)||s->readEvent==s->writeEvent)return false;
    const auto& e=s->events[s->readEvent++%s->events.size()];
    strcpy_s(name,e.name);strcpy_s(data,e.data);
    return true;
}
void lighting(Session* s,float sunlight,float fog) noexcept{
    if(!s||!std::isfinite(sunlight)||!std::isfinite(fog))return;
    s->sun=std::clamp(sunlight,0.f,4.f);s->fog=std::clamp(fog,0.f,4.f);
}
void tint(Session* s,const float* colors) noexcept{
    if(!s)return;
    std::lock_guard<std::mutex> guard(s->control);
    for(int i=0;i<9;++i)s->colors[i]=std::isfinite(colors[i])?std::clamp(colors[i],0.f,4.f):1.f;
}
void input(Session* s,const GammaPlay::Input& v) noexcept{
    if(!s)return;
    std::lock_guard<std::mutex> guard(s->control);
    auto prior=s->keys;
    s->keys=v;
    s->keys.dx=std::clamp(prior.dx+v.dx,-8192,8192);
    s->keys.dy=std::clamp(prior.dy+v.dy,-8192,8192);
    s->keys.wheel=std::clamp(prior.wheel+v.wheel,-1200,1200);
}
static unsigned enqueue(Session* s,int id,const void* data,size_t length) noexcept{
    if(!running(s)||s->retiring||s->host.world!=GammaPlay::WorldPhase::Running||length>sizeof(GammaPlay::Command::code))return 0;
    std::lock_guard<std::mutex> guard(s->control);
    if(s->submitted-s->collected>=Session::slots||s->submitted==0xffffffffu)return 0;
    auto& cmd=s->commands[s->submitted%Session::slots];
    cmd.token=++s->submitted;cmd.lookup=id;memcpy(cmd.code,data,length);
    return cmd.token;
}
unsigned submit(Session* s,int id,const char* code) noexcept{
    if(id< -1||id>=65535||!code||(id<0&&!*code))return 0;
    if(id>=0){
        // Retain the asynchronous failed reply for a missing record. A new
        // occupant of that slot must never satisfy an earlier lookup.
        const auto key=identity(s,unsigned(id));
        return enqueue(s,id,&key,sizeof(key));
    }
    return enqueue(s,id,code,strlen(code)+1);
}
unsigned submit_travel(Session* s,GammaPlay::TravelOrder order) noexcept{
    static_assert(sizeof(order)<=sizeof(GammaPlay::Command::code));
    order.actor=identity(s,0);
    if(!order.actor||order.save[25]||order.tag[17]||order.level[63]||!order.level[0])return 0;
    if(strlen(order.save)!=25||strncmp(order.save,"gre_",4)||order.save[20]!='_'||order.save[23]!='_'||
       strspn(order.save+4,"0123456789abcdef")!=16||strspn(order.save+21,"0123456789")!=2||
       order.save[24]!=order.tag[0]||(order.tag[0]!='0'&&order.tag[0]!='1')||
       strspn(order.tag,"0123456789abcdef")!=17)return 0;
    if(!std::isfinite(order.x)||!std::isfinite(order.y)||!std::isfinite(order.z)||
       !(order.radius>0&&order.radius<=1000))return 0;
    return enqueue(s,GammaPlay::travelRequest,&order,sizeof(order));
}
unsigned submit_task(Session* s,GammaPlay::TaskOrder order) noexcept{
    static_assert(sizeof(order)<=sizeof(GammaPlay::Command::code));
    using Op=GammaPlay::TaskOp;
    order.playerKey=identity(s,0);
    if(!order.playerKey||order.name[sizeof(order.name)-1])return 0;
    if(order.op!=Op::At&&!order.name[0])return 0;
    if(order.op==Op::Bind&&resolve(s,order.targetKey)<0)return 0;
    return enqueue(s,GammaPlay::taskRequest,&order,sizeof(order));
}
unsigned submit_inventory(Session* s,GammaPlay::InventoryOrder order) noexcept{
    static_assert(sizeof(order)<=sizeof(GammaPlay::Command::code));
    order.playerKey=identity(s,0);
    if(!order.playerKey)return 0;
    using Op=GammaPlay::InventoryOp;
    if(order.op==Op::Buy||order.op==Op::Sell){
        order.npcKey=identity(s,order.npc);
        order.itemKey=identity(s,order.item);
        if(!order.npc||!order.item||!order.npcKey||!order.itemKey||order.price>2147483647u)return 0;
    }
    return enqueue(s,GammaPlay::inventoryRequest,&order,sizeof(order));
}
unsigned submit_action(Session* s,const GammaPlay::Intent& intent) noexcept{
    if(intent.id>=65535||!std::isfinite(intent.scalar)||!std::isfinite(intent.secondary))return 0;
    static_assert(sizeof(intent)<=sizeof(GammaPlay::Command::code));
    auto command=intent;
    using Action=GammaPlay::Action;
    if(intent.action!=Action::Clock&&intent.action!=Action::Advance&&intent.action!=Action::Rate)
        command.targetKey=identity(s,command.id);
    return enqueue(s,GammaPlay::nativeRequest,&command,sizeof(command));
}
bool poll(Session* s,GammaPlay::Reply& reply) noexcept{
    if(!s)return false;
    std::lock_guard<std::mutex> guard(s->control);
    if(s->answered==s->collected)return false;
    reply=s->replies[s->collected++%Session::slots];
    return true;
}
bool state(Session* s,GammaPlay::State& out) noexcept{
    if(!s)return false;
    std::lock_guard<std::mutex> guard(s->stateMutex);
    if(!s->last.frame)return false;
    out=s->last;return true;
}
void depth(Session* s,bool enabled) noexcept{if(s)s->wantsZ=enabled;}
bool profile(Session* s,const unsigned char* data,unsigned length) noexcept{
    if(!s)return false;
    std::lock_guard<std::mutex> guard(s->control);
    if(!length){s->hasWeather=false;return true;}
    if(!data||length<4)return false;
    int header=0;
    memcpy(&header,data,4);
    if(!s->weather.decode(header,data+4,length-4))return false;
    s->hasWeather=true;
    return true;
}
void request_window(Session* s,int x,int y,int z,bool enabled) noexcept{
    if(!s)return;
    std::lock_guard<std::mutex> lock(s->collisionMutex);
    if(s->terrain==enabled&&(!enabled||(s->wanted.x==x&&s->wanted.y==y&&s->wanted.z==z)))return;
    s->wanted={x,y,z,s->wanted.epoch+1};
    s->terrain=s->queued=enabled;s->complete=false;
    if(!enabled)std::vector<GammaPlay::CollisionFace>().swap(s->faces);
}
bool read_window(Session* s,void* target,void(*receive)(void*,GammaPlay::Window,const GammaPlay::CollisionFace*,unsigned)) noexcept{
    if(!s||!receive)return false;
    std::vector<GammaPlay::CollisionFace> faces;
    GammaPlay::Window window{};unsigned count=0;
    {
        std::lock_guard<std::mutex> lock(s->collisionMutex);
        if(!s->complete)return false;
        s->complete=false;window=s->wanted;count=s->count;
        faces.swap(s->faces);
    }
    receive(target,window,faces.data(),count);return true;
}
void graphics_queue(Session* s,void* graphics) noexcept{
    if(running(s))s->graphicsQueue=graphics;
}
bool take_surface(Session* s,unsigned* size,GammaPlay::Camera* camera,void** color,void** z) noexcept{
    if(!running(s)||!s->waiting||!s->gpuColor)return false;
    *color=s->gpuColor;*z=s->gpuZ;*camera=s->camera;
    size[0]=s->width;size[1]=s->height;
    s->gpuColor=s->gpuZ=nullptr;s->waiting=false;
    return true;
}
bool image(Session* s,unsigned* dimensions,unsigned char* pixels,unsigned capacity,GammaPlay::Camera* cam,unsigned char* z) noexcept{
    if(!s||!s->waiting||s->gpuColor)return false;
    std::lock_guard<std::mutex> guard(s->screenMutex);
    dimensions[0]=s->width;dimensions[1]=s->height;dimensions[2]=s->depth.empty()?0u:1u;
    if(cam)*cam=s->camera;
    if(pixels){
        if(capacity<s->rgba.size())return false;
        if(z&&!s->depth.empty())memcpy(z,s->depth.data(),s->depth.size()*sizeof(unsigned short));
        memcpy(pixels,s->rgba.data(),s->rgba.size());
        s->waiting=false;
    }
    return true;
}
}
