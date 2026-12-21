// Live articulated props share the same solver and OGF pose publisher as
// characters. Their joint frames stay in bind space across streaming cycles.
namespace GammaSkeleton {
static Pose* assembly(CPhysicsShellHolder* object){
    auto* found=find(object);
    return found&&found->prop?found:nullptr;
}
void PartSync::record(bool reset){
    const auto& part=pose->pieces[index];
    Fmatrix m;matrix(part,m);
    Fvector center;unpack(center,part.massCenter);
    if(!reset){
        state.previous_position=state.position;
        state.previous_quaternion=state.quaternion;
    }
    m.transform_tiny(state.position,center);
    state.quaternion.set(m);
    if(reset){
        state.previous_position=state.position;
        state.previous_quaternion=state.quaternion;
    }
    state.enabled=!part.sleeping&&!(pose->fixed&(1u<<index));
    unpack(state.linear_vel,part.linear);
    unpack(state.angular_vel,part.angular,-1);
    state.force.set(0,0,0);state.torque.set(0,0,0);
}
void PartSync::cv2bone_Xfrom(const Fquaternion& q,const Fvector& pos,Fmatrix& out){
    Fvector center;unpack(center,pose->pieces[index].massCenter);
    out.rotation(q);out.transform_dir(center);out.c.sub(pos,center);
}
void PartSync::cv2obj_Xfrom(const Fquaternion& q,const Fvector& pos,Fmatrix& out){
    Fmatrix bone;cv2bone_Xfrom(q,pos,bone);
    if(index==0)out.mul_43(bone,pose->rootInverse);
    else{
        Fmatrix inv;inv.invert(pose->visual->LL_GetTransform(u16(pose->bones[index])));
        out.mul_43(bone,inv);
    }
}
void PartSync::set_State(const SPHNetState& in){
    if(pose->token||!_valid(in.quaternion)||!_valid(in.position)||!_valid(in.linear_vel)||!_valid(in.angular_vel))return;
    Fmatrix bone;cv2bone_Xfrom(in.quaternion,in.position,bone);
    if(!_valid(bone)||!Level().ObjectSpace.GetBoundingVolume().contains(bone.c))return;
    auto& d=pose->pieces[index];
    if(!(pose->fixed&(1u<<index))){
        pack(d.origin,bone.c);axes(d.axis,bone);
        pack(d.linear,in.linear_vel);pack(d.angular,in.angular_vel,-1);
        d.sleeping=!in.enabled;
    }
    record(true);
    // CPHSkeleton restores the ordered list before the first physics tick.
    if(index+1==pose->pieces.size())publish_pose();
}
static void publish(Pose* pose){
    Fmatrix root,inv;matrix(pose->pieces[0],root);
    pose->owner->XFORM().mul_43(root,pose->rootInverse);
    inv.invert(pose->owner->XFORM());
    for(u16 i=0;i<pose->skin.size();++i){
        const auto& bind=pose->skin[i];
        if(bind.part>=pose->pieces.size())continue;
        Fmatrix global,local;matrix(pose->pieces[bind.part],global);
        local.mul_43(inv,global);
        auto& b=pose->visual->LL_GetBoneInstance(i);
        b.set_callback(bctCustom,nullptr,nullptr,TRUE);
        b.mTransform.mul_43(local,bind.local);
    }
    pose->visual->CalculateBones_Invalidate();
}
void PartSync::publish_pose(){publish(pose);}
static bool chain(Pose& p,u16 id,unsigned parent,bool anchored){
    auto& k=*p.visual;
    if(id>=p.skin.size()||p.pieces.size()>=32||!k.LL_GetBoneVisible(id))return false;
    auto& bone=k.GetBoneData(id);
    const bool breakable=bone.get_IK_data().ik_flags.test(SJointIKData::flBreakable);
    if(breakable&&parent==GammaPlay::worldAnchor&&!anchored)return false;
    const auto& collider=bone.get_shape();
    if(parent!=GammaPlay::worldAnchor&&
       (collider.type==SBoneShape::stNone||collider.flags.test(SBoneShape::sfNoPhysics))){
        if(breakable)return false;
        // Light volumes and decorative bones move with the nearest solid link.
        // Their visual bounds can overlap the entire chain.
        auto& skin=p.skin[id];skin.part=parent;
        Fmatrix inv;inv.invert(k.LL_GetTransform(u16(p.bones[parent])));
        skin.local.mul_43(inv,k.LL_GetTransform(id));
        if(!_valid(skin.local))return false;
        for(u16 i=0;i<bone.GetNumChildren();++i)
            if(!chain(p,bone.GetChild(i).GetSelfID(),parent,anchored))return false;
        return true;
    }
    const unsigned index=unsigned(p.pieces.size());
    auto& link=p.skin[id];link.part=index;link.local.identity();
    Fmatrix global;global.mul_43(p.owner->XFORM(),k.LL_GetTransform(id));
    if(!_valid(global))return false;
    p.bones.push_back(id);
    p.pieces.emplace_back(GammaPlay::Dynamics{});
    auto& d=p.pieces.back();
    pack(d.origin,global.c);axes(d.axis,global);
    if(!shape(bone,link.local,d))return false;
    // A chain assigns uniform mass to each primitive. The model's skeletal
    // COM may be the suspension pivot, e.g. the top of a long cable.
    std::copy_n(d.shapes[0].origin,3,d.massCenter);
    if(parent!=GammaPlay::worldAnchor||anchored){
        p.joints.emplace_back(GammaPlay::Articulation{});
        auto& j=p.joints.back();
        j.a=parent==GammaPlay::worldAnchor?index:parent;
        j.b=parent==GammaPlay::worldAnchor?GammaPlay::worldAnchor:index;
        if(!strength(bone,j))return false;
        j.type=3;pack(j.anchor,global.c);axes(j.axis,global);
        for(unsigned i=0;i<3;++i){j.low[i]=-.5f*PI;j.high[i]=.5f*PI;}
    }
    for(u16 i=0;i<bone.GetNumChildren();++i)
        if(!chain(p,bone.GetChild(i).GetSelfID(),index,anchored))return false;
    return true;
}
static bool pin(Pose& p,u16 bone){
    if(bone>=p.skin.size())return false;
    unsigned part=p.skin[bone].part;
    if(part>=p.pieces.size())return false;
    p.fixed|=1u<<part;
    return true;
}
static bool attach(CPhysicsShellHolder* object,CInifile* config,LPCSTR fixed,bool lamp,int type,
                   float mass,bool awake,int saved){
    if(!GammaPlayActive||!GammaPlayActive->spawnPropsInJolt||!object||object->H_Parent()||
       object->PPhysicsShell()||!object->Visual()||!GammaProps::eligible(config))return false;
    auto* k=object->Visual()->dcast_PKinematics();
    if(!k||smart_cast<IKinematicsAnimated*>(object->Visual())||!GammaProps::eligible(k->LL_UserData()))return false;
    const u16 root=k->LL_GetBoneRoot();
    if(root>=k->LL_BoneCount()||!k->LL_GetBoneVisible(root))return false;
    k->CalculateBones_Invalidate();k->CalculateBones(TRUE);
    Pose p;p.owner=object;p.visual=k;p.prop=true;
    p.skin.resize(k->LL_BoneCount());
    for(auto& link:p.skin){link.part=unsigned(-1);link.local.identity();}
    p.rootInverse.invert(k->LL_GetTransform(root));
    if(type==epotFixedChain||type==epotFreeChain){
        if(!(mass>0.f&&mass<1.e6f)||!chain(p,root,GammaPlay::worldAnchor,type==epotFixedChain))return false;
        for(auto& d:p.pieces)d.mass=mass/float(p.pieces.size());
    }else{
        Fvector zero;zero.set(0,0,0);
        if(!collect(p,root,GammaPlay::worldAnchor,zero))return false;
    }
    if(p.pieces.empty()||p.joints.size()>32||(saved>=0&&unsigned(saved)!=p.pieces.size()))return false;
    // A sliding panel can have a shape-free root ("link"). Keep the
    // authored pivot fixed and collisionless, only for pure guide roots.
    const bool guideRoot=!p.pieces.front().shapeCount&&p.pieces.size()>1&&
        k->GetBoneData(root).get_shape().type==SBoneShape::stNone;
    if(guideRoot){
        bool slider=false;
        for(const auto& j:p.joints)if(!j.a){
            if(j.type!=4)return false;
            slider=true;
        }
        if(!slider||!pin(p,root))return false;
    }
    if(fixed&&*fixed){
        for(int n=_GetItemCount(fixed),i=0;i<n;++i){
            string256 name;_GetItem(fixed,i,name);
            if(!pin(p,k->LL_BoneID(name)))return false;
        }
    }else if(lamp&&!fixed&&!pin(p,root))return false;
    if(!p.fixed&&p.joints.empty())return false;
    for(const auto& j:p.joints){
        if(j.b!=GammaPlay::worldAnchor&&(p.fixed&(1u<<j.a))&&(p.fixed&(1u<<j.b)))return false;
    }
    p.rest.resize(p.pieces.size());
    for(unsigned i=0;i<p.pieces.size();++i){
        auto& d=p.pieces[i];
        if(!(guideRoot&&i==0)&&(!(d.mass>.001f)||!d.shapeCount))return false;
        d.sleeping=!awake;
        Fmatrix m;matrix(d,m);axes(p.rest[i].axis,m);pack(p.rest[i].origin,m.c);
    }
    auto& entry=poses[object->ID()];
    entry=std::move(p);
    entry.sync.resize(entry.pieces.size());
    for(unsigned i=0;i<entry.sync.size();++i){
        auto& sync=entry.sync[i];sync.pose=&entry;sync.index=i;sync.record(true);
    }
    Msg("* GRE assembly: direct id=%u parts=%u joints=%u fixed=%u legacy_shell=0",unsigned(object->ID()),
        unsigned(entry.pieces.size()),unsigned(entry.joints.size()),entry.fixed);
    return true;
}
}
bool GammaSpawnAssembly(CPhysicsShellHolder* object,CInifile* config,LPCSTR fixed,bool lamp,int type,float mass,bool awake,int saved){
    return GammaSkeleton::attach(object,config,fixed,lamp,type,mass,awake,saved);
}
unsigned GammaAssemblyCount(CPhysicsShellHolder* o){
    auto* p=GammaSkeleton::assembly(o);
    return p?unsigned(p->sync.size()):0;
}
CPHSynchronize* GammaAssemblySync(CPhysicsShellHolder* o,unsigned i){
    auto* p=GammaSkeleton::assembly(o);
    return p&&i<p->sync.size()?&p->sync[i]:nullptr;
}
