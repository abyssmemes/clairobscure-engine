// Construct Jolt parts directly from the model's OGF bone descriptions.
// Only live xrGame objects own poses. Releasing the collision window drops
// the solver token and preserves the last pose without waking an ODE shell.
namespace GammaSkeleton {
using GammaDynamics::pack;
using GammaDynamics::unpack;
struct LinkPose {
    unsigned part;
    Fmatrix local;
};
struct Pose;
struct PartSync final:CPHSynchronize {
    Pose* pose=nullptr;
    unsigned index=0;
    SPHNetState state{};
    void record(bool reset);
    void publish_pose();
    void get_State(SPHNetState& out) override{out=state;}
    void set_State(const SPHNetState& in) override;
    void cv2bone_Xfrom(const Fquaternion& q,const Fvector& pos,Fmatrix& out) override;
    void cv2obj_Xfrom(const Fquaternion& q,const Fvector& pos,Fmatrix& out) override;
};
struct Pose {
    bool prop=false;
    unsigned fixed=0,broken=0;
    xr_vector<GammaPlay::RigFrame> rest;
    xr_vector<PartSync> sync;
    CPhysicsShellHolder* owner=nullptr;
    IKinematics* visual=nullptr;
    unsigned token=0;
    Fmatrix rootInverse;
    xr_vector<LinkPose> skin;
    xr_vector<GammaPlay::Dynamics> pieces;
    xr_vector<unsigned> bones;
    xr_vector<GammaPlay::Articulation> joints;
    unsigned hitMask=0,hitFrame=0;
    GammaPlay::RigImpact hits[32]{};
};
static xr_map<unsigned,Pose> poses;
static Pose* find(CPhysicsShellHolder* object){
    if(!object)return nullptr;
    auto it=poses.find(object->ID());
    if(it==poses.end()||it->second.owner!=object||!object->Visual()||
       object->Visual()->dcast_PKinematics()!=it->second.visual)return nullptr;
    return &it->second;
}
static void retire(CPhysicsShellHolder* object){
    auto it=poses.find(object->ID());
    if(it==poses.end()||it->second.owner!=object)return;
    if(auto* p=find(object)){
        for(u16 i=0;i<p->visual->LL_BoneCount();++i){
            auto& b=p->visual->LL_GetBoneInstance(i);
            if(b.callback_type()==bctCustom&&b.callback_overwrite()&&!b.callback())b.reset_callback();
        }
    }
    poses.erase(it);
}
static void axes(float* dst,const Fmatrix& m){
    pack(dst,m.i);pack(dst+3,m.j);pack(dst+6,m.k,-1);
}
template<class T> static void matrix(const T& part,Fmatrix& m){
    m.identity();
    unpack(m.i,part.axis);unpack(m.j,part.axis+3);unpack(m.k,part.axis+6,-1);
    unpack(m.c,part.origin);
}
static bool shape(const IBoneData& bone,const Fmatrix& offset,GammaPlay::Dynamics& part){
    if(part.shapeCount>=32)return false;
    auto& prim=part.shapes[part.shapeCount++];
    const auto& s=bone.get_shape();
    Fmatrix form,relative;
    form.identity();
    Fvector size;
    switch(s.type){
        case SBoneShape::stBox:
            prim.kind=GammaPlay::Cuboid;
            s.box.xform_get(form);
            size.mul(s.box.m_halfsize,2.f);
            break;
        case SBoneShape::stSphere:
            prim.kind=GammaPlay::Ball;
            form.c=s.sphere.P;
            size.set(1,1,1).mul(2.f*s.sphere.R);
            break;
        case SBoneShape::stCylinder:{
            prim.kind=GammaPlay::Cylinder;
            const auto& c=s.cylinder;
            if(c.m_direction.square_magnitude()<.001f)return false;
            form.c=c.m_center;
            form.j.normalize(c.m_direction);
            Fvector up;up.set(0,1,0);
            if(_abs(form.j.y)>.95f)up.set(0,0,1);
            form.i.crossproduct(form.j,up).normalize_safe();
            form.k.crossproduct(form.i,form.j);
            size.set(2.f*c.m_radius,c.m_height,2.f*c.m_radius);
            break;
        }
        default:return false;
    }
    relative.mul_43(offset,form);
    if(!_valid(relative)||!_valid(size)||size.x<.001f||size.y<.001f||size.z<.001f||
       size.square_magnitude()>400.f||relative.c.square_magnitude()>400.f)return false;
    axes(prim.axis,relative);pack(prim.origin,relative.c);
    prim.size[0]=size.x;prim.size[1]=size.y;prim.size[2]=size.z;
    const float mass=bone.get_mass();
    if(!_valid(mass)||mass<0.f||mass>1.e5f)return false;
    if(mass>0.f){
        Fvector local,center;
        offset.transform_tiny(local,bone.get_center_of_mass());
        if(!_valid(local)||local.square_magnitude()>400.f)return false;
        unpack(center,part.massCenter);
        center.mul(part.mass).mad(local,mass);
        part.mass+=mass;
        center.div(part.mass);
        pack(part.massCenter,center);
    }
    return true;
}
static bool limits(const IBoneData& bone,const Fmatrix& world,IKinematics& visual,GammaPlay::Articulation& a,bool prop=false){
    const auto& ik=bone.get_IK_data();
    if((!prop&&ik.ik_flags.test(SJointIKData::flBreakable))||ik.type!=jtJoint)return false;
    Fmatrix inverse,local,delta;
    inverse.invert(visual.LL_GetTransform(bone.GetParentID()));
    local.mul_43(inverse,visual.LL_GetTransform(bone.GetSelfID()));
    inverse.invert(bone.get_bind_transform());
    delta.mul_43(inverse,local);
    Fvector angles;delta.getXYZ(angles);
    if(!_valid(angles))return false;
    pack(a.anchor,world.c);
    a.type=3;
    // Rotation axes are axial vectors. Mirroring Z reverses X and Y.
    axes(a.axis,world);
    const float angle[]={angles.x,angles.y,angles.z};
    for(u8 j=0;j<3;++j){
        float low=bone.lo_limit(j),high=bone.hi_limit(j);
        if(!_valid(low)||!_valid(high))return false;
        if(low>high||high-low>=2.f*PI-.001f){a.low[j]=-PI;a.high[j]=PI;continue;}
        low-=angle[j];high-=angle[j];
        if(j!=2){float old=low;low=-high;high=-old;}
        a.low[j]=_max(-PI,_min(0.f,low));
        a.high[j]=_min(PI,_max(0.f,high));
    }
    return true;
}
static bool strength(const IBoneData& bone,GammaPlay::Articulation& a){
    const auto& ik=bone.get_IK_data();
    if(!ik.ik_flags.test(SJointIKData::flBreakable))return true;
    a.maxForce=ik.break_force;a.maxTorque=ik.break_torque;
    return _valid(a.maxForce)&&_valid(a.maxTorque)&&a.maxForce>=0&&a.maxTorque>=0&&
        (a.maxForce>0||a.maxTorque>0);
}
static bool propJoint(const IBoneData& bone,const Fmatrix& world,IKinematics& visual,GammaPlay::Articulation& a){
    const auto& ik=bone.get_IK_data();
    pack(a.anchor,world.c);
    if(!strength(bone,a))return false;
    if(ik.type==jtRigid){
        // Keep a breakable weld as two solid parts locked in all six axes.
        a.type=3;axes(a.axis,world);return true;
    }
    if(ik.type==jtCloth){a.type=0;return a.maxForce>0||!a.maxTorque;}
    if(ik.type==jtSlider){
        // Both channels use +K. Unlike the angular Z frame above, the
        // guide uses the polar (mirrored) axis, so reverse the twist.
        const float lo=bone.lo_limit(1),hi=bone.hi_limit(1);
        if(!_valid(lo)||!_valid(hi))return false;
        Fmatrix inv,local,delta;
        inv.invert(visual.LL_GetTransform(bone.GetParentID()));
        local.mul_43(inv,visual.LL_GetTransform(bone.GetSelfID()));
        inv.invert(bone.get_bind_transform());
        delta.mul_43(inv,local);
        Fvector angle;delta.getXYZ(angle);
        if(!_valid(angle)||!_valid(delta.c))return false;
        if(lo>hi||hi-lo>=2.f*PI-.001f){a.low[1]=-PI;a.high[1]=PI;}
        else if(!fsimilar(lo,hi)){
            a.low[1]=_max(-PI,_min(0.f,angle.z-hi));
            a.high[1]=_min(PI,_max(0.f,angle.z-lo));
        }
        a.type=4;
        pack(a.axis,world.k);
        a.low[0]=ik.limits[0].limit.x-delta.c.z;
        a.high[0]=ik.limits[0].limit.y-delta.c.z;
        return _valid(a.low[0])&&_valid(a.high[0]);
    }
    if(!limits(bone,world,visual,a,true))return false;
    unsigned movable=0,axis=0;
    for(unsigned i=0;i<3;++i){
        if(!fsimilar(bone.lo_limit(i),bone.hi_limit(i))){++movable;axis=i;}
    }
    if(movable==1){
        a.type=1;
        pack(a.axis,axis==0?world.i:axis==1?world.j:world.k);
        a.low[0]=a.low[axis];a.high[0]=a.high[axis];
        for(unsigned i=1;i<3;++i)a.low[i]=a.high[i]=0;
    }
    if(ik.friction>0.f&&_valid(ik.friction))
        for(unsigned i=0;i<a.type;++i)a.effort[i]=ik.friction;
    return true;
}
// Interpolated OGF rotations accumulate a little scale and shear down a
// bone chain. Jolt, joint frames and saved rest transforms need the same
// rigid basis. Reject corrupt or mirrored data before removing that drift.
static bool rigidBoneFrame(Fmatrix& m){
    if(!_valid(m)||_abs(m.i.square_magnitude()-1.f)>.1f||
       _abs(m.j.square_magnitude()-1.f)>.1f||_abs(m.k.square_magnitude()-1.f)>.1f||
       _abs(m.i.dotproduct(m.j))>.1f||_abs(m.i.dotproduct(m.k))>.1f||
       _abs(m.j.dotproduct(m.k))>.1f)return false;
    Fvector z;
    z.crossproduct(m.i,m.j);
    if(z.dotproduct(m.k)<=0.f)return false;
    m.i.normalize_safe();
    m.k.normalize_safe(z);
    m.j.crossproduct(m.k,m.i);
    return true;
}
static bool collect(Pose& pose,u16 id,unsigned parent,const Fvector& velocity,
                    const GammaPlay::RigFrame* offsets=nullptr){
    auto& visual=*pose.visual;
    if(id>=pose.skin.size())return false;
    const auto& bone=visual.GetBoneData(id);
    const auto& s=bone.get_shape();
    const bool breakable=pose.prop&&bone.get_IK_data().ik_flags.test(SJointIKData::flBreakable);
    const auto& local=visual.LL_GetTransform(id);
    if(!_valid(local))return false;
    unsigned index=parent;
    const bool solid=visual.LL_GetBoneVisible(id)&&s.type!=SBoneShape::stNone&&!s.flags.test(SBoneShape::sfNoPhysics);
    if(breakable&&(parent==GammaPlay::worldAnchor||!solid))return false;
    // OGF may attach every collider to rigid children of a shapeless
    // pivot. The completed part must still have positive mass and shapes.
    if((parent==GammaPlay::worldAnchor&&(solid||pose.prop))||
       (parent!=GammaPlay::worldAnchor&&solid&&(breakable||bone.get_IK_data().type!=jtRigid))){
        if(pose.pieces.size()>=32)return false;
        index=unsigned(pose.pieces.size());
        Fmatrix global;global.mul_43(pose.owner->XFORM(),local);
        if(!_valid(global)||(!pose.prop&&!rigidBoneFrame(global)))return false;
        pose.pieces.emplace_back(GammaPlay::Dynamics{});
        pose.bones.push_back(id);
        auto& part=pose.pieces.back();
        pack(part.origin,global.c);axes(part.axis,global);pack(part.linear,velocity);
        if(parent!=unsigned(-1)){
            pose.joints.emplace_back(GammaPlay::Articulation{});
            auto& joint=pose.joints.back();
            joint.a=parent;joint.b=index;
            if(pose.prop){
                if(!propJoint(bone,global,visual,joint))return false;
            }else if(!limits(bone,global,visual,joint))return false;
        }
    }
    if(index==unsigned(-1))return false;
    auto& skin=pose.skin[id];
    skin.part=index;
    if(offsets)matrix(offsets[id],skin.local);
    else{
        Fmatrix inv;inv.invert(visual.LL_GetTransform(u16(pose.bones[index])));
        skin.local.mul_43(inv,local);
        if(!pose.prop&&!rigidBoneFrame(skin.local))return false;
    }
    if(solid&&!shape(bone,skin.local,pose.pieces[index]))return false;
    for(u16 c=0;c<bone.GetNumChildren();++c)
        if(!collect(pose,bone.GetChild(c).GetSelfID(),index,velocity,offsets))return false;
    return true;
}
static void impact(Pose& pose,const SHit& hit){
    if(!hit.is_valide()||!_valid(hit.phys_impulse())||hit.phys_impulse()<=0||
       !_valid(hit.direction())||!_valid(hit.bone_space_position()))return;
    unsigned part=0;
    Fvector point;point.set(0,0,0);
    // Non-physical children (e.g. fingers) deliver the hit to the physical
    // ancestor. Untargeted impulses act at the root centre of mass.
    if(hit.bone()!=BI_NONE&&hit.bone()<pose.skin.size()){
        const auto& bind=pose.skin[hit.bone()];
        if(bind.part<pose.pieces.size()){
            part=bind.part;
            Fvector centre;
            unpack(centre,pose.pieces[part].massCenter);
            bind.local.transform_tiny(point,hit.bone_space_position());
            point.sub(centre);
        }
    }
    Fmatrix world;
    world.mul_43(pose.owner->XFORM(),pose.visual->LL_GetTransform(u16(pose.bones[part])));
    world.transform_dir(point);
    if(!_valid(point)||point.square_magnitude()>400.f)return;
    Fvector impulse,moment;
    impulse.mul(hit.direction(),hit.phys_impulse());
    moment.crossproduct(point,impulse);
    if(!_valid(impulse)||!_valid(moment)||(pose.fixed&(1u<<part)))return;
    if(Device.dwFrame-pose.hitFrame>2)pose.hitMask=0;
    const unsigned bit=1u<<part;
    auto& out=pose.hits[part];
    if(pose.hitMask&bit){
        Fvector previous;
        unpack(previous,out.impulse);impulse.add(previous);
        unpack(previous,out.torque,-1);moment.add(previous);
    }else out.hits=0;
    if(!_valid(impulse)||!_valid(moment)||out.hits>=65535)return;
    pack(out.impulse,impulse);pack(out.torque,moment,-1);
    ++out.hits;
    pose.hitFrame=Device.dwFrame;
    pose.hitMask|=bit;
}
static void deliver(Pose& pose,GammaPlay::Rig& rig){
    rig.hitMask=Device.dwFrame-pose.hitFrame<=2?pose.hitMask:0;
    if(rig.hitMask){
        for(unsigned i=0;i<rig.count;++i)if(rig.hitMask&(1u<<i))rig.impacts[i]=pose.hits[i];
    }
    pose.hitMask=0;
}
static bool build_character(Pose& candidate,CEntityAlive* npc,const Fvector& velocity,
                            const GammaPlay::RigFrame* offsets=nullptr){
    auto* k=npc->Visual()->dcast_PKinematics();
    if(!k||npc->animation_movement_controlled())return false;
    // Humanoids have a separate animation root. Ground mutants are authored
    // with a physical root of their own and need not use a humanoid bone name.
    if(!npc->cast_stalker()&&!GammaMotion::groundMonster(npc))return false;
    const u16 root=npc->cast_stalker()?k->LL_BoneID("bip01_pelvis"):k->LL_GetBoneRoot();
    if(root==BI_NONE||root>=k->LL_BoneCount())return false;
    k->CalculateBones(TRUE);
    candidate.owner=npc;candidate.visual=k;
    candidate.skin.resize(k->LL_BoneCount());
    for(auto& bone:candidate.skin){bone.part=unsigned(-1);bone.local.identity();}
    candidate.rootInverse.invert(k->LL_GetTransform(root));
    if(!rigidBoneFrame(candidate.rootInverse))return false;
    if(!collect(candidate,root,unsigned(-1),velocity,offsets)||
       candidate.pieces.size()<2||candidate.joints.size()+1!=candidate.pieces.size())return false;
    candidate.rest.resize(candidate.pieces.size());
    for(unsigned i=0;i<candidate.pieces.size();++i){
        const auto& d=candidate.pieces[i];
        if(!(d.mass>.001f))return false;
        std::copy_n(d.axis,9,candidate.rest[i].axis);
        std::copy_n(d.origin,3,candidate.rest[i].origin);
    }
    return true;
}
static bool begin(CEntityAlive* npc,CPHMovementControl* movement,const SHit* hit){
    auto* loan=GammaMotion::managed(movement);
    if(!loan||(!loan->token&&!loan->navigation)||loan->object!=npc||
       npc->getDestroy()||npc->H_Parent()||npc->PPhysicsShell()||!npc->Visual())return false;
    if(find(npc))return true;
    Pose candidate;
    // A dormant corpse has no solver. Discard locomotion and the killing
    // impulse instead of launching it when the observer returns much later.
    // Motion policy and static coverage can prevent immediate activation.
    // A managed walker still owns its skeleton while the window is absent.
    const bool dormant=loan->navigation||!GammaPlayActive->directRigs;
    Fvector velocity=loan->sync.current.linear_vel;
    if(dormant)velocity.set(0,0,0);
    if(!build_character(candidate,npc,velocity))return false;
    auto* k=candidate.visual;
    if(hit&&!dormant)impact(candidate,*hit);
    if(dormant){
        for(u16 i=0;i<k->LL_BoneCount();++i)
            if(candidate.skin[i].part!=unsigned(-1))
                k->LL_GetBoneInstance(i).set_callback(bctCustom,nullptr,nullptr,TRUE);
    }
    poses[npc->ID()]=std::move(candidate);
    Msg("* GRE rig: direct id=%u legacy_shell=0 bones=%u",npc->ID(),unsigned(poses[npc->ID()].pieces.size()));
    return true;
}
static bool transfer(Pose& pose,GammaPlay::Ownership mode,GammaPlay::Rig& state){
    auto* living=smart_cast<CEntityAlive*>(pose.owner);
    if((!pose.prop&&(!living||living->g_Alive()))||pose.owner->getDestroy()||
       pose.owner->H_Parent()||pose.owner->PPhysicsShell())return false;
    if(mode==GammaPlay::Acquire||mode==GammaPlay::Inspect){
        // A read-only inspection can sample the last completed Jolt step
        // without releasing ownership, delivering impacts or waking the rig.
        if(pose.token&&mode==GammaPlay::Acquire)return false;
        state.count=unsigned(pose.pieces.size());state.joints=unsigned(pose.joints.size());
        state.fracture=0;state.broken=pose.broken;state.source=pose.prop?GammaPlay::RigSource::Prop:GammaPlay::RigSource::Ragdoll;
        for(unsigned i=0;i<state.count;++i){
            state.parts[i]=pose.pieces[i];state.bones[i]=pose.bones[i];state.fixed[i]=(pose.fixed>>i)&1u;
            state.rest[i]=pose.rest[i];
        }
        for(unsigned j=0;j<state.joints;++j)state.links[j]=pose.joints[j];
        if(mode==GammaPlay::Acquire){
            if(!++GammaDynamics::generation)++GammaDynamics::generation;
            pose.token=GammaDynamics::generation;
            deliver(pose,state);
        }
        state.token=pose.token;
        return true;
    }
    if(mode==GammaPlay::ConfigureBreak){
        const unsigned i=state.editJoint;
        if(!pose.prop||state.token!=pose.token||i>=pose.joints.size()||(pose.broken&(1u<<i)))return false;
        auto& joint=pose.joints[i];
        const auto& input=state.links[i];
        if(!_valid(input.maxForce)||!_valid(input.maxTorque)||input.maxForce<0||input.maxTorque<0||
           (!joint.type&&input.maxTorque>0))return false;
        joint.maxForce=input.maxForce;joint.maxTorque=input.maxTorque;
        return true;
    }
    if(!pose.token||state.token!=pose.token)return false;
    if(mode==GammaPlay::Cancel){pose.hitMask=0;pose.token=0;return true;}
    if((mode!=GammaPlay::Return&&mode!=GammaPlay::Commit)||state.count!=pose.pieces.size()||
       state.joints!=pose.joints.size()||state.fracture||pose.visual->LL_BoneCount()!=pose.skin.size())return false;
    if((state.broken&pose.broken)!=pose.broken||(!pose.prop&&state.broken)||
       (state.joints<32&&(state.broken>>state.joints)))return false;
    for(unsigned j=0;j<state.joints;++j){
        const auto& src=state.links[j];
        const auto& dst=pose.joints[j];
        if((state.broken&(1u<<j))&&!(dst.maxForce>0||dst.maxTorque>0))return false;
        if(src.type!=dst.type||src.a!=dst.a||src.b!=dst.b)return false;
        if(src.type==4&&(!_valid(src.low[1])||!_valid(src.high[1])||src.low[1]<-PI||src.low[1]>0||
                         src.high[1]<0||src.high[1]>PI))return false;
        for(unsigned i=0;i<(src.type==4?2:src.type);++i)
            if(!_valid(src.speed[i])||!_valid(src.effort[i])||src.effort[i]<0)return false;
    }
    Fmatrix world[32],model[32],object,inv;
    for(unsigned i=0;i<state.count;++i){
        if(state.bones[i]!=pose.bones[i])return false;
        matrix(state.parts[i],world[i]);
        if(!_valid(world[i])||!Level().ObjectSpace.GetBoundingVolume().contains(world[i].c))return false;
    }
    object.mul_43(world[0],pose.rootInverse);
    if(!_valid(object))return false;
    inv.invert(object);
    for(unsigned i=0;i<state.count;++i)model[i].mul_43(inv,world[i]);
    pose.owner->XFORM().set(object);
    auto* visual=pose.visual;
    for(u16 i=0;i<pose.skin.size();++i){
        const auto& bind=pose.skin[i];
        if(bind.part==unsigned(-1))continue;
        auto& bone=visual->LL_GetBoneInstance(i);
        bone.set_callback(bctCustom,nullptr,nullptr,TRUE);
        bone.mTransform.mul_43(model[bind.part],bind.local);
    }
    visual->CalculateBones_Invalidate();
    pose.broken=state.broken;
    // The last completed Jolt step is also the state used by A-Life.
    // Joint frames remain at acquisition, independently of the last pose.
    for(unsigned j=0;j<state.joints;++j){
        const auto& src=state.links[j];
        auto& dst=pose.joints[j];
        if(src.type==4){dst.low[1]=src.low[1];dst.high[1]=src.high[1];}
        std::copy_n(src.speed,3,dst.speed);
        std::copy_n(src.effort,3,dst.effort);
    }
    for(unsigned i=0;i<state.count;++i){
        auto& part=pose.pieces[i];
        const auto& input=state.parts[i];
        std::copy_n(input.origin,3,part.origin);
        std::copy_n(input.axis,9,part.axis);
        std::copy_n(input.linear,3,part.linear);
        std::copy_n(input.angular,3,part.angular);
        part.sleeping=input.sleeping;
        if(pose.prop)pose.sync[i].record(false);
    }
    if(mode==GammaPlay::Commit)deliver(pose,state);
    if(mode==GammaPlay::Return){pose.hitMask=0;pose.token=0;}
    return true;
}
}
namespace GammaJoltSave { bool restore_character(CEntityAlive* npc); }
bool GammaStartRagdoll(CEntityAlive* npc,CPHMovementControl* movement,const SHit* hit){
    // The death handler releases these actors instead of leaving corpses.
    // Retire their controller through the normal death cleanup without
    // constructing a shell for the interval before the removal event.
    extern bool GammaDissolvingPoltergeist(CEntityAlive*);
    if(GammaPlayActive&&npc&&npc->cast_base_monster()&&
       (!xr_strcmp(pSettings->r_string(*npc->cNameSect(),"class"),"SM_DOG_F")||
        GammaDissolvingPoltergeist(npc)))return true;
    if(!hit&&GammaJoltSave::restore_character(npc))return true;
    return GammaSkeleton::begin(npc,movement,hit);
}
bool GammaHasRagdoll(CPhysicsShellHolder* npc){return GammaSkeleton::find(npc)!=nullptr;}
bool GammaRagdollHit(CPhysicsShellHolder* object,const SHit& hit){
    auto* pose=GammaSkeleton::find(object);
    if(!pose)return false;
    if(pose->token)GammaSkeleton::impact(*pose,hit);
    return true;
}
