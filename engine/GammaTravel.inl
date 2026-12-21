#include "alife_graph_registry.h"
#include "game_graph.h"

namespace GammaTravel {
// ClientSave must run on the source level. Only the server snapshot is
// relocated. Restore it even when the native writer rejects the checkpoint.
struct Departure {
    CSE_ALifeCreatureActor& actor;
    const GameGraph::_GRAPH_ID graph;
    const u32 node;
    const Fvector position,acceleration,velocity;
    const u16 state,items;
    const Flags8 skeletonFlags;
    explicit Departure(CSE_ALifeCreatureActor& a):actor(a),graph(a.m_tGraphID),
        node(a.m_tNodeID),position(a.o_Position),acceleration(a.accel),
        velocity(a.velocity),state(a.mstate),items(a.m_u16NumItems),skeletonFlags(a.CSE_PHSkeleton::_flags){}
    ~Departure(){
        actor.m_tGraphID=graph;
        actor.m_tNodeID=node;
        actor.o_Position=position;
        actor.accel=acceleration;
        actor.velocity=velocity;
        actor.mstate=state;
        actor.m_u16NumItems=items;
        actor.CSE_PHSkeleton::_flags=skeletonFlags;
    }
};

static const char* save(const GammaPlay::TravelOrder& order,lua_State* vm,GammaPlay::Reply& out){
    if(!vm||!GammaPlayActive||!ai().get_alife()||!order.actor||order.actor!=GammaRegistry::identity(0))
        return "Missing or replaced actor";
    auto* game=Level().Server?smart_cast<game_sv_Single*>(Level().Server->game):nullptr;
    if(!game||&game->alife()!=ai().get_alife())return "A-Life session unavailable";
    auto& sim=game->alife();
    auto* actor=sim.graph().actor();
    if(!actor||actor->m_holderID!=u16(-1)||!actor->g_Alive())return "Actor cannot travel";
    const auto& graph=ai().game_graph();
    const auto from=graph.vertex(actor->m_tGraphID)->level_id();
    GameGraph::_GRAPH_ID arrival=GameGraph::_GRAPH_ID(-1);
    Fvector requested;
    requested.set(order.x,order.y,-order.z);
    float best=order.radius*order.radius;
    for(u32 i=0;i<graph.header().vertex_count();++i){
        const auto* v=graph.vertex(GameGraph::_GRAPH_ID(i));
        if(v->level_id()==from||v->level_vertex_id()==u32(-1))continue;
        if(xr_strcmp(*graph.header().level(v->level_id()).name(),order.level))continue;
        const float d=requested.distance_to_sqr(v->level_point());
        if(d<=best){arrival=GameGraph::_GRAPH_ID(i);best=d;}
    }
    if(!graph.valid_vertex_id(arrival))return "No destination on another level within radius";
    string_path path;
    sprintf_s(path,"%s\\level.ai",order.level);
    if(!FS.exist("$game_levels$",path))return "Destination navigation is not mounted";

    // The session accepts only 17 lowercase hex digits for the paired tag.
    char script[360];
    sprintf_s(script,"local a=level.object_by_id(0) "
        "assert(a and a:alive() and not game.get_saves_lock_status()) "
        "xr_logic.pstor_store(a,'gre_checkpoint','%s')",order.tag);
    const int top=lua_gettop(vm);
    const bool ready=luaL_loadbuffer(vm,script,strlen(script),"@GRE Travel")==0&&lua_pcall(vm,0,0,0)==0;
    lua_settop(vm,top);
    if(!ready)return "Travel save unavailable";
    Level().ClientSend();
    Level().ClientSave();
    if(order.actor!=GammaRegistry::identity(0)||sim.graph().actor()!=actor)return "Player changed during save";
    const auto* v=graph.vertex(arrival);
    {
        Departure restore(*actor);
        actor->m_tGraphID=arrival;
        actor->m_tNodeID=v->level_vertex_id();
        actor->o_Position=v->level_point();
        actor->velocity.set(0,0,0);
        actor->accel.set(0,0,0);
        actor->mstate=0;
        actor->m_u16NumItems=0;
        // ClientSave also records the player's sync item in CSE_PHSkeleton.
        // Restoring it on another level would queue the source-map feet as
        // a second teleport on Jolt's first tick. Keep other actors intact.
        actor->CSE_PHSkeleton::_flags.set(CSE_PHSkeleton::flSavedData,FALSE);
        sim.save(order.save,false);
    }
    if(strcmp(GammaPlayActive->savedCheckpoint,order.save))return "Travel checkpoint not written";
    out.graph=arrival;
    out.node=v->level_vertex_id();
    out.x=v->level_point().x;
    out.y=v->level_point().y;
    out.z=-v->level_point().z;
    strcpy_s(out.text,order.level);
    return nullptr;
}
}
