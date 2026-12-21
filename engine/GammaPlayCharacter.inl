#include "CharacterPhysicsSupport.h"
#include "GammaRigGroups.h"
#include <unordered_map>
#include "PHMovementControl.h"
#include "../xrPhysics/PHCharacter.h"
#include "../xrPhysics/IPHCapture.h"
extern "C" __declspec(dllimport) bool GammaPhysicsCanDetach();
#include "Hit.h"
#include "detail_path_manager.h"
#include "../xrServerEntities/PHSynchronize.h"
#include "../xrPhysics/PHJointDestroyInfo.h"
#include "../xrPhysics/PHShellSplitter.h"
#include "../xrPhysics/console_vars.h"

// Actor input and AI path following still produce intent. The GRE character
// owns displacement, gravity and contacts until the loan is returned.
namespace GammaMotion {
// xrGame snapshots use object-space feet, not the centre of a physics body.
// Keep a stable sync item for the lifetime of this actor's ownership token.
struct Snapshot final:CPHSynchronize {
    SPHNetState current{};
    Fvector target{0,0,0},velocity{0,0,0},floor{0,1,0};
    bool relocating=false,setVelocity=false;
    void publish(const Fvector& p,const Fvector& v,bool reset){
        current.previous_position=reset?p:current.position;
        current.position=p;current.linear_vel=v;current.enabled=true;
        current.quaternion.identity();current.previous_quaternion.identity();
        current.force.set(0,0,0);current.torque.set(0,0,0);current.angular_vel.set(0,0,0);
    }
    void get_State(SPHNetState& out) override{out=current;}
    void set_State(const SPHNetState& in) override{
        if(!_valid(in.position)||!_valid(in.linear_vel)||in.linear_vel.square_magnitude()>1.e5f||
           !Level().ObjectSpace.GetBoundingVolume().contains(in.position))return;
        target=in.position;velocity=in.linear_vel;
        relocating=true;setVelocity=true;
    }
    void cv2obj_Xfrom(const Fquaternion&,const Fvector&,Fmatrix&) override{}
    void cv2bone_Xfrom(const Fquaternion&,const Fvector&,Fmatrix&) override{}
};
// Borrowed by xrGame input code through PHCapture(). The physics constraint
// belongs to the GRE space, so the old capture factory never owns this object.
static bool movableRig(CPhysicsShellHolder* object,u16 hit,int& bone);
struct Grip final:IPHCapture {
    CPhysicsShellHolder* target=nullptr;
    int id=-1,bone=-1;
    bool Failed() override{return !target;}
    void Release() override{target=nullptr;id=bone=-1;}
    void RemoveConnection(IPhysicsShellHolder* o) override{if(o==target)Release();}
    bool take(CPhysicsShellHolder* o,u16 hit){
        if(!o||target||o->getDestroy()||o->H_Parent())return false;
        auto* shell=o->PPhysicsShell();
        if(!shell&&movableRig(o,hit,bone)){
            target=o;id=int(o->ID());return true;
        }
        if(o->character_physics_support())return false;
        if(!shell&&GammaDynamics::Direct::present(o)){
            target=o;id=int(o->ID());return true;
        }
        if(!shell||!shell->isActive()||!shell->isFullActive()||shell->PPhysicsShellAnimator()||
           shell->get_ElementsNumber()!=1||shell->get_JointsNumber()!=0||
           shell->get_ElementByStoreOrder(0)->isFixed())return false;
        target=o;id=int(o->ID());return true;
    }
    int poll(){
        if(target&&(Level().Objects.net_Find(u16(id))!=target||target->getDestroy()||target->H_Parent()))Release();
        return id;
    }
};
struct Loan {
    CPhysicsShellHolder* object;
    CPHMovementControl* control;
    unsigned token;
    Fvector desired;
    bool jump;
    unsigned last;
    float minimum,maximum;
    bool blocked;
    Snapshot sync;
    Grip grip;
    bool (*sweep)(void*,unsigned,unsigned,const float*,float*)=nullptr;
    Fvector impulse{0,0,0};
    void* space=nullptr;
    GammaPlay::FitCapsule fit=nullptr;
    int stance=-1;
    int floorMaterial=-1;
    float exposure[4]{};
    int hazardMaterial=-1;
    float dose[4]{},exposureTime=0.f;
    void clearExposure(){
        hazardMaterial=-1;
        exposureTime=0.f;
        for(auto& value:dose)value=0.f;
        for(auto& rate:exposure)rate=0.f;
    }
    bool returning=false;
    bool directSpawn=false;
    // Only the original player reservation may accept a spawn correction.
    // Acquiring a body constructs a new loan without this flag, even if the
    // player is later parked outside the CFORM window.
    bool initialPlacement=false;
    unsigned waitingTicks=0;
    unsigned ladder=0;
    bool swimming=false;
    bool navigation=false;
    bool ballistic=false,grounded=false;
    float gravity=0.f,stepSeconds=0.f,airAcceleration=0.f;
    u32 vertex=u32(-1);
};
// Player damage is delivered by ActorCondition together with other auras.
// Walking NPCs have no ActorCondition. Integrate their rates on accepted
// physics steps and use normal xrGame hits for immunities and death events.
static void updateExposure(Loan& loan,GammaPlay::Controller& state,bool active){
    state.materialRadiation=0.f;
    if(!active||!_valid(state.stepSeconds)||state.stepSeconds<=0.f||state.stepSeconds>.25f){
        loan.clearExposure();
        return;
    }
    loan.hazardMaterial=-1;
    auto surface=[&](int index){
        if(index<0||unsigned(index)>=GMLib.CountMaterial())return;
        const auto* material=GMLib.GetMaterialByIdx(u16(index));
        if(material->Flags.test(SGameMtl::flInjurious)&&_valid(material->fInjuriousSpeed)&&
           material->fInjuriousSpeed>state.materialRadiation){
            loan.hazardMaterial=index;
            state.materialRadiation=material->fInjuriousSpeed;
        }
    };
    surface(loan.floorMaterial);
    for(unsigned i=0;i<state.contactCount&&i<GammaPlay::Controller::contactCapacity;++i)
        surface(state.contactMaterials[i]);
    for(int i=0;i<4;++i){
        const float rate=state.exposure[i];
        loan.exposure[i]=_valid(rate)&&rate>0.f?_min(rate,10.f):0.f;
    }
    if(!loan.object->ID())return;
    bool affected=false;
    for(int i=0;i<4;++i){
        const float rate=loan.exposure[i]+(i==0?state.materialRadiation:0.f);
        if(rate<=0.f){loan.dose[i]=0.f;continue;}
        affected=true;
        loan.dose[i]+=rate*state.stepSeconds;
    }
    if(!affected){loan.exposureTime=0.f;return;}
    loan.exposureTime+=state.stepSeconds;
    if(loan.exposureTime+1.e-6f<.1f)return;
    loan.exposureTime=0.f;
    static const ALife::EHitType types[]={ALife::eHitTypeRadiation,ALife::eHitTypeTelepatic,
        ALife::eHitTypeBurn,ALife::eHitTypeChemicalBurn};
    for(int i=0;i<4;++i){
        const float power=loan.dose[i];
        loan.dose[i]=0.f;
        if(power<=EPS||!_valid(power))continue;
        Fvector direction;direction.set(0,1,0);
        SHit hit(power,direction,nullptr,BI_NONE,Fvector().set(0,0,0),0.f,types[i],0.f,false);
        hit.GenHeader(GE_HIT,loan.object->ID());
        NET_Packet packet;
        hit.Write_Packet(packet);
        loan.object->u_EventSend(packet);
    }
}
static xr_map<unsigned,Loan> actors;
// The ID map has stable node addresses. Retire its reverse entry first.
static std::unordered_map<const CPHMovementControl*,Loan*> controls;
static Loan* managed(const CPHMovementControl* m){
    if(!GammaPlayActive||!m)return nullptr;
    auto it=controls.find(m);
    return it!=controls.end()&&!it->second->returning?it->second:nullptr;
}
static void removeLoan(decltype(actors)::iterator it){
    auto control=controls.find(it->second.control);
    if(control!=controls.end()&&control->second==&it->second)controls.erase(control);
    actors.erase(it);
}
static void storeLoan(unsigned id,const Loan& loan){
    Loan& target=actors[id];
    target=loan;
    controls[loan.control]=&target;
}
static void restore(Loan& loan){
    if(GammaPlayActive&&GammaPlayActive->stopping(GammaPlayActive->self)){
        if(loan.object->ID()==0){
            auto* ch=loan.control->PHCharacter();
            Msg("* GRE player: shutdown legacy_body=%u",unsigned(ch&&(ch->b_exist||ch->get_body())));
        }
        return;
    }
    auto* support=loan.object->character_physics_support();
    auto* living=smart_cast<CEntityAlive*>(loan.object);
    if(!support||support->get_movement()!=loan.control||!living||!living->g_Alive()||
       loan.object->getDestroy()||!loan.control->PHCharacter())return;
    // The active stance is already reflected in aabb. Recreate only on a
    // live handback. Despawn and ragdoll activation retire the token directly.
    loan.returning=true;
    loan.control->CreateCharacter();
    loan.control->SetApplyGravity(loan.control->GammaUsesGravity());
    loan.control->SetPosition(loan.sync.current.position);
    loan.control->SetVelocity(loan.sync.current.linear_vel);
    loan.control->CollisionEnable(TRUE);
    loan.control->EnableCharacter();
}
static bool inSpawnWindow(CLevel& level,const Fvector& point){
    const auto& h=*GammaPlayActive;
    if(!h.spawnSlots||!(h.spawnRadius>0))return false;
    Fvector focus;
    if(h.spawnEyeReady)focus.set(h.spawnEye[0],h.spawnEye[1],h.spawnEye[2]);
    else{
        auto* actor=level.Objects.net_Find(0);
        if(!actor||actor->getDestroy())return false;
        focus=actor->Position();
    }
    return point.distance_to_sqr(focus)<=h.spawnRadius*h.spawnRadius;
}
#include "GammaPlayNavigation.inl"
static void pollSpawn(CLevel& level){
    auto& h=*GammaPlayActive;
    h.pendingCount=0;
    float distances[GammaPlay::spawnCapacity];
    Fvector focus;focus.set(h.spawnEye[0],h.spawnEye[1],h.spawnEye[2]);
    auto* player=level.Objects.net_Find(0);
    if(!h.spawnEyeReady&&player)focus=player->Position();
    for(auto iter=actors.begin();iter!=actors.end();){
        auto it=iter++;
        auto& loan=it->second;
        if(loan.token)continue;
        const unsigned id=it->first;
        if(level.Objects.net_Find(u16(id))!=loan.object||loan.object->getDestroy()){removeLoan(it);continue;}
        // Direct player ownership lasts through missing CFORM windows. A
        // timeout must never create another controller behind GRE's back.
        if(!id&&loan.directSpawn)continue;
        if(loan.navigation){
            updateNavigation(loan);
            if(h.spawnRadius>0.f&&h.spawnSlots&&(h.spawnEyeReady||player))
                offer(h,distances,id,focus.distance_to_sqr(loan.sync.current.position));
            continue;
        }
        if(++loan.waitingTicks<=120){
            if(inSpawnWindow(level,loan.object->Position())){
                offer(h,distances,id,focus.distance_to_sqr(loan.object->Position()));
                continue;
            }
        }
        restore(loan);
        removeLoan(it);
    }
}
static void handBack(decltype(actors)::iterator it){
    if(GammaPlayActive&&!GammaPlayActive->stopping(GammaPlayActive->self)){
        auto& loan=it->second;
        if(!it->first&&loan.directSpawn){
            auto* living=smart_cast<CEntityAlive*>(loan.object);
            if(!living||!living->g_Alive()||living->getDestroy()){
                removeLoan(it);
                return;
            }
            // Preserve the stable sync item, pose, velocity and outstanding
            // relocation. No input, support or callbacks from the retired body.
            loan.grip.Release();
            loan.token=0;loan.ladder=0;loan.swimming=false;
            loan.space=nullptr;loan.fit=nullptr;loan.sweep=nullptr;
            loan.desired.set(0,0,0);loan.jump=false;
            loan.stance=-1;loan.floorMaterial=-1;
            loan.clearExposure();
            loan.grounded=loan.ballistic=false;
            loan.gravity=loan.stepSeconds=loan.airAcceleration=0.f;
            loan.sync.floor.set(0,1,0);
            loan.control->GammaPublishPose(loan.sync.current.position,loan.sync.current.linear_vel,false,0);
            return;
        }
        if(useNavigation(loan))return;
    }
    restore(it->second);
    removeLoan(it);
}
static void forget(CPhysicsShellHolder* object){
    auto it=actors.find(object->ID());
    if(it!=actors.end()&&it->second.object==object)removeLoan(it);
}
}
#include "GammaPlayLadders.inl"
#include "GammaPlayWater.inl"
namespace GammaMotion {
static bool transfer(unsigned id,GammaPlay::Ownership mode,GammaPlay::Controller* state){
    if(!g_pGameLevel||!state||id>=65535)return false;
    if(mode==GammaPlay::ReadRelocation){
        auto it=actors.find(id);
        if(it==actors.end()||!state->token||it->second.token!=state->token)return false;
        if(!id){
            probeLadder(it->second,state->ladder);
            state->water=sampleWater(it->second.sync.current.position);
        }
        // The controller polls once before movement. Impulses do not require
        // a position change, and are consumed exactly once for this token.
        GammaDynamics::pack(state->kick,it->second.impulse);
        it->second.impulse.set(0,0,0);
        auto& sync=it->second.sync;
        state->ignoreGravity=!it->second.control->GammaUsesGravity();
        state->ballistic=it->second.ballistic&&!sync.relocating;
        state->airAcceleration=it->second.airAcceleration;
        state->overrideVelocity=sync.setVelocity;
        if(sync.setVelocity)GammaDynamics::pack(state->velocity,sync.velocity);
        sync.setVelocity=false;
        if(!sync.relocating)return false;
        GammaDynamics::pack(state->position,sync.target);
        sync.relocating=false;
        return true;
    }
    auto* o=smart_cast<CPhysicsShellHolder*>(Level().Objects.net_Find(u16(id)));
    auto* support=o?o->character_physics_support():nullptr;
    auto* m=support?support->get_movement():nullptr;
    auto it=actors.find(id);
    if(it!=actors.end()&&(it->second.object!=o||it->second.control!=m)){
        removeLoan(it);return false;
    }
    if(mode==GammaPlay::PlayerPending){
        return !id&&it!=actors.end()&&it->second.directSpawn&&!it->second.token&&
               o&&!o->getDestroy()&&m&&m->PHCharacter()&&!m->PHCharacter()->b_exist&&!m->PHCharacter()->get_body();
    }
    const bool start=mode==GammaPlay::Inspect||mode==GammaPlay::Acquire;
    if(!start&&(!state->token||it==actors.end()||it->second.token!=state->token))return false;
    if(mode==GammaPlay::Cancel){handBack(it);return true;}
    auto* living=smart_cast<CEntityAlive*>(o);
    if(!living||!living->g_Alive()||!m||!m->CharacterExist()||o->H_Parent()||o->getDestroy())return false;
    const bool pending=start&&it!=actors.end()&&!it->second.token&&(it->second.directSpawn||it->second.navigation);
    if(start){
        auto* ch=m->PHCharacter();
        if(!ch||m->PHCapture())return false;
        if(pending){
            if(ch->get_body()||ch->b_exist)return false;
        }else if(it!=actors.end()||!ch->get_body()||ch->IsFreezed()||!GammaPhysicsCanDetach())return false;
    }
    if(mode==GammaPlay::Grip){
        if(id!=0||state->grabBone< -1||state->grabBone>=65535||state->grabTarget< -1||state->grabTarget>=65535||state->grabTarget==0)return false;
        auto& grip=it->second.grip;
        if(state->grabTarget<0)m->PHReleaseObject();
        else{
            auto* target=smart_cast<CPhysicsShellHolder*>(Level().Objects.net_Find(u16(state->grabTarget)));
            if(!target||grip.poll()>=0)return false;
            m->PHCaptureObject(target,u16(state->grabBone));
        }
        const int captured=grip.poll();
        state->grabBone=grip.bone;
        return captured==state->grabTarget;
    }
    state->grabTarget=start?-1:it->second.grip.poll();
    state->grabBone=start?-1:it->second.grip.bone;
    if(mode==GammaPlay::Gravity){
        m->SetApplyGravity(!state->ignoreGravity);
        return true;
    }
    if(mode==GammaPlay::RequestStance){
        if(id!=0||state->stance < -1||state->stance>2||!it->second.fit)return false;
        it->second.stance=state->stance;
        return true;
    }
    state->stance=int(m->BoxID());
    if(start)state->floorMaterial=-1;
    state->ignoreGravity=!m->GammaUsesGravity();
    if(mode==GammaPlay::Relocate){
        Fvector p;
        GammaDynamics::unpack(p,state->position);
        Fvector speed;GammaDynamics::unpack(speed,state->velocity);
        if(!_valid(p)||!_valid(speed)||speed.square_magnitude()>1.e5f||!Level().ObjectSpace.GetBoundingVolume().contains(p))return false;
        auto& loan=it->second;
        if(auto* monster=smart_cast<CCustomMonster*>(o)){
            monster->get_movement().detail().make_inactual();
            if(monster->animation_movement_controlled())monster->destroy_anim_mov_ctrl();
        }
        loan.ballistic=loan.grounded=false;loan.airAcceleration=0.f;
        loan.sync.relocating=false;
        loan.ladder=state->climbing=0;
        loan.swimming=false;state->water={};state->swimming=0;
        loan.desired.set(0,0,0);loan.jump=false;loan.last=Device.dwFrame;
        o->Position().set(p);
        loan.sync.publish(p,speed,true);
        loan.sync.floor.set(0,1,0);
        loan.floorMaterial=state->floorMaterial=-1;
        loan.clearExposure();
        state->materialRadiation=0.f;state->contactCount=0;
        m->GammaPublishPose(p,speed,false,0);
        return true;
    }
    Fvector center,size;
    m->Box().getcenter(center);
    m->Box().getsize(size);
    if(!_valid(center)||!_valid(size)||size.x<.01f||size.y<.01f||size.z<.01f)return false;
    GammaDynamics::pack(state->center,center);
    state->size[0]=size.x;state->size[1]=size.y;state->size[2]=size.z;
    if(start){
        GammaDynamics::pack(state->position,pending?it->second.sync.current.position:o->Position());
        GammaDynamics::pack(state->velocity,pending?it->second.sync.current.linear_vel:m->GetVelocity());
        state->mass=m->GetMass();
        state->minimum=READ_IF_EXISTS(pSettings,r_float,*o->cNameSect(),"ph_crash_speed_min",10.f);
        state->maximum=READ_IF_EXISTS(pSettings,r_float,*o->cNameSect(),"ph_crash_speed_max",30.f);
        state->damageScale=1.f;
        state->grounded=m->Environment()==CPHMovementControl::peOnGround;
        if(mode==GammaPlay::Inspect)return true;
        if(!++GammaDynamics::generation)++GammaDynamics::generation;
        state->token=GammaDynamics::generation;
        Loan loan={o,m,state->token,{},false,Device.dwFrame,state->minimum,state->maximum,false};
        loan.desired.set(0,0,0);
        loan.space=state->space;loan.fit=state->fit;
        loan.sweep=state->sweep;
        loan.sync.publish(o->Position(),m->GetVelocity(),true);
        // Keep the configuration object, but release its collision space,
        // restrictors, spatial registration and body before the first Jolt step.
        if(pending){
            loan.directSpawn=it->second.directSpawn;
            loan.impulse=it->second.impulse;
            loan.desired=it->second.desired;
            loan.jump=it->second.jump;
            loan.sync=it->second.sync;
            Msg("* GRE %s: acquired direct spawn id=%u legacy_body=0",id?"NPC":"player",id);
        }else m->PHCharacter()->Destroy();
        storeLoan(id,loan);
    }else{
        Fvector p,v;
        GammaDynamics::unpack(p,state->position);
        GammaDynamics::unpack(v,state->velocity);
        if(!_valid(p)||!_valid(v)||v.square_magnitude()>1.e5f||
           !Level().ObjectSpace.GetBoundingVolume().contains(p)||o->Position().distance_to_sqr(p)>64.f)return false;
        auto& loan=it->second;
        if(Device.dwFrame-loan.last>3)loan.desired.set(0,0,0);
        GammaDynamics::pack(state->desired,loan.desired);
        state->jump=loan.jump;loan.jump=false;
        state->minimum=loan.minimum;
        state->maximum=loan.maximum;
        state->hitPower=0;
        if(mode==GammaPlay::Commit&&!loan.blocked&&_valid(state->impact)&&state->impact>loan.minimum&&
           loan.maximum>loan.minimum&&state->damageScale>0&&state->damageScale<=1.f){
            Fvector normal;
            GammaDynamics::unpack(normal,state->normal);
            if(!_valid(normal)||normal.square_magnitude()<.5f)return false;
            normal.normalize_safe();
            const float severity=(state->impact-loan.minimum)/(loan.maximum-loan.minimum);
            state->hitPower=_min(1.f,severity*state->damageScale);
            NET_Packet packet;
            SHit hit;
            hit.GenHeader(GE_HIT,o->ID());
            hit.whoID=o->ID();hit.weaponID=o->ID();
            hit.dir=normal;hit.power=state->hitPower;hit.boneID=0;
            hit.p_in_bone_space.set(0,0,0);hit.impulse=0;
            hit.hit_type=ALife::eHitTypeStrike;
            hit.Write_Packet(packet);
            o->u_EventSend(packet);
        }
        // Use the material pair already bound to the gameplay entity.
        // Never index the material table with arbitrary scene metadata.
        if(!state->grounded||state->floorMaterial<0||unsigned(state->floorMaterial)>=GMLib.CountMaterial())
            state->floorMaterial=-1;
        loan.floorMaterial=state->floorMaterial;
        updateExposure(loan,*state,mode==GammaPlay::Commit&&!loan.sync.relocating);
        if(loan.floorMaterial>=0)m->PHCharacter()->GammaSetFloorMaterial(u16(loan.floorMaterial));
        loan.gravity=state->gravity;
        loan.stepSeconds=state->stepSeconds;
        loan.grounded=state->grounded!=0;
        if(loan.grounded){loan.ballistic=false;loan.airAcceleration=0.f;}
        loan.sync.publish(p,v,false);
        GammaDynamics::unpack(loan.sync.floor,state->floorNormal);
        if(!state->grounded||!_valid(loan.sync.floor)||loan.sync.floor.square_magnitude()<.5f)
            loan.sync.floor.set(0,1,0);
        const int previousEnvironment=int(m->Environment());
        m->GammaPublishPose(p,v,state->grounded!=0,state->impact);
        if(!id){
            loan.swimming=state->swimming!=0;
            auto rung=ladders.find(state->climbing);
            loan.ladder=rung!=ladders.end()?rung->first:0;
            if(loan.ladder){
                GammaDynamics::unpack(loan.sync.floor,rung->second.normal);
                m->SetEnvironment(1,previousEnvironment);
            }
        }
        o->Position().set(p);
        if(mode==GammaPlay::Return){handBack(it);return true;}
    }
    return true;
}
}
static bool GammaReserveCharacter(CEntityAlive* actor,CPHMovementControl* m){
    const unsigned id=actor->ID();
    if(!m||!m->PHCharacter()||m->PHCharacter()->b_exist||m->PHCharacter()->get_body()||
       GammaMotion::actors.count(id)||!_valid(actor->Position()))return false;
    const Fvector zero=Fvector().set(0,0,0);
    GammaMotion::Loan loan={actor,m,0,{},false,Device.dwFrame,10.f,30.f,false};
    loan.directSpawn=true;
    loan.initialPlacement=!id;
    loan.desired=zero;
    loan.sync.publish(actor->Position(),zero,true);
    GammaMotion::storeLoan(id,loan);
    m->GammaPublishPose(actor->Position(),zero,false,0);
    if(!id)Msg("* GRE player: reserved direct spawn id=0");
    return true;
}
bool GammaSpawnPlayer(CActor* actor,CPHMovementControl* m){
    return GammaPlayActive&&GammaPlayActive->spawnPlayerInJolt&&actor->ID()==0&&GammaReserveCharacter(actor,m);
}
bool GammaSpawnNPC(CEntityAlive* npc,CPHMovementControl* m){
    if(!GammaPlayActive||!g_pGameLevel||!npc->ID()||npc->ID()==u16(-1)||npc->getDestroy()||
       npc->H_Parent()||!npc->g_Alive()||!m||(!m->gammaWalker&&GammaPlayActive->spawnRadius<=0.f))return false;
    if((npc->cast_stalker()||GammaMotion::mobileMonster(npc))&&ai().get_level_graph()){
        if(!GammaReserveCharacter(npc,m))return false;
        auto* loan=GammaMotion::managed(m);
        if(!loan||!GammaMotion::useNavigation(*loan)){
            GammaMotion::forget(npc);return false;
        }
    }else{
        if(!GammaMotion::inSpawnWindow(Level(),npc->Position()))return false;
        unsigned reserved=0;
        for(const auto& item:GammaMotion::actors)
            if(item.first&&!item.second.token&&!item.second.navigation)++reserved;
        if(reserved>=GammaPlayActive->spawnSlots||!GammaReserveCharacter(npc,m))return false;
    }
    m->SetPhysicsRefObject(npc);
    return true;
}
bool GammaResumeCharacter(CPHMovementControl* m){
    if(!GammaPlayActive||!m||GammaPlayActive->stopping(GammaPlayActive->self))return false;
    auto* npc=smart_cast<CEntityAlive*>(m->ParentObject());
    if(!npc||npc->getDestroy()||npc->H_Parent()||!npc->g_Alive())return false;
    if(npc->ID())return GammaSpawnNPC(npc,m);
    auto* player=smart_cast<CActor*>(npc);
    if(!player||!GammaSpawnPlayer(player,m))return false;
    m->SetPhysicsRefObject(player);
    return true;
}
IPHCapture* GammaMotionGrip(CPHMovementControl* m){
    auto* loan=GammaMotion::managed(m);
    return loan&&loan->grip.poll()>=0?&loan->grip:nullptr;
}
bool GammaMotionGrab(CPHMovementControl* m,CPhysicsShellHolder* target,u16 hit){
    auto* loan=GammaMotion::managed(m);
    if(!loan)return false;
    if(loan->object->ID()==0)loan->grip.take(target,hit);
    return true;
}
bool GammaMotionHasFloor(const CPHMovementControl* m){
    const auto* loan=GammaMotion::managed(m);
    return loan&&loan->floorMaterial>=0;
}
bool GammaMotionHazardMaterial(const CPHMovementControl* m,u16& material){
    const auto* loan=GammaMotion::managed(m);
    if(!loan)return false;
    material=GAMEMTL_NONE_IDX;
    if(loan->token&&!loan->sync.relocating&&loan->hazardMaterial>=0&&unsigned(loan->hazardMaterial)<GMLib.CountMaterial())
        material=u16(loan->hazardMaterial);
    return true;
}
void GammaMotionExposure(const CPHMovementControl* m,float& rad,float& psy,float& fire,float& acid){
    const auto* loan=GammaMotion::managed(m);
    if(!loan||!loan->token||loan->object->ID()!=0||loan->sync.relocating)return;
    rad+=loan->exposure[0];psy+=loan->exposure[1];
    fire+=loan->exposure[2];acid+=loan->exposure[3];
}
void GammaMotionRetire(CPHMovementControl* m){
    auto* loan=GammaMotion::managed(m);
    if(loan)GammaMotion::forget(loan->object);
}
bool GammaMotionOwns(const CPHMovementControl* movement){return GammaMotion::managed(movement)!=nullptr;}
CPHSynchronize* GammaMotionSync(CPHMovementControl* m){
    auto* l=GammaMotion::managed(m);
    return l?&l->sync:nullptr;
}
bool GammaMotionFloor(CPHMovementControl* m,Fvector& normal){
    auto* l=GammaMotion::managed(m);if(!l)return false;
    normal=l->sync.floor;return true;
}
static bool GammaCanLeap(const GammaMotion::Loan& l){
    return l.token&&l.grounded&&!l.ballistic&&!l.sync.relocating&&l.control->GammaUsesGravity()&&
        l.gravity>.01f&&l.gravity<=200.f&&l.stepSeconds>0.f&&l.stepSeconds<=.25f;
}
// -1 leaves an unmanaged xrGame character alone. Managed AI without a Jolt
// capsule cannot launch or start an attack animation that requires a landing.
int GammaLeapState(CPHMovementControl* m){
    auto* l=GammaMotion::managed(m);
    if(!l)return -1;
    return l->ballistic?2:(GammaCanLeap(*l)?1:0);
}
float GammaLeapGravity(CPHMovementControl* m){
    auto* l=GammaMotion::managed(m);
    return l?l->gravity:physics_world()->Gravity();
}
bool GammaLeapAirControl(CPHMovementControl* m,float acceleration){
    auto* l=GammaMotion::managed(m);
    if(!l)return false;
    if(_valid(acceleration))l->airAcceleration=clampr(acceleration,0.f,100.f);
    return true;
}
bool GammaLeapVelocity(CPHMovementControl* m,const Fvector& velocity,bool aimed){
    auto* l=GammaMotion::managed(m);
    if(!l)return false;
    if(!GammaCanLeap(*l)||!_valid(velocity)||velocity.square_magnitude()>10000.f)return true;
    l->sync.velocity=velocity;
    // Semi-implicit integration applies gravity before the first sweep.
    // Only compensate a calculated trajectory, never an explicit velocity.
    if(aimed)l->sync.velocity.y+=.5f*l->gravity*l->stepSeconds;
    l->sync.setVelocity=true;
    l->ballistic=true;l->jump=false;
    return true;
}
bool GammaMotionVelocity(CPHMovementControl* m,const Fvector& velocity){
    auto* l=GammaMotion::managed(m);if(!l)return false;
    if(l->ballistic)return true;
    if(_valid(velocity)&&velocity.square_magnitude()<=1.e5f){
        if(!l->token){
            l->sync.publish(l->sync.current.position,velocity,true);
            m->GammaPublishPose(l->sync.current.position,velocity,false,0);
            return true;
        }
        l->sync.velocity=velocity;l->sync.setVelocity=true;
    }
    return true;
}
bool GammaMotionPosition(CPHMovementControl* m,const Fvector& p){
    auto* l=GammaMotion::managed(m);if(!l)return false;
    if(_valid(p)&&Level().ObjectSpace.GetBoundingVolume().contains(p)){
        if(!l->token){
            l->sync.publish(p,l->sync.current.linear_vel,true);
            m->GammaPublishPose(p,l->sync.current.linear_vel,false,0);
            return true;
        }
        l->sync.target=p;l->sync.relocating=true;
    }
    return true;
}
bool GammaMotionSteer(CPHMovementControl* m,const Fvector& velocity,Fvector& position){
    auto* l=GammaMotion::managed(m);if(!l)return false;
    if(_valid(velocity))l->desired=velocity;
    l->last=Device.dwFrame;
    if(l->navigation)GammaMotion::steer(*l,position,velocity);
    position=l->sync.current.position;
    return true;
}
bool GammaMotionSweep(CPHMovementControl* m,const Fvector& target,Fvector& result){
    auto* l=GammaMotion::managed(m);if(!l)return false;
    if(l->navigation){
        u32 next;
        if(!GammaMotion::navigate(*l,target,result,next))result=l->sync.current.position;
        return true;
    }
    float to[3],out[3];
    GammaDynamics::pack(to,target);
    if(l->sweep&&l->sweep(l->space,l->object->ID(),l->token,to,out))
        GammaDynamics::unpack(result,out);
    else result=l->sync.current.position;
    return true;
}
// Target is in GRE level space. The normal xrGame jump path uses the same
// trajectory and the same one-shot velocity transfer as monster attacks.
static int GammaMonsterLeap(lua_State* vm){
    const int id=luaL_checkint(vm,1);
    Fvector target;
    target.set(float(luaL_checknumber(vm,2)),float(luaL_checknumber(vm,3)),-float(luaL_checknumber(vm,4)));
    const float seconds=float(luaL_checknumber(vm,5));
    auto it=GammaMotion::actors.find(unsigned(id));
    bool ok=false;
    if(id>0&&id<65535&&it!=GammaMotion::actors.end()&&GammaCanLeap(it->second)&&
       g_pGameLevel&&Level().Objects.net_Find(u16(id))==it->second.object&&
       _valid(target)&&_valid(seconds)&&seconds>=.1f&&seconds<=3.f&&
       Level().ObjectSpace.GetBoundingVolume().contains(target)){
        auto& loan=it->second;
        auto* npc=smart_cast<CEntityAlive*>(loan.object);
        if(GammaMotion::mobileMonster(npc)&&npc->g_Alive()&&!npc->getDestroy()&&!npc->H_Parent()&&
           target.distance_to_sqr(loan.sync.current.position)<=900.f){
            loan.control->Jump(target,seconds);
            ok=loan.ballistic;
        }
    }
    lua_pushboolean(vm,ok);
    return 1;
}
static int GammaMonsterLeaping(lua_State* vm){
    const int id=luaL_checkint(vm,1);
    auto it=GammaMotion::actors.find(unsigned(id));
    lua_pushboolean(vm,id>0&&id<65535&&it!=GammaMotion::actors.end()&&it->second.ballistic);
    return 1;
}
// Root motion for an animation graph controlling a lightweight NPC. A step
// must stay inside the connected walkable surface and cannot teleport.
static int GammaNavigationStep(lua_State* vm){
    const int id=luaL_checkint(vm,1);
    Fvector delta;
    delta.set(float(luaL_checknumber(vm,2)),0.f,-float(luaL_checknumber(vm,3)));
    auto it=GammaMotion::actors.find(unsigned(id));
    bool ok=false;
    if(id>0&&id<65535&&it!=GammaMotion::actors.end()&&it->second.navigation&&
       _valid(delta)&&delta.square_magnitude()>EPS_S&&delta.square_magnitude()<=.75f*.75f&&
       g_pGameLevel&&Level().Objects.net_Find(u16(id))==it->second.object&&
       !it->second.object->getDestroy()&&!it->second.object->H_Parent()){
        auto& loan=it->second;
        Fvector target,velocity;
        target.add(loan.sync.current.position,delta);
        velocity.mul(delta,1.f/_max(Device.fTimeDelta,.001f));
        const float speed=velocity.magnitude();
        if(speed>10.f)velocity.mul(10.f/speed);
        ok=GammaMotion::steer(loan,target,velocity);
    }
    lua_pushboolean(vm,ok);
    return 1;
}
static int GammaPoltergeistForm(lua_State* vm){
    extern int GammaPoltergeistCommand(unsigned,int);
    const int id=luaL_checkint(vm,1);
    const int command=luaL_optint(vm,2,-1);
    lua_pushinteger(vm,GammaPoltergeistCommand(unsigned(id),command));
    return 1;
}
static int GammaPsyPhantoms(lua_State* vm){
    extern int GammaPsyDogCommand(unsigned,int,int);
    const int id=luaL_checkint(vm,1);
    const int command=luaL_checkint(vm,2);
    const int value=luaL_optint(vm,3,0);
    lua_pushinteger(vm,GammaPsyDogCommand(unsigned(id),command,value));
    return 1;
}
static int GammaCharacterBackend(lua_State* vm){
    const int id=luaL_checkint(vm,1);
    if(!g_pGameLevel||id<0||id>=65535)return 0;
    auto* o=smart_cast<CPhysicsShellHolder*>(Level().Objects.net_Find(u16(id)));
    auto* support=o?o->character_physics_support():nullptr;
    auto* m=support?support->get_movement():nullptr;
    auto* ch=m?m->PHCharacter():nullptr;
    if(!ch)return 0;
    const auto* loan=GammaMotion::managed(m);
    const bool active=loan!=nullptr;
    const bool body=ch->get_body()!=nullptr;
    if(body!=ch->b_exist||(active&&body))lua_pushliteral(vm,"conflict");
    else if(active&&loan->navigation)lua_pushliteral(vm,"navigation");
    else if(active&&!loan->token)lua_pushliteral(vm,"pending");
    else if(active)lua_pushliteral(vm,"jolt");
    else if(body)lua_pushliteral(vm,"ode");
    else return 0;
    if(lua_toboolean(vm,2)){
        lua_pushboolean(vm,loan&&loan->token&&loan->directSpawn);
        return 2;
    }
    return 1;
}
static int GammaCharacterGravity(lua_State* vm){
    const auto it=GammaMotion::actors.find(unsigned(luaL_checkint(vm,1)));
    if(it==GammaMotion::actors.end())return 0;
    auto* m=it->second.control;
    if(lua_gettop(vm)>1){
        luaL_checktype(vm,2,LUA_TBOOLEAN);
        m->SetApplyGravity(lua_toboolean(vm,2));
    }
    lua_pushboolean(vm,m->GammaUsesGravity());
    return 1;
}
static int GammaMaterialRadiation(lua_State* vm){
    const int index=luaL_checkint(vm,1);
    if(index<0||unsigned(index)>=GMLib.CountMaterial())return 0;
    const auto* material=GMLib.GetMaterialByIdx(u16(index));
    lua_pushnumber(vm,material->Flags.test(SGameMtl::flInjurious)?material->fInjuriousSpeed:0.f);
    return 1;
}
static int GammaFloorMaterial(lua_State* vm){
    const auto it=GammaMotion::actors.find(unsigned(luaL_checkint(vm,1)));
    if(it==GammaMotion::actors.end()||it->second.floorMaterial<0)return 0;
    const auto* ch=it->second.control->PHCharacter();
    if(!ch||int(ch->LastMaterialIDX())!=it->second.floorMaterial)return 0;
    lua_pushinteger(vm,ch->LastMaterialIDX());
    return 1;
}
static int GammaCharacterState(lua_State* vm){
    const int id=luaL_checkint(vm,1);
    auto it=GammaMotion::actors.find(unsigned(id));
    if(it==GammaMotion::actors.end())return 0;
    auto* m=it->second.control;
    auto* source=m->GetSyncItem();
    if(!source||source!=&it->second.sync)return 0;
    SPHNetState value{};source->get_State(value);
    Fvector normal;m->GroundNormal(normal);
    for(auto v:{value.position,value.linear_vel,value.previous_position,normal}){
        lua_pushnumber(vm,v.x);lua_pushnumber(vm,v.y);lua_pushnumber(vm,-v.z);
    }
    return 12;
}
bool GammaActorSwimming(CPHMovementControl* movement){
    const auto* loan=GammaMotion::managed(movement);
    return loan&&loan->token&&loan->swimming;
}
int GammaActorStance(CPHMovementControl* movement){
    const auto* loan=GammaMotion::managed(movement);
    return loan?loan->stance:-1;
}
// -1 delegates unmanaged movement to xrGame. A rejected shape must never
// fall through to the legacy substep solver or change the animation state.
int GammaMotionResize(CPHMovementControl* movement,unsigned id){
    const auto* loan=GammaMotion::managed(movement);
    if(!loan)return -1;
    if(id>3||!loan->fit)return 0;
    if(movement->BoxID()==id)return 1;
    const Fbox& box=movement->Boxes()[id];
    Fvector center,size;
    box.getcenter(center);box.getsize(size);
    if(!_valid(center)||!_valid(size)||size.x<=0||size.y<=0||size.z<=0)return 0;
    float c[3],dimensions[3]={size.x,size.y,size.z};
    GammaDynamics::pack(c,center);
    return loan->fit(loan->space,loan->object->ID(),loan->token,id,c,dimensions)?1:0;
}
// A managed character only receives the gameplay impulse through Jolt.
// Leave the original ODE branch intact for characters outside the GRE space.
bool GammaMotionImpulse(CPHMovementControl* movement,const Fvector& direction,float magnitude){
    if(!GammaPlayActive)return false;
    if(auto* current=GammaMotion::managed(movement)){
        auto& loan=*current;
        if(loan.navigation||!_valid(direction)||!_valid(magnitude))return true;
        Fvector sum;
        sum.mad(loan.impulse,direction,magnitude);
        if(_valid(sum)&&sum.square_magnitude()<=10000.f*10000.f)loan.impulse=sum;
        return true;
    }
    return false;
}
static int GammaCharacterImpulse(lua_State* vm){
    const int id=luaL_checkint(vm,1);
    Fvector impulse;
    impulse.set(float(luaL_checknumber(vm,2)),float(luaL_checknumber(vm,3)),-float(luaL_checknumber(vm,4)));
    auto it=GammaMotion::actors.find(unsigned(id));
    bool ok=id>=0&&id<65535&&it!=GammaMotion::actors.end()&&_valid(impulse);
    if(ok){
        auto& loan=it->second;
        Fvector sum;
        sum.add(loan.impulse,impulse);
        const float power=impulse.magnitude();
        ok=!loan.navigation&&power>EPS_S&&power<=10000.f&&sum.square_magnitude()<=10000.f*10000.f&&
            loan.control->CharacterExist()&&!loan.object->getDestroy();
        if(ok){
            impulse.mul(1.f/power);
            loan.control->ApplyImpulse(impulse,power);
        }
    }
    lua_pushboolean(vm,ok);
    return 1;
}
// Scripted ForceTransform must not wake the ODE proxy while GRE owns the
// character. Keep the requested orientation, test translation on the next
// Jolt tick, and leave the existing position intact if that test fails.
bool GammaMotionReposition(CPHMovementControl* m,const Fmatrix& transform){
    if(auto* current=GammaMotion::managed(m)){
        auto& loan=*current;
        if(!_valid(transform)||!Level().ObjectSpace.GetBoundingVolume().contains(transform.c))return true;
        auto& pose=loan.object->XFORM();
        pose.i=transform.i;pose.j=transform.j;pose.k=transform.k;
        if(loan.initialPlacement&&!loan.token){
            // A first-visit script may replace the graph vertex before the
            // first Jolt capsule exists. Centre streaming and the first
            // snapshot on that spawn, without a second teleport at acquire.
            const Fvector zero=Fvector().set(0,0,0);
            pose.c=transform.c;
            loan.sync.relocating=loan.sync.setVelocity=false;
            loan.sync.publish(pose.c,zero,true);
            loan.desired=loan.impulse=zero;
            loan.jump=false;
            m->GammaPublishPose(pose.c,zero,false,0);
            return true;
        }
        loan.sync.target=transform.c;loan.sync.relocating=true;loan.sync.setVelocity=false;
        return true;
    }
    return false;
}
bool GammaMotionRequest(CPHMovementControl* m,const Fvector& desired,float jump,float minimum,float maximum,bool blocked){
    if(auto* current=GammaMotion::managed(m)){
        auto& loan=*current;
        if(_valid(desired))loan.desired.set(desired);
        loan.jump|=loan.token&&jump>0;
        loan.minimum=minimum;loan.maximum=maximum;loan.blocked=blocked;
        loan.last=Device.dwFrame;
        if(loan.navigation&&_valid(desired)&&desired.square_magnitude()<1.e5f){
            Fvector next;next.mad(loan.sync.current.position,desired,_min(.1f,Device.fTimeDelta));
            GammaMotion::steer(loan,next,desired);
        }
        return true;
    }
    return false;
}
bool GammaUsesNavigation(CPhysicsShellHolder* object){
    auto it=GammaMotion::actors.find(object->ID());
    return it!=GammaMotion::actors.end()&&it->second.object==object&&it->second.navigation;
}
#include "GammaPlaySkeleton.inl"
bool GammaMotion::movableRig(CPhysicsShellHolder* object,u16 hit,int& bone){
    auto* pose=GammaSkeleton::find(object);
    if(!pose||pose->pieces.empty())return false;
    if(!pose->prop){
        auto* npc=smart_cast<CEntityAlive*>(object);
        if(!npc||npc->g_Alive())return false;
    }
    GammaPlay::RigGroups groups;
    const unsigned count=unsigned(pose->pieces.size());
    if(!groups.build(pose->pieces.data(),count,pose->joints.data(),unsigned(pose->joints.size()),
                     pose->fixed,pose->broken))return false;
    if(hit==u16(-1)){
        for(unsigned i=0;i<count;++i)if(!groups.anchored(i)){bone=-1;return true;}
        return false;
    }
    // Several visual bones may be welded to a single physical part.
    if(hit>=pose->skin.size())return false;
    const auto part=pose->skin[hit].part;
    if(part>=count||part>=pose->bones.size()||groups.anchored(part))return false;
    bone=int(pose->bones[part]);
    return true;
}
bool GammaActorGrabRig(CPHMovementControl* movement,CPhysicsShellHolder* target,u16 hit){
    auto* loan=GammaMotion::managed(movement);
    if(!loan||loan->object->ID()!=0)return false;
    if(loan->grip.poll()>=0){
        movement->PHReleaseObject();
        return true;
    }
    if(!target||!GammaSkeleton::find(target))return false;
    movement->PHCaptureObject(target,hit);
    return loan->grip.poll()>=0;
}
void GammaDetachMotion(CPhysicsShellHolder* o){GammaSkeleton::retire(o);GammaMotion::forget(o);}

namespace GammaDynamics {
static bool readDrive(CPhysicsJoint* joint,GammaPlay::Articulation& link,bool fixedFirst){
    const unsigned count=link.type==4?2:link.type;
    for(unsigned j=0;j<count;++j){
        float force,speed;
        joint->GetMaxForceAndVelocity(force,speed,j);
        if(!_valid(force)||!_valid(speed))return false;
        link.effort[j]=_max(0.f,force);
        const bool reverse=link.type==4?(j==1&&!fixedFirst):fixedFirst;
        link.speed[j]=reverse?-speed:speed;
    }
    return true;
}
static bool rig(unsigned id,GammaPlay::Ownership mode,GammaPlay::Rig* state){
    if(!g_pGameLevel||!state||id>=65535)return false;
    auto* o=smart_cast<CPhysicsShellHolder*>(Level().Objects.net_Find(u16(id)));
    if(auto* pose=GammaSkeleton::find(o))return GammaSkeleton::transfer(*pose,mode,*state);
    if(mode==GammaPlay::ConfigureBreak)return false;
    auto* shell=o?o->PPhysicsShell():nullptr;
    auto it=owned.find(id);
    if(it!=owned.end()&&(it->second.holder!=o||it->second.shell!=shell)){
        owned.erase(it);return false;
    }
    if(!shell||!shell->isActive())return false;
    const bool start=mode==GammaPlay::Inspect||mode==GammaPlay::Acquire;
    if(!start&&(it==owned.end()||it->second.token!=state->token))return false;
    if(mode==GammaPlay::Cancel){restore(it->second);owned.erase(it);return true;}
    if(o->getDestroy()||o->H_Parent()||!shell->isFullActive()||shell->PPhysicsShellAnimator())return false;
    auto* living=smart_cast<CEntityAlive*>(o);
    if(living&&living->g_Alive())return false;
    const unsigned n=shell->get_ElementsNumber(),k=shell->get_JointsNumber();
    if(n<2||n>32||!k||k>32||shell->isFractured())return false;
    if(start){
        if(it!=owned.end())return false;
        state->count=n;state->joints=k;
        for(unsigned i=0;i<n;++i){
            auto* el=shell->get_ElementByStoreOrder(u16(i));
            if(!el||!el->isActive())return false;
            auto& piece=state->parts[i];
            state->bones[i]=el->m_SelfID;
            state->fixed[i]=el->isFixed();
            Fmatrix pose,inv;
            el->GetGlobalTransformDynamic(&pose);
            if(!_valid(pose))return false;
            inv.invert(pose);
            if(!components(el,inv,piece))return false;
            piece.mass=el->getMass();
            if(!(piece.mass>0&&piece.mass<1.e6f))return false;
            pack(piece.axis,pose.i);pack(piece.axis+3,pose.j);pack(piece.axis+6,pose.k,-1);
            pack(piece.origin,pose.c);
            Fvector v;
            el->get_LinearVel(v);pack(piece.linear,v);
            el->get_AngularVel(v);pack(piece.angular,v,-1);
        }
        auto index=[&](CPhysicsElement* element){
            for(unsigned i=0;i<n;++i)if(shell->get_ElementByStoreOrder(u16(i))==element)return i;
            return n;
        };
        for(unsigned i=0;i<k;++i){
            auto* joint=shell->get_JointByStoreOrder(u16(i));
            if(!joint||!joint->bActive)return false;
            auto& link=state->links[i];
            if(auto* limits=joint->JointDestroyInfo()){
                auto* split=shell->SplitterHolder();
                if(!split||!split->GammaJoint(u16(i),false)||limits->Breaked())return false;
                const float factor=ph_console::phBreakCommonFactor;
                if(!(factor>0))return false;
                link.maxForce=_sqrt(limits->GammaForce2()/factor);
                link.maxTorque=_sqrt(limits->GammaTorque2()/factor);
                if(!(link.maxForce>0||link.maxTorque>0))return false;
            }
            link.a=index(joint->PFirst_element());
            link.b=index(joint->PSecond_element());
            if(link.a>=n||link.b>=n||link.a==link.b)return false;
            switch(joint->eType){
                case CPhysicsJoint::ball:link.type=0;break;
                case CPhysicsJoint::hinge:link.type=1;break;
                case CPhysicsJoint::full_control:link.type=3;break;
                case CPhysicsJoint::slider:link.type=4;break;
                default:return false;
            }
            const bool fixedFirst=state->fixed[link.a]!=0;
            if(!readDrive(joint,link,fixedFirst))return false;
            Fvector v;
            if(link.type==4){
                // ODE has no slider anchor. The two GRE frames coincide in
                // the current pose. ODE measures A-B unless A is fixed.
                joint->GetAxisDirDynamic(0,v);
                if(!_valid(v)||v.square_magnitude()<.5f)return false;
                pack(link.axis,v,fixedFirst?1.f:-1.f);
                for(unsigned d=0;d<3;++d)link.anchor[d]=state->parts[link.b].origin[d];
                const float travel=joint->GetAxisAngle(0);
                float low,high;
                joint->GetLimits(low,high,0);
                if(fixedFirst){const float prev=low;low=-high;high=-prev;}
                if(!_valid(travel)||low!=low||high!=high)return false;
                // Reversed bounds mean free travel. Clamp ODE's infinity
                // before handing finite distances to the scene solver.
                link.low[0]=low>high?1.f:_max(-1.e6f,_min(0.f,low-travel));
                link.high[0]=low>high?0.f:_min(1.e6f,_max(0.f,high-travel));
                // Channel 1 is the coaxial AMotor. GetLimits already swaps
                // fixed-first limits, while GetAxisAngle returns the raw angle.
                joint->GetLimits(low,high,1);
                const float angle=joint->GetAxisAngle(1)*(fixedFirst?1.f:-1.f);
                if(!_valid(angle)||low!=low||high!=high)return false;
                link.low[1]=low>high?-PI:_max(-PI,_min(0.f,-high-angle));
                link.high[1]=low>high?PI:_min(PI,_max(0.f,-low-angle));
                continue;
            }
            joint->GetAnchorDynamic(v);
            if(!_valid(v))return false;
            pack(link.anchor,v);
            for(unsigned j=0;j<link.type;++j){
                joint->GetAxisDirDynamic(j,v);
                if(!_valid(v))return false;
                pack(link.axis+3*j,v,-1);
                float lo,hi;
                joint->GetLimits(lo,hi,j);
                const float angle=joint->GetAxisAngle(j);
                if(!_valid(angle)||lo!=lo||hi!=hi)return false;
                link.low[j]=lo>hi?-PI:_max(-PI,_min(0.f,lo-angle));
                link.high[j]=lo>hi?PI:_min(PI,_max(0.f,hi-angle));
            }
        }
        if(mode==GammaPlay::Inspect)return true;
        if(!++generation)++generation;
        state->token=generation;
        owned[id]={o,shell,state->token};
        shell->Disable();shell->DisableCollision();
        return true;
    }
    if(n!=state->count||k!=state->joints||shell->isEnabled())return false;
    for(unsigned i=0;i<k;++i){
        auto& link=state->links[i];
        auto* joint=shell->get_JointByStoreOrder(u16(i));
        if(!joint||!joint->bActive||!readDrive(joint,link,state->fixed[link.a]!=0))return false;
    }
    Fmatrix poses[32];
    Fvector velocities[32],spins[32];
    for(unsigned i=0;i<n;++i){
        auto* el=shell->get_ElementByStoreOrder(u16(i));
        if(el->m_SelfID!=state->bones[i]||!!el->isFixed()!=!!state->fixed[i])return false;
        auto& d=state->parts[i];
        auto& pose=poses[i];
        pose.identity();
        unpack(pose.i,d.axis);unpack(pose.j,d.axis+3);unpack(pose.k,d.axis+6,-1);unpack(pose.c,d.origin);
        unpack(velocities[i],d.linear);unpack(spins[i],d.angular,-1);
        if(!_valid(pose)||!_valid(velocities[i])||!_valid(spins[i])||
           !Level().ObjectSpace.GetBoundingVolume().contains(pose.c))return false;
    }
    for(unsigned i=0;i<n;++i){
        if(state->fixed[i])continue;
        auto* el=shell->get_ElementByStoreOrder(u16(i));
        el->SetTransform(poses[i],mh_clear);
        el->set_LinearVel(velocities[i]);el->set_AngularVel(spins[i]);
    }
    Fmatrix result;
    shell->GetGlobalTransformDynamic(&result);
    o->XFORM().set(result);
    if(state->fracture){
        const unsigned index=state->fracture-1;
        if(index>=k||!shell->get_JointByStoreOrder(u16(index))->isBreakable())return false;
        auto* split=shell->SplitterHolder();
        if(!split||!split->GammaJoint(u16(index),true))return false;
        restore(it->second);owned.erase(it);
        return true;
    }
    if(mode==GammaPlay::Return){restore(it->second);owned.erase(it);}
    return true;
}
}
