// GJP5 stores joint strength and irreversible splits for props. Shapes, constraints and ownership
// tokens are rebuilt from the model. Bind frames are independent of the pose.
#include <set>
namespace GammaJoltSave {
constexpr u32 chunk=0x474a5035;
constexpr u32 twistChunk=0x474a5034;
constexpr u32 characterChunk=0x474a5033;
constexpr u32 driveChunk=0x474a5032;
constexpr u32 poseChunk=0x474a5031;
struct Motor {float speed[3],effort[3];};
static_assert(sizeof(Motor)==24,"GJP2 motor layout");
using Frame=GammaPlay::RigFrame;
struct Part {
    Frame pose;
    float linear[3],angular[3];
    u32 sleeping;
};
static_assert(sizeof(Frame)==48&&sizeof(Part)==76,"GJP1 layout");
struct Limits {float low[3],high[3];};
static_assert(sizeof(Limits)==24,"GJP3 limits layout");
constexpr unsigned maxSkin=1024;
struct Twist {float low,high;};
static_assert(sizeof(Twist)==8,"GJP4 twist layout");
struct Strength {float force,torque;};
static_assert(sizeof(Strength)==8,"GJP5 strength layout");
struct Entry {
    u32 broken=0;
    xr_vector<Strength> strength;
    xr_vector<Twist> twists;
    int light=-1;
    u32 model=0;
    xr_vector<Part> parts;
    xr_vector<Frame> rest,links;
    xr_vector<Motor> motors;
    // Only dead characters need the frozen animation offsets. A level prop
    // can rederive these from its static model.
    Frame rootInverse{};
    xr_vector<Frame> skin;
    xr_vector<Limits> limits;
};
// Retain the exact pose when a server object leaves the client world.
// Removing the A-Life identity permanently evicts its record.
static xr_map<u64,Entry> records;
void reset(){records.clear();}
void erase(u64 key){records.erase(key);}

static bool valid(const Frame& f){
    Fvector x,y,z,p,c;
    GammaDynamics::unpack(x,f.axis);
    GammaDynamics::unpack(y,f.axis+3);
    GammaDynamics::unpack(z,f.axis+6,-1);
    GammaDynamics::unpack(p,f.origin);
    if(!_valid(x)||!_valid(y)||!_valid(z)||!_valid(p))return false;
    c.crossproduct(x,y);
    return _abs(x.square_magnitude()-1.f)<.01f&&_abs(y.square_magnitude()-1.f)<.01f&&
        _abs(z.square_magnitude()-1.f)<.01f&&_abs(x.dotproduct(y))<.01f&&c.dotproduct(z)>.99f;
}
static bool valid(const Entry& e){
    if(e.parts.empty()||e.parts.size()>32||e.links.size()>32||
       (e.rest.empty()?(e.parts.size()!=1||!e.links.empty()):e.rest.size()!=e.parts.size()))return false;
    for(const auto& b:e.parts){
        Fvector v,w;
        GammaDynamics::unpack(v,b.linear);GammaDynamics::unpack(w,b.angular);
        if(!valid(b.pose)||!_valid(v)||!_valid(w)||b.sleeping>1)return false;
    }
    if(e.broken&&e.strength.empty())return false;
    if(!e.strength.empty()){
        if(!e.skin.empty()||e.strength.size()!=e.links.size()||
           (e.links.size()<32&&(e.broken>>e.links.size())))return false;
        for(unsigned i=0;i<e.strength.size();++i){
            const auto& v=e.strength[i];
            if(!_valid(v.force)||!_valid(v.torque)||v.force<0||v.torque<0||
               ((e.broken&(1u<<i))&&!v.force&&!v.torque))return false;
        }
    }
    if(e.light>=0&&(!e.skin.empty()||e.rest.empty()||e.light>1))return false;
    if(!e.twists.empty()){
        if(!e.skin.empty()||e.twists.size()!=e.links.size()||e.motors.size()!=e.links.size())return false;
        for(const auto& v:e.twists)
            if(!_valid(v.low)||!_valid(v.high)||v.low>0||v.high<0||v.low<-PI||v.high>PI)return false;
    }
    if(!e.skin.empty()){
        if(e.skin.size()>maxSkin||e.skin.size()<e.parts.size()||e.parts.size()<2||
           e.links.size()+1!=e.parts.size()||e.limits.size()!=e.links.size()||
           e.motors.size()!=e.links.size()||!valid(e.rootInverse))return false;
        for(const auto& f:e.skin)if(!valid(f))return false;
        for(const auto& v:e.limits)for(unsigned i=0;i<3;++i)
            if(!_valid(v.low[i])||!_valid(v.high[i])||v.low[i]>v.high[i])return false;
    }
    if(!e.motors.empty()&&e.motors.size()!=e.links.size())return false;
    for(const auto& m:e.motors){
        for(float x:m.speed)if(!_valid(x))return false;
        for(float x:m.effort)if(!_valid(x)||x<0)return false;
    }
    for(const auto& f:e.rest)if(!valid(f))return false;
    for(const auto& f:e.links){
        for(float x:f.axis)if(!_valid(x))return false;
        for(float x:f.origin)if(!_valid(x))return false;
    }
    return true;
}
static u32 model(CPhysicsShellHolder* object,const GammaSkeleton::Pose* rig){
    const auto& name=object->cNameVisual();
    u32 h=*name?crc32(*name,name.size()):0;
    if(rig){
        h=crc32(&rig->fixed,sizeof(rig->fixed),h);
        h=crc32(rig->bones.data(),u32(rig->bones.size()*sizeof(unsigned)),h);
        for(const auto& j:rig->joints){
            const u32 ids[]={j.a,j.b,j.type};
            h=crc32(ids,sizeof(ids),h);
        }
    }
    return h;
}
static void capture(Part& b,const GammaPlay::Dynamics& d){
    std::copy_n(d.axis,9,b.pose.axis);std::copy_n(d.origin,3,b.pose.origin);
    std::copy_n(d.linear,3,b.linear);std::copy_n(d.angular,3,b.angular);
    b.sleeping=d.sleeping;
}
static void apply(const Part& b,GammaPlay::Dynamics& d){
    std::copy_n(b.pose.axis,9,d.axis);std::copy_n(b.pose.origin,3,d.origin);
    std::copy_n(b.linear,3,d.linear);std::copy_n(b.angular,3,d.angular);
    d.sleeping=b.sleeping;
}
void remember(CPhysicsShellHolder* object){
    if(!object||!GammaPlayActive)return;
    auto* prop=GammaProps::find(object);
    auto* rig=GammaSkeleton::find(object);
    if(!prop&&!rig)return;
    const u64 key=GammaRegistry::identity(object->ID());
    if(!key)return;
    Entry& e=records[key];e.model=model(object,rig);
    auto* lamp=smart_cast<CHangingLamp*>(object);
    e.light=rig&&lamp?lamp->GammaLightState():-1;
    e.twists.clear();e.strength.clear();e.broken=0;
    if(rig&&rig->prop){
        e.broken=rig->broken;
        for(const auto& a:rig->joints)e.strength.push_back(Strength{a.maxForce,a.maxTorque});
    }
    if(rig&&rig->prop){
        for(unsigned j=0;j<rig->joints.size();++j){
            const auto& a=rig->joints[j];
            if(a.type!=4)continue;
            if(e.twists.empty())e.twists.resize(rig->joints.size(),Twist{});
            e.twists[j]={a.low[1],a.high[1]};
        }
    }
    if(rig&&!rig->prop){
        // Copy offsets, never callback pointers, tokens, animation cycles or hits.
        GammaSkeleton::axes(e.rootInverse.axis,rig->rootInverse);
        GammaDynamics::pack(e.rootInverse.origin,rig->rootInverse.c);
        e.skin.resize(rig->skin.size());
        for(unsigned i=0;i<e.skin.size();++i){
            const auto& local=rig->skin[i].local;
            GammaSkeleton::axes(e.skin[i].axis,local);
            GammaDynamics::pack(e.skin[i].origin,local.c);
        }
        e.limits.resize(rig->joints.size());
        for(unsigned j=0;j<e.limits.size();++j){
            std::copy_n(rig->joints[j].low,3,e.limits[j].low);
            std::copy_n(rig->joints[j].high,3,e.limits[j].high);
        }
    }else{e.skin.clear();e.limits.clear();}
    if(prop){
        e.parts.resize(1);capture(e.parts[0],prop->data);
        e.rest.clear();e.links.clear();e.motors.clear();
        return;
    }
    e.parts.resize(rig->pieces.size());
    for(unsigned i=0;i<e.parts.size();++i)capture(e.parts[i],rig->pieces[i]);
    e.rest=rig->rest;
    e.links.resize(rig->joints.size());
    e.motors.resize(e.links.size());
    for(unsigned j=0;j<e.links.size();++j){
        const auto& link=rig->joints[j];
        std::copy_n(link.axis,9,e.links[j].axis);
        std::copy_n(link.anchor,3,e.links[j].origin);
        std::copy_n(link.speed,3,e.motors[j].speed);
        std::copy_n(link.effort,3,e.motors[j].effort);
    }
}
// The A-Life switch path can destroy the client without calling net_Save.
// Capture the last committed state while both the slot and the owner are valid.
void leaving(u16 slot){
    if(!GammaPlayActive||!g_pGameLevel||!Level().bReady)return;
    auto* holder=smart_cast<CPhysicsShellHolder*>(Level().Objects.net_Find(slot));
    if(holder&&!holder->getDestroy()&&(GammaSkeleton::assembly(holder)||GammaProps::find(holder)))
        remember(holder);
}
bool restore_character(CEntityAlive* npc){
    if(!GammaPlayActive||!npc||records.empty()||npc->g_Alive()||npc->getDestroy()||
       npc->H_Parent()||npc->PPhysicsShell()||!npc->Visual()||GammaSkeleton::find(npc))return false;
    const auto it=records.find(GammaRegistry::identity(npc->ID()));
    if(it==records.end()||it->second.skin.empty())return false;
    const auto& e=it->second;
    auto* k=npc->Visual()->dcast_PKinematics();
    if(!k||k->LL_BoneCount()!=e.skin.size())return false;
    Fvector zero;zero.set(0,0,0);
    GammaSkeleton::Pose candidate;
    if(!GammaSkeleton::build_character(candidate,npc,zero,e.skin.data())||
       candidate.pieces.size()!=e.parts.size()||candidate.joints.size()!=e.links.size()||
       model(npc,&candidate)!=e.model){
        Msg("! GRE Jolt: skeleton mismatch id=%u",unsigned(npc->ID()));
        return false;
    }
    GammaSkeleton::matrix(e.rootInverse,candidate.rootInverse);
    candidate.rest=e.rest;
    for(unsigned i=0;i<e.parts.size();++i){
        Fvector p;GammaDynamics::unpack(p,e.parts[i].pose.origin);
        if(!Level().ObjectSpace.GetBoundingVolume().contains(p))return false;
        apply(e.parts[i],candidate.pieces[i]);
    }
    for(unsigned j=0;j<e.links.size();++j){
        if(!valid(e.links[j]))return false;
        auto& link=candidate.joints[j];
        std::copy_n(e.links[j].axis,9,link.axis);
        std::copy_n(e.links[j].origin,3,link.anchor);
        std::copy_n(e.motors[j].speed,3,link.speed);
        std::copy_n(e.motors[j].effort,3,link.effort);
        std::copy_n(e.limits[j].low,3,link.low);
        std::copy_n(e.limits[j].high,3,link.high);
    }
    auto& live=GammaSkeleton::poses[npc->ID()];
    live=std::move(candidate);
    GammaSkeleton::publish(&live);
    Msg("* GRE Jolt: restored ragdoll key=%llu parts=%u joints=%u",it->first,unsigned(live.pieces.size()),unsigned(live.joints.size()));
    records.erase(it);
    return true;
}
bool restore(CPhysicsShellHolder* object){
    if(!object||records.empty()||!GammaPlayActive)return false;
    const auto it=records.find(GammaRegistry::identity(object->ID()));
    if(it==records.end())return false;
    const Entry& e=it->second;
    auto* prop=GammaProps::find(object);
    auto* rig=GammaSkeleton::assembly(object);
    auto* lamp=smart_cast<CHangingLamp*>(object);
    if(!e.skin.empty()||(e.light>=0&&!lamp)||(!prop&&!rig)||e.model!=model(object,rig)||bool(rig)!=!e.rest.empty()||
       (rig&&(rig->pieces.size()!=e.parts.size()||rig->joints.size()!=e.links.size()))){
        Msg("! GRE Jolt: model mismatch id=%u",unsigned(object->ID()));
        records.erase(it);
        return false;
    }
    for(const auto& b:e.parts){
        Fvector p;GammaDynamics::unpack(p,b.pose.origin);
        if(!Level().ObjectSpace.GetBoundingVolume().contains(p))return false;
    }
    if(rig)for(unsigned j=0;j<e.links.size();++j){
        const auto type=rig->joints[j].type;
        if(!e.twists.empty()&&type!=4&&(e.twists[j].low||e.twists[j].high))return false;
        if(type==3&&!valid(e.links[j]))return false;
        if(type==1||type==4){
            Fvector axis;GammaDynamics::unpack(axis,e.links[j].axis);
            if(_abs(axis.square_magnitude()-1.f)>.01f)return false;
        }
    }
    if(prop){
        apply(e.parts.front(),prop->data);
        GammaSkeleton::matrix(prop->data,object->XFORM());
        prop->publish(true);
    }else{
        rig->rest=e.rest;
        rig->broken=e.broken;
        for(unsigned j=0;j<e.links.size();++j){
            auto& link=rig->joints[j];
            if(!e.strength.empty()){
                link.maxForce=e.strength[j].force;
                link.maxTorque=e.strength[j].torque;
            }
            if(link.type==4&&!e.twists.empty()){
                link.low[1]=e.twists[j].low;
                link.high[1]=e.twists[j].high;
            }
            std::copy_n(e.links[j].axis,9,link.axis);
            std::copy_n(e.links[j].origin,3,link.anchor);
            if(!e.motors.empty()){
                std::copy_n(e.motors[j].speed,3,link.speed);
                std::copy_n(e.motors[j].effort,3,link.effort);
            }
        }
        for(unsigned i=0;i<e.parts.size();++i){
            apply(e.parts[i],rig->pieces[i]);
            rig->sync[i].record(true);
        }
        rig->sync.back().publish_pose();
        // CPHSkeleton::Spawn precedes CHangingLamp's balanced on/off initialization.
        if(lamp&&e.light>=0)lamp->GammaRestoreLight(e.light!=0);
    }
    records.erase(it);
    return true;
}
bool write(IWriter& stream,u32 registry,const std::set<u64>& saved){
    for(auto& row:GammaProps::props)remember(row.second.object);
    for(auto& row:GammaSkeleton::poses)remember(row.second.owner);
    CMemoryWriter payload;
    u32 count=0;
    for(const auto& row:records){
        if(!saved.count(row.first))continue;
        const Entry& e=row.second;
        if(!valid(e)){
            Msg("! GRE Jolt: invalid pose id=%llu model=%u parts=%u skin=%u",row.first,e.model,unsigned(e.parts.size()),unsigned(e.skin.size()));
            const auto check=[](const char* label,unsigned i,const Frame& f){
                if(valid(f))return;
                Fvector x,y,z;
                GammaDynamics::unpack(x,f.axis);
                GammaDynamics::unpack(y,f.axis+3);
                GammaDynamics::unpack(z,f.axis+6,-1);
                Msg("! GRE Jolt: invalid %s[%u] axis lengths %.6f %.6f %.6f",label,i,x.magnitude(),y.magnitude(),z.magnitude());
            };
            if(!e.skin.empty())check("root",0,e.rootInverse);
            for(unsigned i=0;i<e.skin.size();++i)check("skin",i,e.skin[i]);
            for(unsigned i=0;i<e.rest.size();++i)check("rest",i,e.rest[i]);
            for(unsigned i=0;i<e.parts.size();++i)check("pose",i,e.parts[i].pose);
            return false;
        }
        payload.w_u64(row.first);payload.w_u32(e.model);
        // A previously unloaded GJP1 object may still have no drive override.
        // Bit 15 distinguishes this from a deliberate zero-effort command.
        // Bits 11-12 store absent, off or on for a physical lamp.
        payload.w_u16(u16(e.parts.size()|(e.motors.empty()?0:0x8000)|(e.skin.empty()?0:0x4000)|
            (e.twists.empty()?0:0x2000)|(e.strength.empty()?0:0x0400)|((e.light+1)<<11)));
        payload.w_u8(u8(e.rest.size()));payload.w_u8(u8(e.links.size()));
        payload.w(e.parts.data(),u32(e.parts.size()*sizeof(Part)));
        if(!e.rest.empty())payload.w(e.rest.data(),u32(e.rest.size()*sizeof(Frame)));
        if(!e.links.empty())payload.w(e.links.data(),u32(e.links.size()*sizeof(Frame)));
        if(!e.motors.empty())payload.w(e.motors.data(),u32(e.motors.size()*sizeof(Motor)));
        if(!e.twists.empty())payload.w(e.twists.data(),u32(e.twists.size()*sizeof(Twist)));
        if(!e.strength.empty()){
            payload.w_u32(e.broken);
            payload.w(e.strength.data(),u32(e.strength.size()*sizeof(Strength)));
        }
        if(!e.skin.empty()){
            payload.w_u16(u16(e.skin.size()));
            payload.w(&e.rootInverse,sizeof(Frame));
            payload.w(e.skin.data(),u32(e.skin.size()*sizeof(Frame)));
            payload.w(e.limits.data(),u32(e.limits.size()*sizeof(Limits)));
        }
        ++count;
    }
    stream.open_chunk(chunk);
    stream.w_u32(registry);stream.w_u32(count);
    stream.w_u32(count?crc32(payload.pointer(),payload.size()):0);
    if(count)stream.w(payload.pointer(),payload.size());
    stream.close_chunk();
    Msg("* GRE Jolt: saved %u objects %u bytes",count,payload.size());
    return true;
}
bool read(IReader& stream,u32 registry,const std::set<u64>& saved){
    u32 bytes=stream.find_chunk(chunk);
    const bool withStrength=bytes!=0;
    if(!bytes)bytes=stream.find_chunk(twistChunk);
    const bool withTwists=bytes!=0;
    if(!bytes)bytes=stream.find_chunk(characterChunk);
    const bool withCharacters=bytes!=0;
    if(!bytes)bytes=stream.find_chunk(driveChunk);
    const bool withDrives=bytes!=0;
    if(!withDrives)bytes=stream.find_chunk(poseChunk);
    if(!bytes)return true; // Pre-GJP1 checkpoints carry no exact pose.
    if(bytes<12||stream.elapsed()<0||bytes>u32(stream.elapsed())||stream.r_u32()!=registry)return false;
    const u32 count=stream.r_u32(),check=stream.r_u32();
    u32 left=bytes-12;
    if(count>saved.size()||count>left/(16+sizeof(Part))||check!=(left?crc32(stream.pointer(),left):0))return false;
    xr_map<u64,Entry> pending;
    for(u32 i=0;i<count;++i){
        if(left<16)return false;
        const u64 key=stream.r_u64();
        if(!saved.count(key)||pending.count(key))return false;
        Entry& e=pending[key];
        e.model=stream.r_u32();
        const unsigned raw=stream.r_u16(),r=stream.r_u8(),j=stream.r_u8();
        const bool strength=(raw&0x0400)!=0;
        if(strength&&(!withStrength||!j||(raw&0x4000)))return false;
        const unsigned n=raw&0x03ff;
        e.light=int((raw>>11)&3)-1;
        if(e.light>=0&&(!withTwists||e.light>1))return false;
        const bool twists=(raw&0x2000)!=0;
        if(twists&&(!withTwists||!j||(raw&0xc000)!=0x8000))return false;
        const bool character=(raw&0x4000)!=0;
        if(character&&(!withCharacters||j+1!=n||n!=r))return false;
        const bool motors=(raw&0x8000)!=0;
        if(!n||n>32||r>32||j>32||(motors&&(!withDrives||!j)))return false;
        const u32 size=u32(n*sizeof(Part)+(r+j)*sizeof(Frame)+(motors?j*sizeof(Motor):0)+(twists?j*sizeof(Twist):0)+(strength?4+j*sizeof(Strength):0));
        if(size>left-16)return false;
        e.parts.resize(n);e.rest.resize(r);e.links.resize(j);
        stream.r(e.parts.data(),u32(n*sizeof(Part)));
        if(r)stream.r(e.rest.data(),u32(r*sizeof(Frame)));
        if(j)stream.r(e.links.data(),u32(j*sizeof(Frame)));
        if(motors){
            e.motors.resize(j);
            stream.r(e.motors.data(),u32(j*sizeof(Motor)));
        }
        if(twists){
            e.twists.resize(j);
            stream.r(e.twists.data(),u32(j*sizeof(Twist)));
        }
        if(strength){
            e.broken=stream.r_u32();
            e.strength.resize(j);
            stream.r(e.strength.data(),u32(j*sizeof(Strength)));
        }
        left-=16+size;
        if(character){
            if(left<2)return false;
            const unsigned skin=stream.r_u16();
            const u32 tail=u32(2+(1+skin)*sizeof(Frame)+j*sizeof(Limits));
            if(!skin||skin>maxSkin||tail>left)return false;
            e.skin.resize(skin);e.limits.resize(j);
            stream.r(&e.rootInverse,sizeof(Frame));
            stream.r(e.skin.data(),u32(skin*sizeof(Frame)));
            if(j)stream.r(e.limits.data(),u32(j*sizeof(Limits)));
            left-=tail;
        }
        if(!valid(e))return false;
    }
    if(left)return false;
    records.swap(pending);
    Msg("* GRE Jolt: loaded %u objects %u bytes",count,bytes-12);
    return true;
}
}
