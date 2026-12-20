// Direct rigid props. The X-Ray level owns the model, spatial queries and
// serializable state. Only the local GRE physics space integrates a prop.
namespace GammaProps {
using GammaDynamics::pack;
using GammaDynamics::unpack;
struct Prop final:CPHSynchronize {
    CPhysicsShellHolder* object=nullptr;
    IKinematics* visual=nullptr;
    GammaPlay::Dynamics data{};
    Fmatrix root,rootInverse;
    SPHNetState saved{};
    Fvector impulse{0,0,0},torque{0,0,0};
    unsigned hits=0,frame=0;

    void push(const Fvector& linear,const Fvector& moment){
        if(!hits||Device.dwFrame-frame>2){
            hits=0;impulse.set(0,0,0);torque.set(0,0,0);
        }
        Fvector sum,turn;
        sum.add(impulse,linear);turn.add(torque,moment);
        if(!_valid(sum)||!_valid(turn)||hits>=65535)return;
        impulse=sum;torque=turn;++hits;frame=Device.dwFrame;
    }
    void publish(bool reset){
        const auto& m=object->XFORM();
        GammaSkeleton::axes(data.axis,m);
        pack(data.origin,m.c);
        Fmatrix bone;bone.mul_43(m,root);
        Fvector center;unpack(center,data.massCenter);
        saved.previous_position=saved.position;
        saved.previous_quaternion=saved.quaternion;
        m.transform_tiny(saved.position,center);
        saved.quaternion.set(bone);
        if(reset){
            saved.previous_position=saved.position;
            saved.previous_quaternion=saved.quaternion;
        }
        saved.enabled=!data.sleeping;
        unpack(saved.linear_vel,data.linear);
        unpack(saved.angular_vel,data.angular,-1);
        saved.force.set(0,0,0);saved.torque.set(0,0,0);
    }
    void get_State(SPHNetState& out) override{out=saved;}
    void cv2obj_Xfrom(const Fquaternion& rotation,const Fvector& p,Fmatrix& out) override{
        Fmatrix basis;basis.rotation(rotation);basis.c.set(0,0,0);
        out.mul_43(basis,rootInverse);
        Fvector center;unpack(center,data.massCenter);out.transform_dir(center);
        out.c.sub(p,center);
    }
    void cv2bone_Xfrom(const Fquaternion& q,const Fvector& p,Fmatrix& out) override{
        Fmatrix model;cv2obj_Xfrom(q,p,model);
        out.mul_43(model,root);
    }
    void set_State(const SPHNetState& in) override{
        if(!_valid(in.position)||!_valid(in.quaternion)||!_valid(in.linear_vel)||!_valid(in.angular_vel))return;
        Fmatrix pose;cv2obj_Xfrom(in.quaternion,in.position,pose);
        if(!_valid(pose)||!Level().ObjectSpace.GetBoundingVolume().contains(pose.c))return;
        object->XFORM().set(pose);
        data.token=0;hits=0;
        pack(data.linear,in.linear_vel);pack(data.angular,in.angular_vel,-1);
        data.sleeping=!in.enabled;
        publish(true);
    }
    void deliver(GammaPlay::Dynamics& out){
        if(Device.dwFrame-frame<=2&&hits){
            pack(out.impulse,impulse);pack(out.torque,torque,-1);out.hits=hits;
        }
        hits=0;
    }
};
static xr_map<unsigned,Prop> props;
static Prop* find(CPhysicsShellHolder* object){
    if(!object||props.empty())return nullptr;
    auto it=props.find(object->ID());
    return it!=props.end()&&it->second.object==object?&it->second:nullptr;
}
static void forget(CPhysicsShellHolder* object){
    if(find(object))props.erase(object->ID());
}
static bool eligible(CInifile* ini){
    if(!ini)return true;
    return !ini->section_exist("animated_object")&&!ini->section_exist("collide_parts")&&
        !ini->section_exist("collide")&&
        !(ini->section_exist("physics_common")&&ini->line_exist("physics_common","fixed_bones"));
}
static bool describe(IKinematics& visual,bool box,float mass,GammaPlay::Dynamics& d,Fmatrix& root){
    root.identity();
    if(box){
        Fvector center,size;
        visual.GetBox().get_CD(center,size);
        size.mul(2.f);
        if(!_valid(center)||!_valid(size)||size.x<.001f||size.y<.001f||size.z<.001f)return false;
        auto& p=d.shapes[0];
        p.kind=GammaPlay::Cuboid;GammaSkeleton::axes(p.axis,root);
        pack(p.origin,center);pack(d.massCenter,center);
        p.size[0]=size.x;p.size[1]=size.y;p.size[2]=size.z;
        d.mass=mass;d.shapeCount=1;
    }else{
        // Only rigid trees qualify. Keep jointed and destructible models on
        // their own paths, including a break flag on a non-colliding child.
        auto first=visual.LL_GetBoneRoot();
        if(first>=visual.LL_BoneCount())return false;
        root=visual.LL_GetTransform(first);
        if(!_valid(root))return false;
        for(u16 i=0;i<visual.LL_BoneCount();++i){
            auto& bone=visual.GetBoneData(i);
            const auto& joint=bone.get_IK_data();
            if(joint.ik_flags.test(SJointIKData::flBreakable)||(i!=first&&joint.type!=jtRigid))return false;
            const auto& s=bone.get_shape();
            if(!visual.LL_GetBoneVisible(i)||s.type==SBoneShape::stNone||s.flags.test(SBoneShape::sfNoPhysics))continue;
            if(!GammaSkeleton::shape(bone,visual.LL_GetTransform(i),d))return false;
        }
    }
    if(!d.shapeCount||!(d.mass>.001f&&d.mass<1.e6f))return false;
    Fbox bounds;bounds.invalidate();
    for(unsigned i=0;i<d.shapeCount;++i){
        auto& p=d.shapes[i];
        Fvector c,h;unpack(c,p.origin);
        for(unsigned j=0;j<3;++j)h[j]=.5f*(_abs(p.axis[j])*p.size[0]+_abs(p.axis[j+3])*p.size[1]+_abs(p.axis[j+6])*p.size[2]);
        Fvector end;bounds.modify(end.sub(c,h));bounds.modify(end.add(c,h));
    }
    Fvector c,h;bounds.get_CD(c,h);h.mul(2.f);
    if(!_valid(h)||h.square_magnitude()>400.f||c.square_magnitude()>400.f)return false;
    pack(d.center,c);d.size[0]=h.x;d.size[1]=h.y;d.size[2]=h.z;
    d.nativeProp=1;
    return true;
}
static bool transfer(Prop& p,GammaPlay::Ownership action,GammaPlay::Dynamics& state){
    auto& d=p.data;
    if(action==GammaPlay::Cancel){
        if(!d.token||state.token!=d.token)return false;
        d.token=0;return true;
    }
    if(p.object->H_Parent()||p.object->getDestroy()||!p.object->Visual()||
       p.object->Visual()->dcast_PKinematics()!=p.visual)return false;
    if(action==GammaPlay::Inspect||action==GammaPlay::Acquire){
        if(d.token)return false;
        p.publish(false);
        if(action==GammaPlay::Acquire){
            if(!++GammaDynamics::generation)++GammaDynamics::generation;
            d.token=GammaDynamics::generation;
        }
        state=d;
        if(d.token)p.deliver(state);
        return true;
    }
    if(!d.token||state.token!=d.token||(action!=GammaPlay::Commit&&action!=GammaPlay::Return))return false;
    Fmatrix pose;GammaSkeleton::matrix(state,pose);
    Fvector v,w;unpack(v,state.linear);unpack(w,state.angular,-1);
    if(!_valid(pose)||!_valid(v)||!_valid(w)||!Level().ObjectSpace.GetBoundingVolume().contains(pose.c))return false;
    p.object->XFORM().set(pose);
    pack(d.linear,v);pack(d.angular,w,-1);d.sleeping=state.sleeping;
    p.publish(false);
    state.nativeProp=1;
    if(action==GammaPlay::Return)d.token=0;
    else p.deliver(state);
    return true;
}
static bool body(Prop& p,GammaPlay::Body& out,float x,float y,float z){
    if(p.data.token)return false;
    Fvector change;change.set(x,y,z);
    if(!_valid(change)||change.square_magnitude()>1.e8f)return false;
    if(change.square_magnitude()>EPS_S*EPS_S){
        for(unsigned i=0;i<3;++i)p.data.linear[i]+=change[i]/p.data.mass;
        p.data.sleeping=0;
        p.publish(false);
    }
    out.mass=p.data.mass;
    out.vx=p.data.linear[0];out.vy=p.data.linear[1];out.vz=p.data.linear[2];
    return true;
}
}
bool GammaSpawnProp(CPhysicsShellHolder* object,CInifile* config,bool box,float mass,bool awake){
    if(!GammaPlayActive||!GammaPlayActive->spawnPropsInJolt||!object||object->H_Parent()||
       object->PPhysicsShell()||!object->Visual()||!GammaProps::eligible(config))return false;
    auto* k=object->Visual()->dcast_PKinematics();
    if(!k||smart_cast<IKinematicsAnimated*>(object->Visual())||!GammaProps::eligible(k->LL_UserData()))return false;
    k->CalculateBones_Invalidate();k->CalculateBones(TRUE);
    GammaPlay::Dynamics d{};Fmatrix root;
    if(!GammaProps::describe(*k,box,mass,d,root))return false;
    auto& p=GammaProps::props[object->ID()];
    p.object=object;p.visual=k;p.root=root;p.rootInverse.invert(root);
    p.data=d;p.data.sleeping=!awake;p.hits=0;
    p.saved.position.set(0,0,0);p.saved.quaternion.identity();
    p.publish(true);
    Msg("* GRE prop: direct id=%u mass=%.3f shapes=%u legacy_shell=0",unsigned(object->ID()),d.mass,d.shapeCount);
    return true;
}
CPHSynchronize* GammaPropSync(CPhysicsShellHolder* object){return GammaProps::find(object);}
void GammaPropHit(CPhysicsShellHolder* object,const SHit& hit){
    if(GammaRagdollHit(object,hit))return;
    auto* p=GammaProps::find(object);
    if(!p||!hit.is_valide()||!_valid(hit.direction())||!_valid(hit.phys_impulse())||
       hit.phys_impulse()<=0||!_valid(hit.bone_space_position()))return;
    Fvector force,arm,torque;
    force.mul(hit.direction(),hit.phys_impulse());arm.set(0,0,0);
    if(hit.bone()!=BI_NONE&&hit.bone()<p->visual->LL_BoneCount()){
        p->visual->LL_GetTransform(hit.bone()).transform_tiny(arm,hit.bone_space_position());
        object->XFORM().transform_tiny(arm);arm.sub(p->saved.position);
    }
    torque.crossproduct(arm,force);
    if(!_valid(force)||!_valid(torque)||arm.square_magnitude()>400.f)return;
    p->push(force,torque);
}

namespace GammaDynamics {namespace Direct {
bool present(CPhysicsShellHolder* o){return GammaProps::find(o)!=nullptr;}
bool transfer(CPhysicsShellHolder* o,GammaPlay::Ownership mode,GammaPlay::Dynamics& state){
    auto* prop=GammaProps::find(o);
    return prop&&GammaProps::transfer(*prop,mode,state);
}
void retire(CPhysicsShellHolder* o){GammaProps::forget(o);}
}}

float GammaPropMass(CPhysicsShellHolder* o){
    auto* p=GammaProps::find(o);
    if(p)return p->data.mass;
    auto* a=GammaSkeleton::find(o);
    float sum=0;
    if(a&&a->prop)for(const auto& part:a->pieces)sum+=part.mass;
    return sum;
}
bool GammaPropVelocity(CPhysicsShellHolder* o,Fvector& velocity,bool write){
    auto* p=GammaProps::find(o);
    if(!p){
        auto* a=GammaSkeleton::find(o);
        if(!a||!a->prop||a->sync.empty())return false;
        if(!write){velocity=a->sync.front().state.linear_vel;return true;}
        if(!_valid(velocity))return false;
        for(unsigned i=0;i<a->pieces.size();++i){
            if(a->fixed&(1u<<i))continue;
            auto& d=a->pieces[i];
            if(a->token){
                if(Device.dwFrame-a->hitFrame>2)a->hitMask=0;
                const auto bit=1u<<i;
                auto& change=a->hits[i];
                if(!(a->hitMask&bit))change={};
                Fvector current,delta;GammaDynamics::unpack(current,d.linear);
                delta.sub(velocity,current).mul(d.mass);
                if(!_valid(delta))continue;
                GammaDynamics::pack(change.impulse,delta);
                a->hitMask|=bit;a->hitFrame=Device.dwFrame;
            }else{
                GammaDynamics::pack(d.linear,velocity);
                d.sleeping=0;
            }
            a->sync[i].state.linear_vel=velocity;
        }
        return true;
    }
    if(!write){velocity=p->saved.linear_vel;return true;}
    if(!_valid(velocity))return false;
    if(p->data.token){
        // PHSetLinearVell is an absolute velocity request. Include impulses
        // already queued for this step in the desired momentum change.
        Fvector change,zero;
        if(p->hits&&Device.dwFrame-p->frame<=2)p->impulse.set(0,0,0);
        Fvector previous;GammaDynamics::unpack(previous,p->data.linear);
        change.sub(velocity,previous).mul(p->data.mass);
        p->push(change,zero.set(0,0,0));
    }else{
        GammaDynamics::pack(p->data.linear,velocity);
        p->data.sleeping=0;
    }
    p->saved.linear_vel=velocity;
    return true;
}
