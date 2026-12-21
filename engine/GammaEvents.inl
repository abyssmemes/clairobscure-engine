#include "GammaEvents.h"
#include "Hit.h"
#include "script_hit.h"
#include "script_binder_object_wrapper.h"
#include "WeaponMagazinedWGrenade.h"
#include "../xrScripts/luajit/lauxlib.h"

// All functions below run on the xrGame script thread. The Lua registry
// owns subscriptions and releases them with the VM, including on reload.
namespace GammaEvents {
static char registryKey;
static void report(lua_State* vm,const char* event){
    const char* message=lua_tostring(vm,-1);
    Msg("! Gamma callback %s: %s",event,message?message:"non-string Lua error");
}
void install(lua_State* vm){
    static const char source[]=
#include "GammaEvents.inc"
    ;
    const int top=lua_gettop(vm);
    lua_pushlightuserdata(vm,&registryKey);
    if(luaL_loadbuffer(vm,source,sizeof(source)-1,"@GammaEvents.lua")||lua_pcall(vm,0,1,0)){
        report(vm,"install");
    }else{
        lua_rawset(vm,LUA_REGISTRYINDEX);
    }
    lua_settop(vm,top);
}
static void push(lua_State* L,int v){lua_pushinteger(L,v);}
static void push(lua_State* L,float v){lua_pushnumber(L,v);}
static void push(lua_State* L,bool v){lua_pushboolean(L,v);}
static void push(lua_State* L,const char* v){lua_pushstring(L,v);}
static void push(lua_State* L,CScriptGameObject* v){if(v)luabind::object(L,v).pushvalue();else lua_pushnil(L);}
// Delay object conversion until a listener is present, especially during level load.
static CScriptGameObject* scriptObject(CObject* object){
    auto* game=object?smart_cast<CGameObject*>(object):nullptr;
    return game?game->lua_game_object():nullptr;
}
static void push(lua_State* L,CObject* object){push(L,scriptObject(object));}
static void push(lua_State* L,const Fvector& direction){luabind::object(L,direction).pushvalue();}
static void push(lua_State* L,const SHit* hit){
    CScriptHit snapshot;
    snapshot.m_tHitType=int(hit->hit_type);
    snapshot.m_fPower=hit->power;
    snapshot.m_fImpulse=hit->impulse;
    snapshot.m_tDirection=hit->dir;
    snapshot.m_tpDraftsman=scriptObject(hit->who);
    luabind::object(L,snapshot).pushvalue();
}
static void push(lua_State* L,CScriptBinderObjectWrapper* v){
    luabind::detail::wrap_access::ref(*v).get(L);
}
// Leave registry, dispatcher and event name on the stack only for a subscriber.
static bool subscribed(lua_State* L,const char* name){
    if(!L)return false;
    const int top=lua_gettop(L);
    lua_pushlightuserdata(L,&registryKey);
    lua_rawget(L,LUA_REGISTRYINDEX);
    if(!lua_istable(L,-1)){lua_settop(L,top);return false;}
    lua_getfield(L,-1,"subscriptions");
    lua_getfield(L,-1,name);
    if(lua_isnil(L,-1)){lua_settop(L,top);return false;}
    lua_pop(L,2);
    lua_getfield(L,-1,"send");
    lua_pushstring(L,name);
    return true;
}
bool motion(CGameObject* item,shared_str& selected){
    static bool notifying=false;
    if(notifying||!g_actor||!item||item->H_Parent()!=g_actor)return true;
    const char* name="actor_on_hud_animation_play";
    auto* L=ai().script_engine().lua();
    if(!subscribed(L,name))return true;
    const int top=lua_gettop(L)-3;
    push(L,false);
    push(L,selected.c_str());
    push(L,item->lua_game_object());
    push(L,g_actor->lua_game_object());
    bool play=true;
    notifying=true;
    const int error=lua_pcall(L,5,1,0);
    notifying=false;
    if(error)report(L,name);
    else if(lua_type(L,-1)==LUA_TSTRING){
        size_t length=0;
        const char* value=lua_tolstring(L,-1,&length);
        if(length&&length<=220&&strlen(value)==length){
            if(!strcmp(value,"$cancel"))play=false;
            else selected=value;
        }
    }
    lua_settop(L,top);
    return play;
}
template<class... Args>
static bool dispatch(const char* name,bool veto,Args... args){
    auto* L=ai().script_engine().lua();
    if(!subscribed(L,name))return true;
    const int top=lua_gettop(L)-3;
    lua_pushboolean(L,veto);
    (push(L,args),...);
    bool allow=true;
    if(lua_pcall(L,2+sizeof...(args),1,0))report(L,name);
    else allow=lua_toboolean(L,-1)!=0;
    lua_settop(L,top);
    return allow;
}
void spawn(CObject* object){
    if(smart_cast<CGameObject*>(object))dispatch("game_object_on_net_spawn",false,object);
}
bool pickup(unsigned who,CObject* object){
    return !g_actor||g_actor->ID()!=who||dispatch("actor_on_item_before_pickup",true,object);
}
bool beforeHit(CGameObject* target,const SHit& hit,bool npc){
    if(npc)return dispatch("npc_on_before_hit",true,target,&hit,int(hit.boneID));
    return target!=g_actor||dispatch("actor_on_before_hit",true,&hit,int(hit.boneID));
}
void hit(CGameObject* target,float amount,const Fvector& direction,CObject* source,int bone){
    if(target==g_actor&&amount>0.f)dispatch("actor_on_hit_callback",false,target,amount,direction,source,bone);
}
void update(CScriptBinderObjectWrapper& binder,unsigned delta,bool first){
    if(!g_actor||!binder.m_object||&binder.m_object->object()!=g_actor)return;
    if(first){
        dispatch("on_game_load",false,&binder);
        dispatch("actor_on_first_update",false,&binder,int(delta));
    }
    if(g_actor&&g_actor->g_Alive())dispatch("actor_on_update",false,&binder,int(delta));
}
void actor(const char* name,CGameObject* owner,CGameObject* item){
    if(!owner||owner!=g_actor)return;
    CObject* obj=item;
    if(!strcmp(name,"actor_on_item_use")&&item)dispatch(name,false,obj,item->cNameSect().c_str());
    else dispatch(name,false,obj);
}
void info(const CGameObject* owner,const char* id){
    if(owner&&owner==g_actor)dispatch("actor_on_info_callback",false,owner->lua_game_object(),id);
}
void fired(CGameObject* owner,CWeapon* gun){
    if(!owner||owner!=g_actor||!gun)return;
    int bullets=gun->GetAmmoElapsed(),ammo=gun->GetAmmoType(),grenades=0,grenadeType=0;
    if(auto* gl=smart_cast<CWeaponMagazinedWGrenade*>(gun)){
        grenades=int(gl->m_magazine2.size());
        grenadeType=gl->m_ammoType2;
        if(gl->m_bGrenadeMode){
            std::swap(bullets,grenades);
            std::swap(ammo,grenadeType);
        }
    }
    dispatch("actor_on_weapon_fired",false,owner,gun,bullets,grenades,ammo,grenadeType);
}
bool beforeFire(CWeapon* gun){
    return !g_actor||gun->H_Parent()!=g_actor||dispatch("actor_on_weapon_before_fire",true);
}
bool step(int material,float power,bool hud){
    return dispatch("actor_on_footstep",true,material,power,hud);
}
void jump(bool landing,float speed){
    if(landing)dispatch("actor_on_land",false,speed);
    else dispatch("actor_on_jump",false);
}
bool key(const char* before,const char* after,int code,int action,bool disabled){
    if(*before&&!dispatch(before,true,code,action,disabled))return false;
    dispatch(after,false,code);
    return true;
}
}
void GammaInstallEvents(lua_State* vm){GammaEvents::install(vm);}
