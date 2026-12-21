#pragma once
#include "GammaPlay.h"
#include "GammaPlayAction.h"
namespace GammaR4 {
struct Session;
unsigned submit_travel(Session*,GammaPlay::TravelOrder) noexcept;
unsigned submit_task(Session*,GammaPlay::TaskOrder) noexcept;
unsigned submit_inventory(Session*,GammaPlay::InventoryOrder) noexcept;
unsigned submit_action(Session*,const GammaPlay::Intent&) noexcept;
// Encode the protocol version in the linker symbol. An incremental build
// must not silently pair the GRE module with an older GammaCore.lib.
template<unsigned Version> struct SessionABI {};
Session* open(const wchar_t* dll,const char* fs,unsigned* error,
    const char* level=nullptr,const GammaPlay::CollisionFace* faces=nullptr,unsigned count=0,
    SessionABI<GammaPlay::version> = {}) noexcept;
bool can_leave(Session*) noexcept;
bool leave_world(Session*) noexcept;
bool boot_menu(Session*) noexcept;
bool checkpoint_path(Session*,const char*,wchar_t*,unsigned) noexcept;
bool start_world(Session*,const char* name=nullptr) noexcept;
void begin_shutdown(Session*) noexcept;
void close(Session*) noexcept;
struct Tick {
    unsigned frame,time,thread;
    bool ready;
    unsigned loadCycle,loadStage,loadTotal,loadDraws;
    bool loading;
    unsigned directPasses,legacyPasses,directPrecache,legacyPrecache;
    bool renderReady;
    unsigned coverDraws,coverInstances;
    char savedCheckpoint[32];
    GammaPlay::Camera observer;
};
bool set_visual_edits(Session*,const GammaPlay::VisualEdit*,unsigned) noexcept;
bool visual_report(Session*,unsigned&,unsigned&) noexcept;
bool set_simulation_only(Session*,bool) noexcept;
bool simulation_only(Session*) noexcept;
bool player_spawn(Session*,bool enabled) noexcept;
bool prop_spawn(Session*,bool enabled) noexcept;
bool spawn_window(Session*,float x,float y,float z,float radius,unsigned slots,bool ready,bool directRigs) noexcept;
unsigned pending_characters(Session*,unsigned* ids,unsigned capacity) noexcept;
bool cover_distance(Session*,unsigned metres) noexcept;
bool set_gradient(Session*,const unsigned* table,float strength) noexcept;
bool horizon(Session*,const int*,unsigned,char (&)[1024]) noexcept;
bool step(Session*,double,Tick&,const GammaFrame12::Scene* scene=nullptr) noexcept;
bool service_ready(Session*) noexcept;
unsigned objects(Session*,GammaPlay::Object*,unsigned) noexcept;
unsigned long long identity(Session*,unsigned slot) noexcept;
int resolve(Session*,unsigned long long id) noexcept;
unsigned residents(Session*,unsigned,GammaPlay::Resident*,unsigned) noexcept;
bool body(Session*,unsigned,GammaPlay::Body&,float,float,float) noexcept;
GammaPlay::Water water_at(Session*,float,float,float,float* bed=nullptr) noexcept;
bool controller(Session*,unsigned,GammaPlay::Ownership,GammaPlay::Controller&) noexcept;
bool rig(Session*,unsigned,GammaPlay::Ownership,GammaPlay::Rig&) noexcept;
bool entity(Session*,unsigned,unsigned,GammaPlay::Entity&) noexcept;
bool transfer(Session*,unsigned,GammaPlay::Ownership,GammaPlay::Dynamics&) noexcept;
bool direct(Session*,const char*,GammaPlay::Reply&) noexcept;
bool pop_event(Session*,char (&)[96],char (&)[1024]) noexcept;
bool running(Session*) noexcept;
void lighting(Session*,float sunlight,float fog) noexcept;
void tint(Session*,const float* colors) noexcept;
void input(Session*,const GammaPlay::Input&) noexcept;
unsigned submit(Session*,int id,const char* code) noexcept;
bool poll(Session*,GammaPlay::Reply&) noexcept;
bool state(Session*,GammaPlay::State&) noexcept;
void depth(Session*,bool) noexcept;
void graphics_queue(Session*,void*) noexcept;
bool take_surface(Session*,unsigned*,GammaPlay::Camera*,void**,void**) noexcept;
bool profile(Session*,const unsigned char*,unsigned) noexcept;
void request_window(Session*,int,int,int,bool) noexcept;
bool read_window(Session*,void*,void(*)(void*,GammaPlay::Window,const GammaPlay::CollisionFace*,unsigned)) noexcept;
bool image(Session*,unsigned* dimensions,unsigned char* pixels,unsigned capacity,GammaPlay::Camera*,unsigned char* z) noexcept;
}
