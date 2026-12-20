// CFORM indices have already been remapped to runtime materials by xrGame.
// Keep actor barriers even when a material is passable to other bodies.
static bool GammaSolidMaterial(unsigned material){
    if(material>=GMLib.CountMaterial())return true;
    const auto& flags=GMLib.GetMaterialByIdx(u16(material))->Flags;
    return !flags.test(SGameMtl::flPassable)||flags.test(SGameMtl::flActorObstacle);
}

namespace GammaMotion {
// Probe the column containing the feet. A floor or ceiling above the feet
// separates them from water on an upper storey. Ignore vegetation.
static GammaPlay::Water sampleWater(const Fvector& feet,float* floor=nullptr){
    GammaPlay::Water result{};
    if(!g_pGameLevel||!_valid(feet))return result;
    auto* model=Level().ObjectSpace.GetStaticModel();
    if(!model)return result;
    Fvector origin=feet,down;
    origin.y+=8.f;
    down.set(0,-1,0);
    CDB::COLLIDER hits;
    hits.ray_options(0);
    hits.ray_query(model,origin,down,floor?40.f:8.1f);
    float ceiling=FLT_MAX;
    for(auto* hit=hits.r_begin();hit!=hits.r_end();++hit){
        const float y=origin.y-hit->range;
        if(GammaSolidMaterial(hit->material)){
            if(y>feet.y+.08f)ceiling=_min(ceiling,y);
            else if(floor)*floor=_max(*floor,y);
            continue;
        }
        if(!GMLib.GetMaterialByIdx(u16(hit->material))->Flags.test(SGameMtl::flLiquid))continue;
        if(y<feet.y-.1f||(result.material&&result.surface<=y))continue;
        result.material=unsigned(hit->material)+1;
        result.surface=y;
    }
    if(result.material&&result.surface>ceiling)return {};
    return result;
}
}
static int GammaWaterColumn(lua_State* vm){
    Fvector p;
    p.set(float(luaL_checknumber(vm,1)),float(luaL_checknumber(vm,2)),float(luaL_checknumber(vm,3)));
    if(!_valid(p)||_abs(p.x)>1.e6f||_abs(p.y)>1.e6f||_abs(p.z)>1.e6f)return 0;
    float bed=-FLT_MAX;
    const auto water=GammaMotion::sampleWater(p,&bed);
    if(!water.material)return 0;
    lua_pushnumber(vm,water.surface);
    lua_pushinteger(vm,water.material-1);
    if(bed==-FLT_MAX)return 2;
    lua_pushnumber(vm,bed);
    return 3;
}
static int GammaSwimming(lua_State* vm){
    const auto it=GammaMotion::actors.find(0);
    lua_pushboolean(vm,it!=GammaMotion::actors.end()&&it->second.swimming);
    return 1;
}
