#include "../xrEngine/GammaPlay.h"
#include "alife_object_registry.h"
#include "../xrScripts/luajit/lauxlib.h"
#include "GammaPlayLights.inl"
#include "../xrEngine/GammaAirApi.h"

// Versioned copy-only boundary. No renderer resources cross into the Lua VM.
static int GammaPlayHorizon(lua_State* vm){
    using Exchange=int (__cdecl *)(const int*,unsigned,char*,unsigned);
    const HMODULE module=GetModuleHandleW(L"xrRender_R4.dll");
    const auto exchange=module?reinterpret_cast<Exchange>(GetProcAddress(module,"GammaHorizonOptionsV1")):nullptr;
    if(!exchange)return luaL_error(vm,"R4 Horizon renderer unavailable");
    const int count=lua_gettop(vm);
    if(count!=0&&count!=4)return luaL_error(vm,"Expected mode mask, quality, focus cm and radius");
    int opts[4]={};
    for(int i=0;i<count;i++)opts[i]=luaL_checkint(vm,i+1);
    char answer[256]={};
    if(!exchange(opts,unsigned(count),answer,sizeof(answer)))return luaL_error(vm,"Invalid Horizon options");
    lua_pushstring(vm,answer);
    return 1;
}

static int GammaPlayAir(lua_State* vm){
    const int kind=luaL_checkint(vm,1);
    bool ok=false;
    if(kind>=0&&kind<=3){
        Fvector p;
        p.set(float(luaL_checknumber(vm,2)),float(luaL_checknumber(vm,3)),float(luaL_checknumber(vm,4)));
        ok=_valid(p)&&GammaAirApi::emitAt(unsigned(kind),p,float(luaL_checknumber(vm,5)));
    }else if(kind==4){
        ok=GammaAirApi::changeDoor(unsigned(luaL_checkint(vm,2)),float(luaL_checknumber(vm,3)),float(luaL_checknumber(vm,4)));
    }else if(kind==5){
        size_t size=0;
        const char* bytes=luaL_checklstring(vm,2,&size);
        ok=size<=65536&&GammaAirApi::layout(bytes,unsigned(size));
    }else if(kind==6)ok=true;
    if(!ok)return luaL_error(vm,"Invalid or unavailable air effect");
    GammaAirApi::Frame frame{};
    GammaAirApi::frameV2(frame);
    unsigned counts[3]={},mask=0;
    for(unsigned i=0;i<frame.count;i++){
        const auto medium=unsigned(frame.media[i].y);
        if(medium<3)++counts[medium];
        if(frame.media[i].w>=0&&frame.media[i].w<9)mask|=1u<<unsigned(frame.media[i].w);
    }
    char result[96];
    sprintf_s(result,"%u|%u|%u|%u|%u|%u",counts[0],counts[1],counts[2],frame.rooms,unsigned(frame.walls.y),mask);
    lua_pushstring(vm,result);
    return 1;
}
#include "Actor.h"
#include "xr_level_controller.h"

#include "inventory.h"
#include "Weapon.h"

// Fire is consumed asynchronously by CWeaponMagazined. Release on the first
// expenditure, weapon switch or timeout even when the graph has been removed.
static struct GammaPlayTrigger {
    bool pressed=false;
    int rounds=0;
    u32 tick=0;
    u16 weapon=0;
    void update(){
        if(!pressed)return;
        auto* actor=smart_cast<CActor*>(Level().CurrentControlEntity());
        if(!actor){pressed=false;return;}
        auto* item=smart_cast<CWeapon*>(actor->inventory().ActiveItem());
        if(item&&item->ID()==weapon&&item->GetAmmoElapsed()>=rounds&&Device.dwTimeGlobal-tick<220u)return;
        actor->IR_OnKeyboardRelease(kWPN_FIRE);
        pressed=false;
    }
} gammaTrigger;

static int GammaPlayCapacity(lua_State* vm){
    const int id=luaL_checkint(vm,1);
    if(id<1||id>=65535)return luaL_error(vm,"Invalid weapon ID");
    auto* item=smart_cast<CWeapon*>(Level().Objects.net_Find(u16(id)));
    if(!item)return luaL_error(vm,"No weapon");
    lua_pushinteger(vm,item->GetAmmoMagSize());
    return 1;
}
static const char* GammaTrigger(int action){
    if(action<0||action>2)return "Invalid weapon action";
    CActor* actor=smart_cast<CActor*>(Level().CurrentControlEntity());
    if(!actor||!actor->g_Alive()||actor->IsTalking())return "No player control";
    const int commands[]={kWPN_FIRE,kWPN_RELOAD,kWPN_FIREMODE_NEXT};
    if(gammaTrigger.pressed)return "Fire in progress";
    if(action==0){
        auto* item=smart_cast<CWeapon*>(actor->inventory().ActiveItem());
        if(!item||item->GetAmmoElapsed()<=0)return "No loaded firearm";
        gammaTrigger.weapon=item->ID();
        gammaTrigger.rounds=item->GetAmmoElapsed();
        gammaTrigger.tick=Device.dwTimeGlobal;
        gammaTrigger.pressed=true;
    }
    actor->IR_OnKeyboardPress(commands[action]);
    if(action!=0)actor->IR_OnKeyboardRelease(commands[action]);
    return nullptr;
}
static int GammaPlayWeapon(lua_State* vm){
    if(const char* error=GammaTrigger(luaL_checkint(vm,1)))return luaL_error(vm,"%s",error);
    return 0;
}
// World-space ray segment in X-Ray metres, resolved by the actual game collision database.
static int GammaPlayTrace(lua_State* vm){
    Fvector origin,dir;
    origin.set(float(luaL_checknumber(vm,1)),float(luaL_checknumber(vm,2)),float(luaL_checknumber(vm,3)));
    dir.set(float(luaL_checknumber(vm,4)),float(luaL_checknumber(vm,5)),float(luaL_checknumber(vm,6)));
    if(!_valid(origin)||!_valid(dir))return luaL_error(vm,"Invalid ray");
    const float distance=dir.magnitude();
    if(!(distance>=.001f&&distance<=5000.f)||origin.square_magnitude()>1.e12f)return luaL_error(vm,"Invalid trace extent");
    dir.mul(1.f/distance);
    const bool staticOnly=lua_toboolean(vm,7)!=0;
    collide::rq_result hit;
    const bool found=Level().ObjectSpace.RayPick(origin,dir,distance,staticOnly?collide::rqtStatic:collide::rqtBoth,hit,
        lua_toboolean(vm,8)?Level().CurrentControlEntity():nullptr);
    lua_pushboolean(vm,found);
    lua_pushnumber(vm,found?hit.range:distance);
    lua_pushinteger(vm,found&&hit.O?int(hit.O->ID()):-1);
    lua_pushinteger(vm,found?int(hit.element):-1);
    return 4;
}

// Safe graph lookup for authored markers. level.vertex_id assumes an in-bounds
// position and can assert before Lua can handle a bad placement.
static int GammaPlayVertex(lua_State* vm){
    Fvector p;
    p.x=float(luaL_checknumber(vm,1));
    p.y=float(luaL_checknumber(vm,2));
    p.z=float(luaL_checknumber(vm,3));
    const auto& graph=ai().level_graph();
    if(!_valid(p)||!graph.valid_vertex_position(p))
        return luaL_error(vm,"Position outside the active level");
    const u32 node=graph.vertex_id(p);
    if(!graph.valid_vertex_id(node))
        return luaL_error(vm,"No navigation cell at this position");
    const float ground=graph.vertex_plane_y(node,p.x,p.z);
    if(p.y<ground-.35f || p.y>ground+3.f)
        return luaL_error(vm,"Position too far from walkable ground");
    lua_pushinteger(vm,node);
    lua_pushnumber(vm,ground);
    return 2;
}

#include "PhysicsShellHolder.h"
#include "../xrPhysics/PhysicsShell.h"
#include "GammaPlayDynamics.inl"
#include "GammaPlayEntity.inl"
#include "GammaPlayCharacter.inl"
#include "GammaPlayProps.inl"
#include "GammaPlayAssemblies.inl"
#include "GammaPlayAction.inl"
#include "GammaTravel.inl"
#include "game_level_cross_table.h"
#include "game_graph.h"
#include "../xrEngine/Fmesh.h"
#include "HangingLamp.h"

// Off-window props still have a native pose. Edit that pose only while
// Jolt has returned its ownership token. Live commands go to the scene joint.
static int GammaParkedJoint(lua_State* vm){
    const int slot=luaL_checkint(vm,1),index=luaL_checkint(vm,2);
    if(slot<=0||slot>=65535||index<0||!g_pGameLevel||!Level().bReady)return 0;
    auto* object=smart_cast<CPhysicsShellHolder*>(Level().Objects.net_Find(u16(slot)));
    auto* pose=GammaSkeleton::assembly(object);
    if(!pose||pose->token||object->getDestroy()||object->H_Parent()||unsigned(index)>=pose->joints.size())return 0;
    if(pose->broken&(1u<<index))return 0;
    auto& joint=pose->joints[index];
    if(lua_gettop(vm)==4){
        const float low=float(luaL_checknumber(vm,3)),high=float(luaL_checknumber(vm,4));
        if(joint.type!=4||!_valid(low)||!_valid(high)||low>0||high<0||low<-PI||high>PI)return 0;
        joint.low[1]=low;
        joint.high[1]=high;
        if(low==high)joint.speed[1]=joint.effort[1]=0;
    }else if(lua_gettop(vm)==5){
        const int axis=luaL_checkint(vm,3);
        const float speed=float(luaL_checknumber(vm,4)),effort=float(luaL_checknumber(vm,5));
        if(axis<0||unsigned(axis)>=(joint.type==4?2u:joint.type)||!_valid(speed)||!_valid(effort)||effort<0)return 0;
        if(joint.type==4&&axis==1&&effort>0&&joint.low[1]==joint.high[1])return 0;
        joint.speed[axis]=speed;
        joint.effort[axis]=effort;
    }else return 0;
    // No bodies are instantiated here. Wake the affected pieces on re-entry.
    for(unsigned part:{joint.a,joint.b})
        if(part<pose->pieces.size()&&!(pose->fixed&(1u<<part)))pose->pieces[part].sleeping=0;
    lua_pushboolean(vm,1);
    return 1;
}

static int GammaLampControl(lua_State* vm){
    const int slot=luaL_checkint(vm,1),command=luaL_checkint(vm,2);
    if(slot<=0||slot>=65535||command< -1||command>1||!g_pGameLevel||!Level().bReady)return 0;
    auto* lamp=smart_cast<CHangingLamp*>(Level().Objects.net_Find(u16(slot)));
    if(!lamp||lamp->getDestroy())return 0;
    const int state=lamp->GammaLightState();
    if(state<0)return 0;
    if(command>=0&&state!=command){
        if(command)lamp->TurnOn();else lamp->TurnOff();
    }
    lua_pushinteger(vm,command>=0&&state!=command?lamp->GammaLightState():state);
    return 1;
}

// CHangingLamp expects both named bones at spawn. Validate references
// before registration and never hide the entire skeleton when switching off.
static bool GammaLampBone(IReader& reader,unsigned count,const char* target,string64& root){
    const unsigned bytes=reader.find_chunk(OGF_S_BONE_NAMES);
    if(bytes<4||bytes>reader.elapsed()||reader.r_u32()!=count)return false;
    const char* p=static_cast<const char*>(reader.pointer());
    const char* end=p+bytes-4;
    bool found=false;
    for(unsigned i=0;i<count;++i){
        const char* stop=static_cast<const char*>(memchr(p,0,end-p));
        if(!stop||stop==p||stop-p>=sizeof(root))return false;
        const char* parent=stop+1;
        const char* next=static_cast<const char*>(memchr(parent,0,end-parent));
        if(!next||size_t(end-next)<1+sizeof(Fobb))return false;
        if(!*parent)xr_strcpy(root,p);
        else if(!strcmp(p,target))found=true;
        p=next+1+sizeof(Fobb);
    }
    return found&&*root;
}

// Resolve the model in the gameplay VFS before allocating an A-Life ID.
// Reject animation controllers and non-skeletal OGF files here.
static bool GammaRigidVisual(const char* name,size_t n,int mode,const char* lampBone,string64& root){
    if(!n||n>180||name[0]=='/'||name[n-1]=='/')return false;
    string256 file;
    for(size_t i=0;i<n;++i){
        const char c=name[i];
        if(c=='/'&&i&&name[i-1]=='/')return false;
        if(!(c>='a'&&c<='z')&&!(c>='0'&&c<='9')&&c!='/'&&c!='_'&&c!='-')return false;
        file[i]=c=='/'?'\\':c;
    }
    file[n]=0;xr_strcat(file,".ogf");
    IReader* reader=FS.r_open("$game_meshes$",file);
    if(!reader)return false;
    const bool rigid=reader->find_chunk(OGF_HEADER)>=2&&reader->r_u8()==4&&reader->r_u8()==MT_SKELETON_RIGID&&
        reader->find_chunk(OGF_S_IKDATA)>0&&reader->find_chunk(OGF_S_BONE_NAMES)>=4;
    const unsigned bones=rigid?reader->r_u32():0;
    const bool ok=bones>=(mode==epotSkeleton?1u:2u)&&bones<=32&&(!lampBone||GammaLampBone(*reader,bones,lampBone,root));
    FS.r_close(reader);
    return ok;
}
static int GammaSpawnPhysics(lua_State* vm){
    const int arity=lua_gettop(vm);
    const bool fixture=arity==13||arity==15;
    const bool oriented=arity==10||arity==15;
    if((!fixture&&arity!=8&&arity!=10)||!lua_isboolean(vm,8))return luaL_error(vm,"Expected position, visual, type, mass, yaw and snap");
    if(!g_pGameLevel||!Level().bReady||!OnServer()||!IsGameTypeSingle()||!GammaPlayActive||
       !GammaPlayActive->spawnPropsInJolt||!ai().get_alife())return luaL_error(vm,"Jolt world unavailable");
    auto *game=Level().Server?smart_cast<game_sv_Single*>(Level().Server->game):nullptr;
    if(!game||&game->alife()!=ai().get_alife())return luaL_error(vm,"No active A-Life session");
    const char* section=fixture?"lights_hanging_lamp":"physic_object";
    if(!pSettings->section_exist(section)||!pSettings->line_exist(section,"class"))return luaL_error(vm,"Missing physics section");
    const char* cls=pSettings->r_string(section,"class");
    if(fixture?strcmp(cls,"SO_HLAMP")&&strcmp(cls,"O_HLAMP"):strcmp(cls,"O_PHYS_S")&&strcmp(cls,"O_PHYSIC"))return luaL_error(vm,"Invalid physics section");
    size_t length=0;
    const char* visual=luaL_checklstring(vm,4,&length);
    const int mode=luaL_checkint(vm,5);
    const float mass=float(luaL_checknumber(vm,6)),yaw=float(luaL_checknumber(vm,7));
    const float pitch=oriented?float(luaL_checknumber(vm,arity-1)):0.f;
    const float bank=oriented?float(luaL_checknumber(vm,arity)):0.f;
    if(mode<epotFixedChain||mode>epotSkeleton||!_valid(yaw)||!_valid(pitch)||!_valid(bank)||!_valid(mass)||mass<.1f||mass>10000.f)
        return luaL_error(vm,"Invalid physics parameters");
    const char* bone=nullptr;
    string64 root={};
    float brightness=0,range=0;
    int rgb=0;
    if(fixture){
        size_t n=0;
        bone=luaL_checklstring(vm,9,&n);
        rgb=luaL_checkint(vm,10);
        brightness=float(luaL_checknumber(vm,11));
        range=float(luaL_checknumber(vm,12));
        if(!n||n>=64||n!=strlen(bone)||mode!=epotSkeleton||rgb<0||rgb>0xffffff||
           !_valid(brightness)||brightness<=0||brightness>100||!_valid(range)||range<.1f||range>100||
           !lua_isboolean(vm,13))return luaL_error(vm,"Invalid fixture parameters");
    }
    GammaPlayVertex(vm);
    const u32 node=u32(lua_tointeger(vm,-2));
    const auto graph=ai().cross_table().vertex(node).game_vertex_id();
    if(!ai().game_graph().valid_vertex_id(graph))return luaL_error(vm,"No game vertex");
    if(!GammaRigidVisual(visual,length,mode,bone,root))return luaL_error(vm,"Expected a rigid skeletal OGF under meshes");
    Fvector pos;pos.set(float(lua_tonumber(vm,1)),float(lua_tonumber(vm,2)),float(lua_tonumber(vm,3)));
    if(lua_toboolean(vm,8))pos.y=float(lua_tonumber(vm,-1))+.12f;
    auto& sim=game->alife();
    auto* item=sim.spawn_item(section,pos,node,graph,u16(-1),false);
    auto* object=smart_cast<CSE_ALifeObjectPhysic*>(item);
    auto* lamp=smart_cast<CSE_ALifeObjectHangingLamp*>(item);
    if(fixture?!lamp:!object){
        if(item){sim.server().FreeID(item->ID,0);F_entity_Destroy(item);}
        return luaL_error(vm,"Cannot create physics object");
    }
    string256 path;xr_strcpy(path,visual);
    for(char* p=path;*p;++p)if(*p=='/')*p='\\';
    item->o_Angle.set(pitch,yaw,bank);
    if(fixture){
        using Lamp=CSE_ALifeObjectHangingLamp;
        lamp->set_visual(path);
        lamp->fixed_bones=root;
        lamp->light_main_bone=bone;
        lamp->light_ambient_bone=bone;
        lamp->color=0xff000000u|u32(rgb);
        lamp->brightness=brightness;
        lamp->range=range;
        lamp->flags.set(Lamp::flTypeSpot,FALSE);
        lamp->flags.set(Lamp::flPhysic,TRUE);
        lamp->flags.set(Lamp::flCastShadow,lua_toboolean(vm,13));
        sim.register_object(lamp,true);
    }else{
        object->set_visual(path);
        object->type=mode;
        object->mass=mass;
        object->_flags.set(CSE_PHSkeleton::flActive,TRUE);
        sim.register_object(object,true);
    }
    lua_pushinteger(vm,item->ID);
    return 1;
}
static int GammaPlayEvent(lua_State* vm){
    size_t n=0,m=0;
    const char* name=luaL_checklstring(vm,1,&n);
    const char* value=luaL_optlstring(vm,2,"",&m);
    auto* h=GammaPlayActive;
    if(!h||!h->event||!n||n>=96||m>=1024||strlen(name)!=n||strlen(value)!=m)
        return luaL_error(vm,"Invalid GRE event");
    h->event(h->self,name,value);return 0;
}
static unsigned GammaPlayResidents(unsigned from,GammaPlay::Resident* rows,unsigned limit){
    auto* sim=ai().get_alife();
    if(!g_pGameLevel||!sim||!rows||from>=65535)return 0;
    const auto &all=sim->objects().objects();
    unsigned n=0;
    for(auto it=all.lower_bound(u16(from));it!=all.end()&&n<limit;++it){
        auto* o=it->second;
        if(!o)continue;
        auto &r=rows[n++];
        r.id=o->ID;r.parent=o->ID_Parent;r.graph=o->m_tGraphID;
        r.node=o->m_tNodeID;r.online=!!o->m_bOnline;
        auto* local=r.online?Level().Objects.net_Find(o->ID):nullptr;
        const auto& p=local?local->Position():o->o_Position;
        r.x=p.x;r.y=p.y;r.z=-p.z;
        strncpy_s(r.section,*o->s_name,_TRUNCATE);
    }
    return n;
}
static bool GammaPlayBody(unsigned id,GammaPlay::Body* out,float x,float y,float z){
    if(!g_pGameLevel||id>=65535||!out||GammaDynamics::contains(id))return false;
    auto *o=smart_cast<CPhysicsShellHolder*>(Level().Objects.net_Find(u16(id)));
    if(!o||o->getDestroy()||o->H_Parent())return false;
    if(auto* prop=GammaProps::find(o))return GammaProps::body(*prop,*out,x,y,z);
    auto* shell=o->PPhysicsShell();
    if(!shell||!shell->isActive())return false;
    Fvector velocity,impulse;
    impulse.set(x,y,-z);
    const float magnitude=impulse.magnitude();
    if(!_valid(impulse)||!(magnitude<=10000.f))return false;
    if(magnitude>EPS_S){
        impulse.mul(1.f/magnitude);
        shell->applyImpulse(impulse,magnitude);
    }
    o->PHGetLinearVell(velocity);
    out->mass=shell->getMass();
    out->vx=velocity.x;out->vy=velocity.y;out->vz=-velocity.z;
    return _valid(velocity);
}
static void GammaPlayCommand(const GammaPlay::Command& request,const CALifeSimulator* sim,lua_State* vm,GammaPlay::Reply* immediate=nullptr){
    GammaPlay::Reply out{};
    out.token=request.token;
    if(request.lookup==GammaPlay::travelRequest){
        GammaPlay::TravelOrder order{};
        memcpy(&order,request.code,sizeof(order));
        if(const char* reason=GammaTravel::save(order,vm,out)){out.status=-1;strcpy_s(out.text,reason);}
    }else if(request.lookup==GammaPlay::taskRequest){
        GammaPlay::TaskOrder order{};
        memcpy(&order,request.code,sizeof(order));
        if(const char* reason=GammaTaskCommand(order,out)){out.status=-1;strcpy_s(out.text,reason);}
    }else if(request.lookup==GammaPlay::inventoryRequest){
        GammaPlay::InventoryOrder order{};
        memcpy(&order,request.code,sizeof(order));
        if(immediate){out.status=-1;strcpy_s(out.text,"Inventory requires the gameplay queue");}
        else if(const char* reason=GammaInventory::request(order,out)){out.status=-1;strcpy_s(out.text,reason);}
        else if(GammaInventory::pending.token==request.token)return;
    }else if(request.lookup==GammaPlay::nativeRequest){
        GammaPlay::Intent intent{};
        memcpy(&intent,request.code,sizeof(intent));
        if(const char* reason=GammaAction(intent,out)){out.status=-1;strcpy_s(out.text,reason);}
    }else if(request.lookup>=0){
        u64 key=0;
        memcpy(&key,request.code,sizeof(key));
        const auto slot=u16(request.lookup);
        auto* o=sim&&key&&key==GammaRegistry::identity(slot)?sim->objects().object(slot,true):nullptr;
        if(o){
            out.id=o->ID;out.parent=o->ID_Parent;out.graph=o->m_tGraphID;out.node=o->m_tNodeID;
            out.online=!!o->m_bOnline;
            out.x=o->o_Position.x;out.y=o->o_Position.y;out.z=-o->o_Position.z;
            strncpy_s(out.text,*o->s_name,_TRUNCATE);
        }else out.status=-1;
    }else if(vm){
        const int top=lua_gettop(vm);
        lua_register(vm,"gre_emit",GammaPlayEvent);
        lua_register(vm,"gre_level_vertex",GammaPlayVertex);
        lua_register(vm,"gre_spawn_physics",GammaSpawnPhysics);
        lua_register(vm,"gre_lamp",GammaLampControl);
        lua_register(vm,"gre_parked_joint",GammaParkedJoint);
        lua_register(vm,"gre_character_impulse",GammaCharacterImpulse);
        lua_register(vm,"gre_character_state",GammaCharacterState);
        lua_register(vm,"gre_character_backend",GammaCharacterBackend);
        lua_register(vm,"gre_psy_phantoms",GammaPsyPhantoms);
        lua_register(vm,"gre_poltergeist_form",GammaPoltergeistForm);
        lua_register(vm,"gre_ladder_frame",GammaLadderFrame);
        lua_register(vm,"gre_water_column",GammaWaterColumn);
        lua_register(vm,"gre_swimming",GammaSwimming);
        lua_register(vm,"gre_navigation_step",GammaNavigationStep);
        lua_register(vm,"gre_monster_leap",GammaMonsterLeap);
        lua_register(vm,"gre_monster_leaping",GammaMonsterLeaping);
        lua_register(vm,"gre_floor_material",GammaFloorMaterial);
        lua_register(vm,"gre_material_radiation",GammaMaterialRadiation);
        lua_register(vm,"gre_character_gravity",GammaCharacterGravity);
        lua_register(vm,"gre_r4_lights",GammaPlayLights::status);
        lua_register(vm,"gre_weapon_action",GammaPlayWeapon);
        lua_register(vm,"gre_trace",GammaPlayTrace);
        lua_register(vm,"gre_air",GammaPlayAir);
        lua_register(vm,"gre_horizon",GammaPlayHorizon);
        lua_register(vm,"gre_capacity",GammaPlayCapacity);
        int rc=luaL_loadbuffer(vm,request.code,strlen(request.code),"@GRE");
        if(!rc)rc=lua_pcall(vm,0,1,0);
        out.status=rc;
        const char* text=lua_tostring(vm,-1);
        if(!text&&lua_isboolean(vm,-1))text=lua_toboolean(vm,-1)?"true":"false";
        if(text)strncpy_s(out.text,text,_TRUNCATE);
        else if(!lua_isnil(vm,-1))out.status=-3;
        lua_settop(vm,top);
    }else out.status=-2;
    if(immediate)*immediate=out;
    else GammaPlayActive->reply(GammaPlayActive->self,&out);
}

// Only the X-Ray level update accesses the live CDB. GRE consumes the
// resulting bounded window on its own physics tick, in GRE coordinates.
static void GammaPlayCollision(CLevel& level){
    auto *host=GammaPlayActive;
    GammaPlay::Window w{};
    if(!host->requestWindow(host->self,&w))return;
    auto *model=level.ObjectSpace.GetStaticModel();
    if(!model){host->publishWindow(host->self,w,nullptr,GammaPlay::maxFaces+1);return;}
    Fvector centre,extent;
    centre.set(w.x*16.f+8,w.y*16.f+8,-w.z*16.f-8);
    extent.set(24,24,24);
    CDB::COLLIDER c;
    c.box_options(CDB::OPT_FULL_TEST);
    c.box_query(model,centre,extent);
    auto solid=[host](const CDB::RESULT& triangle){
        const auto id=unsigned(triangle.id);
        if(host->firstAuthored && id>=host->firstAuthored && id-host->firstAuthored<host->authoredCount)
            return (host->authored[id-host->firstAuthored].flags & GammaPlay::streamAuthored)!=0;
        return GammaSolidMaterial(triangle.material);
    };
    unsigned count=0;
    for(int i=0;i<c.r_count();++i)if(solid(c.r_begin()[i]))++count;
    if(count>GammaPlay::maxFaces){host->publishWindow(host->self,w,nullptr,count);return;}
    xr_vector<GammaPlay::CollisionFace> faces;
    faces.resize(count);
    unsigned written=0;
    for(int i=0;i<c.r_count();++i){
        const auto &triangle=c.r_begin()[i];
        if(!solid(triangle))continue;
        auto& dst=faces[written++];
        dst.flags=unsigned(triangle.dummy);
        for(unsigned j=0;j<3;++j){
            const auto &p=triangle.verts[j?3-j:0];
            dst.xyz[j*3]=p.x;dst.xyz[j*3+1]=p.y;dst.xyz[j*3+2]=-p.z;
        }
    }
    host->publishWindow(host->self,w,faces.data(),count);
}
#include "GammaRegistry.h"
#include "GammaPlayJoltSave.inl"
static unsigned GammaPlayObjects(GammaPlay::Object* rows,unsigned capacity){
    if(!g_pGameLevel||!Level().bReady)return 0;
    auto& list=Level().Objects;
    const unsigned size=list.o_count();
    if(!rows||size>capacity)return size;
    unsigned count=0;
    for(unsigned i=0;i<size;++i){
        auto* o=list.o_get_by_iterator(i);
        if(!o||o->getDestroy()||o->ID()==0xffff)continue;
        auto& dst=rows[count++];
        const auto& p=o->Position();
        dst.id=o->ID();dst.identity=GammaRegistry::identity(o->ID());
        dst.x=p.x;dst.y=p.y;dst.z=-p.z;
        // Broad phase for the GRE physics window. A parked fragment can be
        // near the player even when the original A-Life object is far away.
        dst.fractureReach=-1.f;
        const auto it=GammaSkeleton::poses.find(o->ID());
        if(it!=GammaSkeleton::poses.end()&&it->second.owner==o&&it->second.prop&&it->second.broken){
            float reach2=0.f;
            for(const auto& part:it->second.pieces){
                Fvector at;GammaSkeleton::unpack(at,part.origin);
                reach2=_max(reach2,p.distance_to_sqr(at));
            }
            dst.fractureReach=sqrtf(reach2);
        }
        const char* name=o->cNameSect().c_str();
        strncpy_s(dst.section,name?name:"",_TRUNCATE);
    }
    return count;
}
static void GammaPlayPublish(CLevel& level){
    if(!GammaPlayActive || !level.bReady || !level.game || Device.dwPrecacheFrame)return;
    GammaMotion::pollSpawn(level);
    GammaPlayActive->objects=GammaPlayObjects;
    GammaPlayActive->identity=[](unsigned slot)->unsigned long long{
        return g_pGameLevel&&Level().bReady&&slot<65535?GammaRegistry::identity(u16(slot)):0;
    };
    GammaPlayActive->resolve=[](unsigned long long id)->int{
        if(!g_pGameLevel||!Level().bReady||!id)return -1;
        const auto slot=GammaRegistry::resolve(id);
        return slot==0xffff?-1:int(slot);
    };
    GammaPlayActive->residents=GammaPlayResidents;
    GammaPlayActive->body=GammaPlayBody;
    GammaPlayActive->dynamics=GammaDynamics::transfer;
    GammaPlayActive->entity=GammaPlayEntity;
    GammaPlayActive->rig=GammaDynamics::rig;
    GammaPlayActive->controller=GammaMotion::transfer;
    GammaPlayActive->waterAt=[](float x,float y,float z,float* bed){
        Fvector point;point.set(x,y,-z);
        if(bed)*bed=-FLT_MAX;
        return GammaMotion::sampleWater(point,bed);
    };
    GammaPlayActive->script=[](const GammaPlay::Command* c,GammaPlay::Reply* r){
        if(!g_pGameLevel){r->status=-2;return;}
        GammaPlayCommand(*c,ai().get_alife(),ai().script_engine().lua(),r);
    };
    GammaPlayCollision(level);
    gammaTrigger.update();
    GammaPlayLights::tick();
    GammaPlay::Command command{};
    GammaInventory::settle();
    for(unsigned n=0;n<4&&!GammaInventory::pending.token&&GammaPlayActive->next(GammaPlayActive->self,&command);++n)
    {
        GammaPlayCommand(command,ai().get_alife(),ai().script_engine().lua());
        if(command.lookup==GammaPlay::travelRequest)break;
    }
    static GammaPlay::State snapshot{};
    if(snapshot.frame && Device.dwFrame-snapshot.frame<4)return;
    snapshot.frame=Device.dwFrame;
    snapshot.online=level.Objects.o_count();
    auto* life=ai().get_alife();
    snapshot.population=life?unsigned(life->objects().objects().size()):0;
    // Use the running level VM, including its real game bindings.
    lua_State* L=ai().script_engine().lua();
    snapshot.luaHour=-1;
    if(L){
        const int top=lua_gettop(L);
        lua_getglobal(L,"level");
        if(lua_istable(L,-1)){
            lua_getfield(L,-1,"get_time_hours");
            if(lua_isfunction(L,-1)&&lua_pcall(L,0,1,0)==0&&lua_isnumber(L,-1))
                snapshot.luaHour=lua_tointeger(L,-1);
        }
        lua_settop(L,top);
    }
    auto& weather=g_pGamePersistent->Environment();
    snapshot.hour=weather.GetGameTime()/3600.f;
    if(auto* e=weather.CurrentEnv){
        snapshot.density=e->fog_density;
        memcpy(snapshot.sun,&e->sun_color.x,12);
        memcpy(snapshot.fog,&e->fog_color.x,12);
    }
    GammaPlayActive->publish(GammaPlayActive->self,&snapshot);
}
