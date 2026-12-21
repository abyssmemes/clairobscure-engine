#pragma once
#include "GammaR4Session.h"
#include "core/config/engine.h"
#include "scene/main/scene_tree.h"
#include "modules/modules_enabled.gen.h"
#include "scene/3d/physics/area_3d.h"
#include "scene/3d/physics/collision_shape_3d.h"
#include "scene/3d/physics/rigid_body_3d.h"
#include "scene/resources/3d/box_shape_3d.h"
#include "scene/resources/3d/world_3d.h"
#include "servers/physics_3d/direct_states/physics_direct_space_state_3d.h"

#ifdef MODULE_JOLT_PHYSICS_ENABLED
bool gamma_jolt_water_probe(RID,const Vector3&,Vector3&);
Vector2 gamma_jolt_buoyancy(RID,const Vector3&,const Vector3&,const Vector3&,float,bool);
#endif

// A single physical column for the character, moving bodies and visual graphs.
// CFORM is queried on the yielded gameplay thread, with no Lua string parsing.
namespace GammaBuoyancy {
struct Column {
    real_t surface=0,base=0;
    int material=-1;
    bool authored=false,has_bed=false;
};
inline Column sample(GammaR4::Session* session,Node3D* root,Vector3 point,uint32_t mask,bool bed){
    Column col;
    const auto level=root->get_global_transform();
    const auto up=level.basis.get_column(1);
    const auto local=level.xform_inv(point);
    if(session){
        float ground=-FLT_MAX;
        const auto water=GammaR4::water_at(session,local.x,local.y,local.z,bed?&ground:nullptr);
        if(water.material){
            col.surface=water.surface;
            col.material=int(water.material)-1;
            col.has_bed=ground!=-FLT_MAX;
            col.base=ground;
        }
    }
    if(!mask||!root->get_tree()->has_group(SNAME("gamma_water_volumes")))return col;
    auto* space=root->get_world_3d()->get_direct_space_state();
    if(!space)return col;
    PS3DT::PointParameters query;
    query.position=point;
    query.collision_mask=mask;
    query.collide_with_areas=true;
    query.collide_with_bodies=false;
    PS3DT::ShapeResult hits[32];
    const int n=space->intersect_point(query,hits,32);
    for(int i=0;i<n;++i){
        auto *area=Object::cast_to<Area3D>(hits[i].get_collider());
        if(!area||area->is_queued_for_deletion()||!area->is_in_group(SNAME("gamma_water_volumes"))||
           !bool(area->get_meta(SNAME("gamma_water_enabled"),true)))continue;
        auto *child=Object::cast_to<CollisionShape3D>(area->shape_owner_get_owner(area->shape_find_owner(hits[i].shape)));
        if(!child||child->is_disabled()||child->is_queued_for_deletion())continue;
        Ref<BoxShape3D> box=child->get_shape();
        if(box.is_null())continue;
        const auto shape=child->get_global_transform();
        const auto y=shape.basis.get_column(1);
        if(!shape.is_finite()||y.normalized().dot(up)<.99999f||
           Math::abs(shape.basis.get_column(0).normalized().dot(up))>.0001f||
           Math::abs(shape.basis.get_column(2).normalized().dot(up))>.0001f)continue;
        const real_t half_height=box->get_size().y*y.length()*.5f;
        const real_t center=up.dot(shape.origin-level.origin);
        if(Math::abs(center-local.y)>half_height+.001f||(col.material>=0&&col.surface>=center+half_height))continue;
        col.surface=center+half_height;
        col.base=center-half_height;
        col.material=CLAMP(int(area->get_meta(SNAME("gamma_water_material"),0)),0,16383);
        col.authored=true;
        col.has_bed=false;
    }
    return col;
}
inline Dictionary query(GammaR4::Session* session,Node3D* root,Vector3 point,uint32_t mask,bool volumes_only){
    Dictionary out;
    if(!Thread::is_main_thread()||!Engine::get_singleton()->is_in_physics_frame()||
       !root||!root->is_inside_world()||!point.is_finite()||!GammaR4::service_ready(session))return out;
    const auto col=sample(volumes_only?nullptr:session,root,point,mask,true);
    if(col.material<0)return out;
    auto local=root->to_local(point);
    local.y=col.surface;
    out["surface"]=root->to_global(local);
    out["material"]=col.material;
    if(col.has_bed||col.authored){
        local.y=col.base;
        out[col.authored?"base":"bed"]=root->to_global(local);
    }
    return out;
}
inline void apply(GammaR4::Session* session,Node3D* root,RigidBody3D* node,double delta){
#ifdef MODULE_JOLT_PHYSICS_ENABLED
    if(!root||!node||!root->is_inside_world()||!node->is_inside_world()||node->is_queued_for_deletion()||
       node->get_world_3d()!=root->get_world_3d()||!Engine::get_singleton()->is_in_physics_frame()||!(delta>0.0))return;
    const auto key=SNAME("gamma_displacement");
    const Vector3 previous=node->get_meta(key,Vector3());
    const Vector3 fluid=root->get_meta(SNAME("gamma_buoyancy"),Vector3(1000,.7f,.25f));
    const auto up=root->get_global_basis().get_column(1);
    Vector3 probe;
    if(fluid.is_finite()&&fluid.x>0&&fluid.x<=5000&&fluid.y>=0&&fluid.y<=10&&fluid.z>=0&&fluid.z<=10&&
       gamma_jolt_water_probe(node->get_rid(),up,probe)){
        const auto mask=uint32_t(int64_t(root->get_meta(SNAME("gamma_water_mask"),int64_t(1)<<30)));
        const auto col=sample(session,root,probe,mask,false);
        if(col.material>=0){
            const Vector3 surface=root->get_global_position()+up*col.surface;
            const Vector2 env(col.surface,fluid.x);
            const bool changed=!previous.x||Vector2(node->get_meta(SNAME("gamma_water_env"),Vector2()))!=env;
            const auto displaced=gamma_jolt_buoyancy(node->get_rid(),surface,up,fluid,float(MIN(delta,.05)),changed);
            if(displaced.x>0){
                node->set_meta(key,Vector3(displaced.x,displaced.y,col.material));
                if(changed)node->set_meta(SNAME("gamma_water_env"),env);
                return;
            }
        }
    }
    if(previous.x){
        node->remove_meta(key);
        node->remove_meta(SNAME("gamma_water_env"));
        if(node->is_sleeping())node->set_sleeping(false);
    }
#endif
}
}
