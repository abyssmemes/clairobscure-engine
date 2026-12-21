// Included inside GammaMotion. Online walking AI outside the Jolt budget still
// advances its normal detail path. There is no second capsule or contact solver.
static bool groundMonster(CEntityAlive* npc){
    if(!npc||!npc->cast_base_monster()||npc->use_simplified_visual())return false;
    const char* cls=pSettings->r_string(*npc->cNameSect(),"class");
    // Includes the solid form of a poltergeist. Its hidden form has no controller.
    static const char* classes[]={"SM_DOG_S","SM_BOARW","SM_FLESH","SM_P_DOG","SM_BLOOD","SM_BURER",
        "SM_CHIMS","SM_CONTR","SM_GIANT","SM_SNORK","SM_TUSHK","SM_DOG_P","SM_CAT_S","SM_IZLOM","SM_ZOMBI","SM_POLTR"};
    for(auto name:classes)if(!xr_strcmp(cls,name))return true;
    return false;
}
static bool mobileMonster(CEntityAlive* npc){
    // A psy-dog illusion uses the same walking and jump controller while
    // alive, but must disappear on dismissal without leaving a ragdoll.
    if(groundMonster(npc))return true;
    return npc&&npc->cast_base_monster()&&!xr_strcmp(pSettings->r_string(*npc->cNameSect(),"class"),"SM_DOG_F");
}
static bool walking(const Loan& loan){
    // The window controls admission to full simulation, not movement ownership.
    if(!GammaPlayActive||loan.object->ID()==0||!ai().get_level_graph())return false;
    auto* npc=smart_cast<CEntityAlive*>(loan.object);
    return npc&&(npc->cast_stalker()||mobileMonster(npc));
}
static bool useNavigation(Loan& loan){
    if(!walking(loan)||loan.object->getDestroy()||loan.object->H_Parent())return false;
    auto* npc=smart_cast<CEntityAlive*>(loan.object);
    if(!npc||!npc->g_Alive()||!loan.control->PHCharacter()||
        loan.control->PHCharacter()->get_body()||loan.control->PHCharacter()->b_exist)return false;
    loan.grip.Release();
    loan.clearExposure();
    // Keep the owner across temporary controller destruction (e.g. wounds).
    // Closing the Jolt admission window only suspends physical simulation.
    loan.control->gammaWalker=true;
    loan.navigation=true;
    loan.ballistic=loan.grounded=false;loan.airAcceleration=0.f;
    loan.gravity=loan.stepSeconds=0.f;
    loan.token=0;
    loan.fit=nullptr;loan.sweep=nullptr;loan.space=nullptr;
    loan.jump=false;loan.impulse.set(0,0,0);loan.floorMaterial=-1;
    loan.vertex=u32(-1);
    return true;
}
static bool floorPoint(const CLevelGraph& graph,const Fvector& p,u32 node,Fvector& out){
    if(!graph.valid_vertex_id(node)||!graph.is_accessible(node)||!graph.inside(node,p))return false;
    const float floor=graph.vertex_plane_y(node,p.x,p.z);
    if(!_valid(floor)||_abs(p.y-floor)>1.5f)return false;
    out.set(p);out.y=floor;
    return Level().ObjectSpace.GetBoundingVolume().contains(out);
}
static bool navigate(const Loan& loan,const Fvector& target,Fvector& result,u32& next){
    const auto* graph=ai().get_level_graph();
    const auto& start=loan.sync.current.position;
    if(!graph||!_valid(target)||!graph->valid_vertex_position(start)||
       !graph->valid_vertex_position(target)||target.distance_to_sqr(start)>16.f)return false;
    u32 current=loan.vertex;
    if(!graph->valid_vertex_id(current)||!graph->inside(current,start))current=graph->vertex_id(start);
    if(!graph->valid_vertex_id(current)||!graph->inside(current,start))return false;
    next=graph->check_position_in_direction(current,start,target);
    if(!floorPoint(*graph,target,next,result))return false;
    return _abs(result.y-start.y)<=1.f;
}
static void publishNavigation(Loan& loan,const Fvector& point,const Fvector& velocity,u32 node,bool reset){
    loan.vertex=node;
    loan.last=Device.dwFrame;
    loan.desired=velocity;
    loan.sync.publish(point,velocity,reset);
    loan.sync.floor.set(0,1,0);
    loan.control->GammaPublishPose(point,velocity,true,0);
    loan.object->Position().set(point);
}
static bool steer(Loan& loan,const Fvector& target,const Fvector& velocity){
    Fvector point;
    u32 node;
    if(!_valid(velocity)||velocity.square_magnitude()>1.e5f||!navigate(loan,target,point,node))return false;
    publishNavigation(loan,point,velocity,node,false);
    return true;
}
static void updateNavigation(Loan& loan){
    auto& sync=loan.sync;
    if(sync.relocating){
        // Forced relocations are absolute. Validate the destination floor,
        // not connectivity to the previous cell (e.g. a scripted warp).
        const auto* graph=ai().get_level_graph();
        if(graph&&graph->valid_vertex_position(sync.target)){
            const u32 node=graph->vertex_id(sync.target);
            Fvector point;
            if(floorPoint(*graph,sync.target,node,point)){
                Fvector velocity;velocity.set(0,0,0);
                if(sync.setVelocity)velocity=sync.velocity;
                publishNavigation(loan,point,velocity,node,true);
                if(auto* monster=smart_cast<CCustomMonster*>(loan.object))
                    monster->get_movement().detail().make_inactual();
            }
        }
        sync.relocating=false;sync.setVelocity=false;
    }else if(Device.dwFrame-loan.last>3&&!fis_zero(sync.current.linear_vel.square_magnitude())){
        Fvector stop;stop.set(0,0,0);
        publishNavigation(loan,sync.current.position,stop,loan.vertex,false);
    }
}
static void offer(GammaPlay::Host& host,float* distances,unsigned id,float d2){
    const unsigned cap=_min(host.spawnSlots,GammaPlay::spawnCapacity);
    if(!cap||d2>host.spawnRadius*host.spawnRadius)return;
    unsigned insert=host.pendingCount;
    if(insert==cap&&distances[cap-1]<=d2)return;
    if(insert<cap)++host.pendingCount;
    else --insert;
    while(insert&&distances[insert-1]>d2){
        host.pendingCharacters[insert]=host.pendingCharacters[insert-1];
        distances[insert]=distances[insert-1];
        --insert;
    }
    host.pendingCharacters[insert]=id;
    distances[insert]=d2;
}
