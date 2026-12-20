// Ladder frames are value copies. Level unload and net_Destroy retire the
// entries before a network slot or the underlying object can be reused.
namespace GammaMotion {
static xr_map<unsigned,GammaPlay::Ladder> ladders;
static void probeLadder(const Loan& loan,GammaPlay::Ladder& out){
    out={};
    const auto& p=loan.sync.current.position;
    float best=FLT_MAX;
    for(const auto& entry:ladders){
        const auto& ladder=entry.second;
        if(loan.ladder&&loan.ladder!=entry.first)continue;
        Fvector center,axis,normal;
        GammaDynamics::unpack(center,ladder.center);
        Fvector delta;delta.sub(p,center);
        if(delta.square_magnitude()>_sqr(ladder.halfHeight+ladder.halfWidth+2.f))continue;
        GammaDynamics::unpack(axis,ladder.axis);
        GammaDynamics::unpack(normal,ladder.normal);
        const float y=axis.dotproduct(delta);
        if(_abs(y)>ladder.halfHeight+1.f)continue;
        delta.mad(axis,-y);
        const float face=delta.dotproduct(normal);
        const float score=delta.square_magnitude();
        if(face<-.1f||face>1.45f||score-face*face>_sqr(ladder.halfWidth+.3f)||score>=best)continue;
        out=ladder;best=score;
    }
}
}
void GammaPlayReleaseLadders(){GammaMotion::ladders.clear();}
void GammaForgetLadder(u16 id){GammaMotion::ladders.erase(id);}
bool GammaRegisterLadder(u16 id,const Fvector& center,const Fvector& axis,const Fvector& side,const Fvector& norm){
    if(!GammaPlayActive||!GammaPlayActive->spawnPlayerInJolt||!id||id==u16(-1)||
       !_valid(center)||!_valid(axis)||!_valid(side)||!_valid(norm))return false;
    GammaPlay::Ladder frame{};
    frame.id=id;
    frame.halfHeight=axis.magnitude();
    frame.halfWidth=side.magnitude();
    frame.depth=norm.magnitude();
    if(frame.halfHeight<.25f||frame.halfWidth<.05f||frame.depth<.001f||axis.y<frame.halfHeight*.8f)return false;
    Fvector up,n,face;
    up.div(axis,frame.halfHeight);n.div(norm,frame.depth);face.add(center,norm);
    if(_abs(up.dotproduct(n))>.001f)return false;
    GammaDynamics::pack(frame.axis,up);
    GammaDynamics::pack(frame.normal,n);
    GammaDynamics::pack(frame.center,face);
    GammaMotion::ladders[id]=frame;
    return true;
}
static int GammaLadderFrame(lua_State* vm){
    const int first=luaL_checkint(vm,1);
    if(first<0){
        auto actor=GammaMotion::actors.find(0);
        lua_pushinteger(vm,actor==GammaMotion::actors.end()?0:actor->second.ladder);
        return 1;
    }
    auto it=GammaMotion::ladders.lower_bound(unsigned(first));
    if(it==GammaMotion::ladders.end())return 0;
    const auto& f=it->second;
    lua_pushinteger(vm,f.id);
    for(auto v:{f.center,f.axis,f.normal})
        for(int i=0;i<3;++i)lua_pushnumber(vm,v[i]);
    lua_pushnumber(vm,f.halfHeight);lua_pushnumber(vm,f.halfWidth);lua_pushnumber(vm,f.depth);
    return 13;
}
