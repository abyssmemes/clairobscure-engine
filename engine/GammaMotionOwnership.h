#pragma once
#include "GammaBodyOwnership.h"
#include "GammaRigGroups.h"
#include "core/config/engine.h"
#include "GammaCharacterBody3D.h"
#include "scene/resources/3d/capsule_shape_3d.h"
#include "scene/3d/physics/kinematic_collision_3d.h"
#include "scene/3d/physics/joints/pin_joint_3d.h"
#include "scene/3d/physics/joints/hinge_joint_3d.h"
#include "scene/3d/physics/joints/generic_6dof_joint_3d.h"
#include <memory>
#include "modules/modules_enabled.gen.h"
#ifdef MODULE_JOLT_PHYSICS_ENABLED
#include "modules/jolt_physics/jolt_physics_server_3d.h"
#include "modules/jolt_physics/jolt_project_settings.h"
#endif

class GammaMotionOwnership {
    using B=GammaBodyOwnership;
    struct Side { RID collider; Vector3 normal; };
    struct Link {
        Side sides[GammaPlay::Controller::contactCapacity];
        ObjectID root,node,shape;
        GammaPlay::Controller control{};
        Vector3 input;
        bool commanded=false,relocating=false,placed=false;
        Vector3 destination,impulse;
        int applied_stance=-1;
        GammaCharacterBody3D::ContactState contact;
        Vector2 load;
        GammaCharacterBody3D::StepSupport support;
        float jump_speed=5.f,step_height=.32f,ladder_cooldown=0;
        std::shared_ptr<GammaPlay::Rig> rig;
        ObjectID parts[32],joints[32];
        uint32_t live=0,layer=0,mask=0;
    };
    HashMap<int,Link> active;
    Ref<CapsuleShape3D> clearance;
    Array events;
    template<class T> static T *lookup(ObjectID id){
        return Object::cast_to<T>(ObjectDB::get_instance(id));
    }
    static bool usable(Node3D* n,Node3D* root){
        return n&&n->is_inside_world()&&!n->is_queued_for_deletion()&&n->get_world_3d()==root->get_world_3d()&&
            B::valid_pose(n->get_global_transform());
    }
    // Called synchronously by xrGame on the GRE game fiber. Do not mutate
    // scene resources or run user callbacks until control returns to GRE.
    static bool fit_capsule(void* space,unsigned id,unsigned token,unsigned stance,const float* center,const float* size){
        if(!space||!Thread::is_main_thread()||!Engine::get_singleton()->is_in_physics_frame())return false;
        auto* owner=static_cast<GammaMotionOwnership*>(space);
        Link* l=owner->active.getptr(int(id));
        if(!l||l->rig||l->control.token!=token)return false;
        auto* body=lookup<CharacterBody3D>(l->node);
        auto* root=lookup<Node3D>(l->root);
        if(!root||!usable(body,root)||body->get_parent()!=root)return false;
        const Vector3 c=B::read(center),s=B::read(size),old=B::read(l->control.size),base=B::read(l->control.center);
        const real_t r=MIN(s.y,MAX(s.x,s.z))*.5f;
        const real_t prior=MIN(old.y,MAX(old.x,old.z))*.5f;
        if(!c.is_finite()||!s.is_finite()||r<.005f||s.y>32||r>8)return false;
        const real_t top=c.y+s.y*.5f,foot=c.y-s.y*.5f;
        const real_t old_top=base.y+old.y*.5f,old_foot=base.y-old.y*.5f;
        // For a vertical extension of equal radius only the sweep of the
        // old upper hemisphere can hit something new. Ignore floor contact.
        const bool column=Math::is_equal_approx(r,prior)&&Math::is_equal_approx(c.x,base.x)&&
            Math::is_equal_approx(c.z,base.z)&&foot>=old_foot-.001f;
        if(!column||top>old_top+.0001f){
            auto* server=PhysicsServer3D::get_singleton();
            auto* state=server->space_get_direct_state(server->body_get_space(body->get_rid()));
            if(!state)return false;
            auto& capsule=owner->clearance;
            if(capsule.is_null())capsule.instantiate();
            const real_t bottom=column?MAX(foot,old_top-2*r):foot;
            const real_t height=MAX(2*r,top-bottom);
            capsule->set_radius(r);capsule->set_height(height);
            PS3DT::ShapeParameters query;
            query.transform=body->get_global_transform();
            query.transform.origin=query.transform.xform(Vector3(c.x,top-height*.5f,c.z));
            if(auto *world=GammaWorld3D::find_world(body)){
                if(!world->capsule_ready(query.transform,Vector3(),r,height,body->get_safe_margin(),false))return false;
            }
            query.shape_rid=capsule->get_rid();
            query.collision_mask=body->get_collision_mask();
            query.exclude.insert(body->get_rid());
            List<RID> exceptions;
            server->body_get_collision_exceptions(body->get_rid(),&exceptions);
            for(const RID& rid:exceptions)query.exclude.insert(rid);
            PS3DT::ShapeResult hit;
            if(state->intersect_shape(query,&hit,1)>0)return false;
        }
        B::write(l->control.center,c);
        B::write(l->control.size,s);
        l->control.stance=int(stance);
        return true;
    }
    // A path preview is a non-mutating sweep in the same space. No solver
    // substeps, enabling the dormant body, or changing the actual velocity.
    static bool sweep_capsule(void* space,unsigned id,unsigned token,const float* target,float* result){
        if(!space||!Thread::is_main_thread()||!Engine::get_singleton()->is_in_physics_frame())return false;
        auto* l=static_cast<GammaMotionOwnership*>(space)->active.getptr(int(id));
        if(!l||l->rig||l->control.token!=token)return false;
        auto* root=lookup<Node3D>(l->root);
        auto* body=lookup<CharacterBody3D>(l->node);
        if(!root||!usable(body,root)||body->get_parent()!=root)return false;
        const Transform3D pose=body->get_global_transform();
        const Vector3 delta=root->to_global(B::read(target))-pose.origin;
        if(!delta.is_finite()||delta.length_squared()>64.f)return false;
        Ref<KinematicCollision3D> hit;
        hit.instantiate();
        const bool blocked=body->test_move(pose,delta,hit,body->get_safe_margin());
        const Vector3 endpoint=pose.origin+(blocked?hit->get_travel():delta);
        if(!endpoint.is_finite())return false;
        if(auto *world=GammaWorld3D::find_world(body)){
            if(!world->body_ready(body,pose.origin,endpoint,false))return false;
        }
        B::write(result,root->to_local(endpoint));
        return true;
    }
    static bool prepare(CharacterBody3D* body,Link& l){
        auto *collider=lookup<CollisionShape3D>(l.shape);
        if(!collider||collider->get_parent()!=body||collider->is_queued_for_deletion())return false;
        Ref<CapsuleShape3D> capsule=collider->get_shape();
        if(capsule.is_null())return false;
        Vector3 size=B::read(l.control.size);
        const real_t radius=MIN(size.y,MAX(size.x,size.z))*.5f;
        if(!Math::is_equal_approx(capsule->get_height(),size.y)||!Math::is_equal_approx(capsule->get_radius(),radius)){
            capsule->set_radius(radius);
            capsule->set_height(size.y);
        }
        collider->set_position(B::read(l.control.center));
        // Publish only after the real shape has been committed on the host.
        l.applied_stance=l.control.stance;
        return true;
    }
    static bool relocate(GammaR4::Session* session,int id,Link& l,Node3D* root,
            CharacterBody3D* body,const Vector3& destination,const Vector3& velocity){
        auto target=body->get_global_transform();
        target.origin=destination;
        auto next=l.control;
        B::write(next.position,root->to_local(destination));
        if(!destination.is_finite()||body->test_move(target,Vector3(),{},.001f,true))return false;
        if(auto *world=GammaWorld3D::find_world(body)){
            if(!world->body_ready(body,destination,destination,false))return false;
        }
        B::write(next.velocity,velocity);
        if(!GammaR4::controller(session,id,GammaPlay::Relocate,next))return false;
        B::write(next.desired,Vector3());
        next.grounded=next.jump=0;next.hitPower=next.impact=0;
        l.control=next;
        l.ladder_cooldown=0;
        if(!id){
            body->set_meta(SNAME("gamma_ladder_id"),0);
            if(body->has_meta(SNAME("gamma_water")))body->remove_meta(SNAME("gamma_water"));
        }
        l.commanded=false;l.support={};l.contact={};l.placed=true;l.impulse=Vector3();
        body->set_velocity(root->get_global_basis().xform(velocity));
        body->set_global_transform(target);
        if(body->has_meta(SNAME("gamma_material_radiation")))body->remove_meta(SNAME("gamma_material_radiation"));
        body->reset_physics_interpolation();
        return true;
    }
    // Use the same support as the moving capsule. A step may rest on the
    // leading rim for a frame before the origin passes over the tread.
    static int surface_material(CharacterBody3D* body,const Vector3& point,const Vector3& up,RID required){
        if(!Engine::get_singleton()->is_in_physics_frame())return -1;
        auto* server=PhysicsServer3D::get_singleton();
        auto* space=server->space_get_direct_state(server->body_get_space(body->get_rid()));
        if(!space)return -1;
        PS3DT::RayParameters ray;
        ray.from=point+up*.12f;
        ray.to=point-up*.20f;
        ray.collision_mask=body->get_collision_mask();
        ray.exclude.insert(body->get_rid());
        List<RID> exceptions;
        server->body_get_collision_exceptions(body->get_rid(),&exceptions);
        for(const RID& rid:exceptions)ray.exclude.insert(rid);
        PS3DT::RayResult hit;
        if(!space->intersect_ray(ray,hit)||hit.normal.dot(up)<.45f||(required.is_valid()&&hit.rid!=required))return -1;
        Object* floor=ObjectDB::get_instance(hit.collider_id);
        if(!floor)return -1;
        if(hit.face_index>=0&&floor->has_method("gamma_face_flags")){
            const int64_t flags=floor->call("gamma_face_flags",hit.face_index);
            if(flags>=0)return int(flags&0x3fff);
        }
        return mapped_material(floor);
    }
    static int mapped_material(Object* floor){
        if(!floor->has_meta(SNAME("gamma_step_material")))return -1;
        const Variant material=floor->get_meta("gamma_step_material");
        if(material.get_type()!=Variant::INT)return -1;
        const int64_t index=material;
        return index>=0&&index<0x4000?int(index):-1;
    }
    // Keep walls and ceilings independent of footstep selection. Only
    // CFORM needs a short probe to recover the actual triangle index.
    static void collect_surfaces(CharacterBody3D* body,const Vector3& up,Link& link){
        auto& c=link.control;
        // move_and_slide stops reporting walls at rest. Recheck only previous
        // contacts that could have delivered damage, with a millimetre sweep
        // against the same collider. Never replay a cached material or dose.
        Side previous[GammaPlay::Controller::contactCapacity];
        const unsigned count=c.materialRadiation>0&&c.contactCount<=GammaPlay::Controller::contactCapacity?c.contactCount:0;
        for(unsigned i=0;i<count;++i)previous[i]=link.sides[i];
        c.contactCount=0;
        auto record=[&](const PS3DT::MotionCollision& contact){
            if(contact.normal.dot(up)>=.45f||contact.normal.length_squared()<.5f)return;
            auto* object=ObjectDB::get_instance(contact.collider_id);
            if(!object)return;
            const int index=object->has_method(SNAME("gamma_face_flags"))?
                    surface_material(body,contact.position,contact.normal,contact.collider):mapped_material(object);
            if(index<0||index==c.floorMaterial)return;
            for(unsigned n=0;n<c.contactCount;++n)if(c.contactMaterials[n]==index)return;
            link.sides[c.contactCount]={contact.collider,contact.normal};
            c.contactMaterials[c.contactCount++]=index;
        };
        for(int i=0;i<body->get_slide_collision_count();++i){
            const auto hit=body->get_slide_collision(i);
            for(int j=0;j<hit.collision_count;++j){
                record(hit.collisions[j]);
                if(c.contactCount==GammaPlay::Controller::contactCapacity)return;
            }
        }
        for(unsigned i=0;i<count;++i){
            const Side& old=previous[i];
            bool seen=false;
            for(unsigned n=0;n<c.contactCount;++n){
                if(link.sides[n].collider==old.collider&&link.sides[n].normal.dot(old.normal)>.99f){seen=true;break;}
            }
            if(seen)continue;
            PS3DT::MotionParameters query(body->get_global_transform(),-old.normal*.004f,body->get_safe_margin());
            query.max_collisions=4;
            PS3DT::MotionResult hit;
            if(!PhysicsServer3D::get_singleton()->body_test_motion(body->get_rid(),query,&hit))continue;
            for(int j=0;j<hit.collision_count;++j){
                const auto& contact=hit.collisions[j];
                if(contact.collider!=old.collider||contact.normal.dot(old.normal)<.95f)continue;
                record(contact);
                if(c.contactCount==GammaPlay::Controller::contactCapacity)return;
            }
        }
    }
    void report_floor(int id,const Link& l,int previous){
        if(l.rig||previous==l.control.floorMaterial||events.size()>=128)return;
        Dictionary event;
        event["id"]=id;event["floor_material"]=l.control.floorMaterial;
        events.push_back(event);
    }
    // Resolve only intent and centering here. The regular capsule solver
    // still checks the entire swept path against streamed and dynamic bodies.
    static unsigned ladder_velocity(Link& l,Node3D* root,const Vector3& feet,const Vector3& target,
            bool jump,real_t dt,Vector3& velocity,Vector3& kick){
        auto& c=l.control;
        const auto& frame=c.ladder;
        l.ladder_cooldown=MAX(0.f,l.ladder_cooldown-float(dt));
        // At direct spawn, X-Ray has filled the standing AABB but BoxID
        // remains DWORD(-1) until the first explicit stance change.
        if(!frame.id||l.ladder_cooldown>0||c.ballistic||c.stance>0||kick.length_squared()>1.f)return 0;
        const double speed=root->get_meta(SNAME("gamma_ladder_speed"),1.8);
        if(!(speed>0&&speed<=6))return 0;
        const Basis basis=root->get_global_basis();
        const Vector3 up=basis.get_column(1);
        const Vector3 axis=basis.xform(B::read(frame.axis));
        const Vector3 normal=basis.xform(B::read(frame.normal));
        const Vector3 side=axis.cross(normal).normalized();
        const Vector3 offset=feet-root->to_global(B::read(frame.center));
        const real_t height=offset.dot(axis),distance=offset.dot(normal),across=offset.dot(side);
        const real_t radius=.5f*MAX(c.size[0],c.size[2]);
        const bool attached=c.climbing==frame.id;
        const Vector3 input=target.slide(up);
        const real_t forward=-input.dot(normal.slide(up).normalized());
        const real_t strafe=input.dot(side);
        if(Math::abs(across)>frame.halfWidth+(attached?.12f:0.f)||distance<-.025f||
           distance>radius+(attached?.52f:.29f)||height< -frame.halfHeight-.40f||
           height>frame.halfHeight+.30f)return 0;
        if(!attached){
            // Enter only on intentional approach, or backing down from a landing.
            if(jump||Math::abs(forward)<.15f||Math::abs(strafe)>Math::abs(forward)||
               (forward<0&&height<frame.halfHeight-.5f)||(forward>0&&height>=frame.halfHeight+.06f))return 0;
        }else if(jump||Math::abs(strafe)>MAX(.25f,Math::abs(forward)*1.2f)){
            if(jump)kick+=normal.slide(up).normalized()*2.8f+up*3.f;
            l.ladder_cooldown=.30f;
            return 0;
        }
        if((forward<-.05f&&(height<=-frame.halfHeight+.06f||c.grounded))||
           (forward>.05f&&height>=frame.halfHeight+.09f)){
            l.ladder_cooldown=.25f;
            return 0;
        }
        const real_t travel=CLAMP(forward/1.1f,-1.f,1.f)*real_t(speed);
        const Vector3 correction=-side*across+normal*(radius+.045f-distance);
        velocity=axis*travel+correction.limit_length(dt*1.4f)/dt;
        return frame.id;
    }
    // Integrate a critically damped spring around the player's floating
    // draft. This changes velocity only. Jolt resolves obstructions and
    // collisions during the same checked sweep as walking and climbing.
    static Vector3 swim_velocity(const Vector3& before,const Vector3& input,const Vector3& up,
            real_t depth,real_t draft,real_t speed,real_t dt,bool jump){
        const Vector3 lateral=before.slide(up).move_toward(input.slide(up).limit_length(speed),dt*5.f);
        const real_t w=6.f;
        const real_t v=CLAMP(before.dot(up),-4.f,4.f);
        const real_t vertical=(v+w*(w*(depth-draft)-v)*dt)*Math::exp(-w*dt);
        return lateral+up*(jump?MAX(vertical,2.4f):CLAMP(vertical,-3.f,3.f));
    }
    static bool move(GammaR4::Session* session,int id,Link& l,Node3D* root,double dt,bool closing){
        auto *body=lookup<CharacterBody3D>(l.node);
        if(!usable(body,root)||body->get_parent()!=root||!prepare(body,l))return false;
        auto& c=l.control;
        const auto inverse=root->get_global_transform().inverse();
        if(!closing){
            const Basis basis=root->get_global_basis();
            const Vector3 up=basis.get_column(1);
            Vector3 target=l.commanded?l.input:basis.xform(B::read(c.desired));
            const bool flight=c.ballistic!=0;
            const bool grounded=!flight&&!l.placed&&(body->is_on_floor()||c.grounded);
            if(flight)l.support={};
            const Vector3 gravity=body->get_gravity();
            c.gravity=gravity.slide(up).length_squared()<.0001f?-gravity.dot(up):0.f;
            c.stepSeconds=float(dt);
            l.placed=false;
            const bool jump=l.commanded?l.input.y>0:c.jump!=0;
            l.commanded=false;
            const Vector3 feet=body->get_global_transform().xform(B::read(c.center))-up*(c.size[1]*.5f);
            Vector3 dv=(l.impulse/MAX(c.mass,.01f)).limit_length(90.f);
            Vector3 constrained_velocity;
            const unsigned ladder=id==0&&dt>0?ladder_velocity(l,root,feet,target,jump,dt,constrained_velocity,dv):0;
            const real_t depth=c.water.material?MAX(0.f,c.water.surface-inverse.xform(feet).y):0.f;
            const real_t height=c.size[1];
            const real_t draft=height*.74f;
            const bool swim=depth>height*(c.swimming?.54f:.68f)&&!ladder&&!flight&&!c.ignoreGravity;
            if(swim){
                const double speed=root->get_meta(SNAME("gamma_swim_speed"),2.2);
                constrained_velocity=swim_velocity(body->get_velocity(),target,up,depth,draft,
                        speed>0&&speed<=10?real_t(speed):2.2f,dt,jump);
            }else if(depth>0.f&&!ladder&&!flight&&!c.ignoreGravity){
                target*=1.f-.45f*MIN(1.f,depth/draft);
            }
            const bool constrained=ladder||swim;
            const real_t snap=body->get_floor_snap_length();
            if(constrained)body->set_floor_snap_length(0);
            Vector3 incoming;
            c.hitPower=0;
            c.impact=0;
            const bool moved=GammaCharacterBody3D::move_body(incoming,body,feet,target,up,dt,
                    flight?c.airAcceleration:(grounded?38.f:9.f),jump&&!flight&&!c.climbing?l.jump_speed:0,
                    flight?0.f:l.step_height,grounded,l.support,dv,!c.ignoreGravity,constrained?&constrained_velocity:nullptr);
            if(constrained)body->set_floor_snap_length(snap);
            if(!moved){
                c.stepSeconds=0;
                if(body->has_meta(SNAME("gamma_material_radiation")))body->remove_meta(SNAME("gamma_material_radiation"));
                B::write(c.position,inverse.xform(body->get_global_position()));
                B::write(c.velocity,inverse.basis.xform(body->get_velocity()));
                return GammaR4::controller(session,id,GammaPlay::Commit,c);
            }
            if(c.climbing!=ladder)body->set_meta(SNAME("gamma_ladder_id"),int(ladder));
            c.climbing=ladder;
            c.swimming=swim?1:0;
            l.impulse=Vector3();
            c.impact=GammaCharacterBody3D::resolve_contacts(body,l.contact,incoming,c.mass);
            if(c.impact>0)B::write(c.normal,inverse.basis.xform(l.contact.normal));
            c.grounded=body->is_on_floor()||l.support.active();
            const Vector3 current_feet=body->get_global_transform().xform(B::read(c.center))-up*(c.size[1]*.5f);
            if(!id){
                const real_t wet=c.water.material?c.water.surface-inverse.xform(current_feet).y:0.f;
                if(wet>0.f)body->set_meta(SNAME("gamma_water"),Vector3(wet,c.water.material-1,swim?1.f:0.f));
                else if(body->has_meta(SNAME("gamma_water")))body->remove_meta(SNAME("gamma_water"));
            }
            c.floorMaterial=c.grounded?surface_material(body,l.support.active()?l.support.point:current_feet,up,l.support.collider):-1;
            collect_surfaces(body,up,l);
            B::write(c.floorNormal,body->is_on_floor()?inverse.basis.xform(body->get_floor_normal()):Vector3(0,1,0));
        }
        if(!body->get_velocity().is_finite())return false;
        B::write(c.position,inverse.xform(body->get_global_position()));
        B::write(c.velocity,inverse.basis.xform(body->get_velocity()));
        // Physics overlap signals update this character's local contributions.
        // No global area scan, script callback or damage delivery on this path.
        Vector4 rates;
        if(!closing){
            rates=body->get_meta(SNAME("gamma_area_rates"),Vector4());
            if(!rates.is_finite())rates=Vector4();
            for(int i=0;i<4;++i)c.exposure[i]=float(CLAMP(rates[i],0.f,10.f));
        }
        if(!GammaR4::controller(session,id,closing?GammaPlay::Return:GammaPlay::Commit,c))return false;
        if(!closing){
            const auto key=SNAME("gamma_material_radiation");
            if(c.materialRadiation>0)body->set_meta(key,c.materialRadiation);
            else if(body->has_meta(key))body->remove_meta(key);
        }
        return true;
    }
    void apply_hits(int id,Link& l,Node3D* root){
        auto& rig=*l.rig;
        if(!rig.hitMask)return;
        const Basis frame=root->get_global_basis();
        for(unsigned i=0;i<rig.count;++i){
            if(!(rig.hitMask&(1u<<i)))continue;
            auto* body=lookup<RigidBody3D>(l.parts[i]);
            const auto& hit=rig.impacts[i];
            if(!body||body->is_queued_for_deletion()||rig.fixed[i])continue;
            const Vector3 impulse=frame.xform(B::read(hit.impulse));
            const Vector3 torque=frame.xform(B::read(hit.torque));
            if(!impulse.is_finite()||!torque.is_finite())continue;
            if(!impulse.is_zero_approx())body->apply_central_impulse(impulse);
            if(!torque.is_zero_approx())body->apply_torque_impulse(torque);
            if(hit.hits&&events.size()<128){
                Dictionary event;
                event["id"]=id;event["bone_id"]=int(rig.bones[i]);
                event["impulse"]=impulse;event["torque"]=torque;
                event["hits"]=int(hit.hits);
                events.push_back(event);
            }
        }
        rig.hitMask=0;
    }
    // Sample the cached scene joint parameters, including edits made through
    // the inspector. HingeJoint3D stores impulse per tick, while GRE and the
    // checkpoint use torque. Preserve the setting across time-scale changes.
    static bool sample_drive(Joint3D *joint,GammaPlay::Articulation &out){
        if(!joint||joint->is_queued_for_deletion())return false;
        if(out.type==0)return true;
        if(out.type==1){
            using H=HingeJoint3D;
            auto* h=Object::cast_to<H>(joint);
            if(!h)return false;
            out.speed[0]=h->get_param(H::PARAM_MOTOR_TARGET_VELOCITY);
            out.effort[0]=0;
            if(h->get_flag(H::FLAG_ENABLE_MOTOR)){
                const float impulse=h->get_param(H::PARAM_MOTOR_MAX_IMPULSE);
                const Vector2 original=h->get_meta("gamma_motor_limit",Vector2(-1,0));
                if(original.x==impulse)out.effort[0]=original.y;
                else{
                    auto* engine=Engine::get_singleton();
                    double dt=engine->get_effective_time_scale()/engine->get_user_physics_ticks_per_second();
                    if(!(dt>0))return false;
                    out.effort[0]=float(impulse/dt);
                }
            }
        }else{
            using J=Generic6DOFJoint3D;
            auto* g=Object::cast_to<J>(joint);
            if(!g||(out.type!=3&&out.type!=4))return false;
            const bool linear=out.type==4;
            const auto velocity=linear?J::PARAM_LINEAR_MOTOR_TARGET_VELOCITY:J::PARAM_ANGULAR_MOTOR_TARGET_VELOCITY;
            const auto limit=linear?J::PARAM_LINEAR_DRIVE_FORCE_LIMIT:J::PARAM_ANGULAR_DRIVE_TORQUE_LIMIT;
            const auto enabled=linear?J::FLAG_ENABLE_LINEAR_MOTOR:J::FLAG_ENABLE_ANGULAR_MOTOR;
            out.speed[0]=g->get_param_x(velocity);
            out.effort[0]=g->get_flag_x(enabled)?g->get_param_x(limit):0;
            if(linear){
                // Read the current graph-authored limits as well as the motor. A
                // re-created guide must not silently relock after leaving the window.
                const bool constrained=g->get_flag_x(J::FLAG_ENABLE_ANGULAR_LIMIT);
                out.low[1]=constrained?g->get_param_x(J::PARAM_ANGULAR_LOWER_LIMIT):-float(Math::PI);
                out.high[1]=constrained?g->get_param_x(J::PARAM_ANGULAR_UPPER_LIMIT):float(Math::PI);
                if(!Math::is_finite(out.low[1])||!Math::is_finite(out.high[1])||out.low[1]>0||out.high[1]<0||
                   out.low[1]<-float(Math::PI)||out.high[1]>float(Math::PI))return false;
                out.speed[1]=g->get_param_x(J::PARAM_ANGULAR_MOTOR_TARGET_VELOCITY);
                out.effort[1]=g->get_flag_x(J::FLAG_ENABLE_ANGULAR_MOTOR)?g->get_param_x(J::PARAM_ANGULAR_DRIVE_TORQUE_LIMIT):0;
            }else{
                out.speed[1]=g->get_param_y(velocity);
                out.speed[2]=g->get_param_z(velocity);
                out.effort[1]=g->get_flag_y(enabled)?g->get_param_y(limit):0;
                out.effort[2]=g->get_flag_z(enabled)?g->get_param_z(limit):0;
            }
        }
        for(unsigned i=0;i<(out.type==4?2:out.type);++i)
            if(!Math::is_finite(out.speed[i])||!Math::is_finite(out.effort[i])||out.effort[i]<0)return false;
        return true;
    }
    bool project(GammaR4::Session* session,int id,Link& l,Node3D* root,bool closing){
        auto *holder=lookup<Node3D>(l.node);
        if(!usable(holder,root)||holder->get_parent()!=root)return false;
        auto& r=*l.rig;
        const auto inv=root->get_global_transform().inverse();
        const unsigned intact_before=~r.broken;
        Vector2 loads[32];
        for(unsigned j=0;j<r.joints;++j){
            if((r.broken&(1u<<j))||!(l.live&(1u<<r.links[j].a)))continue;
            auto *joint=lookup<Joint3D>(l.joints[j]);
            if(!joint||joint->is_queued_for_deletion()||joint->get_parent()!=holder)return false;
            auto& limit=r.links[j];
            if(r.source!=GammaPlay::RigSource::Shell&&!sample_drive(joint,limit))return false;
            if(!closing&&!r.fracture&&(limit.maxForce>0||limit.maxTorque>0)){
                Vector2 load=joint_load(joint);
                if(load.x<0)return false;
                if((limit.maxForce>0&&load.x>limit.maxForce)||(limit.maxTorque>0&&load.y>limit.maxTorque)){
                    if(r.source==GammaPlay::RigSource::Prop){
                        r.broken|=1u<<j;
                        loads[j]=load;
                    }else{
                        l.load=load;
                        r.fracture=j+1;
                    }
                }
            }
        }
        for(unsigned i=0;i<r.count;++i){
            if(!(l.live&(1u<<i)))continue;
            auto *body=lookup<RigidBody3D>(l.parts[i]);
            if(!usable(body,root)||body->get_parent()!=holder||
               !body->get_linear_velocity().is_finite()||!body->get_angular_velocity().is_finite())return false;
            auto& d=r.parts[i];
            d.sleeping=body->is_sleeping();
            Transform3D t=inv*body->get_global_transform();
            B::write(d.origin,t.origin);
            for(int j=0;j<3;++j)B::write(d.axis+3*j,t.basis.get_column(j));
            B::write(d.linear,inv.basis.xform(body->get_linear_velocity()));
            B::write(d.angular,inv.basis.xform(body->get_angular_velocity()));
        }
        // Keep graph overrides until xrGame actually changes the source drive.
        GammaPlay::Articulation previous[32];
        if(!closing)for(unsigned i=0;i<r.joints;++i)previous[i]=r.links[i];
        if(!GammaR4::rig(session,id,closing?GammaPlay::Return:GammaPlay::Commit,r))return false;
        if(!closing&&!r.fracture){
            // Only remove constraints after xrGame accepted the full pose.
            // Retain the original bodies, momenta, neighbour joints and ID.
            const unsigned split=r.broken&intact_before;
            if(split)for(unsigned j=0;j<r.joints;++j){
                if(!(split&(1u<<j)))continue;
                auto *joint=lookup<Joint3D>(l.joints[j]);
                l.joints[j]=ObjectID();
                if(joint){
                    PhysicsServer3D::get_singleton()->joint_clear(joint->get_rid());
                    joint->queue_free();
                }
                const auto& a=r.links[j];
                for(unsigned part:{a.a,a.b}){
                    if(part>=r.count||r.fixed[part])continue;
                    if(auto *body=lookup<RigidBody3D>(l.parts[part]))body->set_sleeping(false);
                }
                Dictionary event;
                event["id"]=id;event["joint"]=int(j);
                event["force"]=loads[j].x;event["torque"]=loads[j].y;
                events.push_back(event);
            }
            apply_hits(id,l,root);
            for(unsigned i=0;i<r.joints;++i){
                if((r.broken&(1u<<i))||!(l.live&(1u<<r.links[i].a)))continue;
                auto& link=r.links[i];
                for(unsigned axis=0;axis<(link.type==4?2:link.type);++axis){
                    if(previous[i].speed[axis]==link.speed[axis]&&previous[i].effort[axis]==link.effort[axis])continue;
                    if(!apply_channel(lookup<Joint3D>(l.joints[i]),link,axis))return false;
                }
            }
        }
        return true;
    }
    static void discard(GammaR4::Session *session,int id,Link& l,bool cancel){
        if(cancel){
            if(l.rig)GammaR4::rig(session,id,GammaPlay::Cancel,*l.rig);
            else GammaR4::controller(session,id,GammaPlay::Cancel,l.control);
        }
        if(l.rig){
            for(unsigned j=0;j<l.rig->joints;++j){
                if(auto *joint=lookup<Joint3D>(l.joints[j]))joint->queue_free();
            }
            for(unsigned i=0;i<l.rig->count;++i){
                if(auto *b=lookup<RigidBody3D>(l.parts[i])){
                    b->set_collision_layer(0);b->set_collision_mask(0);b->set_freeze_enabled(true);
                    b->queue_free();
                }
            }
        }else if(auto *b=lookup<CharacterBody3D>(l.node)){
            b->set_collision_layer(0);b->set_collision_mask(0);
        }
        if(auto *node=lookup<Node3D>(l.node))node->queue_free();
    }
    static Joint3D *make_joint(const GammaPlay::Articulation& a){
        Basis axes;
        Joint3D *node=nullptr;
        if(a.type==0)node=memnew(PinJoint3D);
        else if(a.type==1){
            const Vector3 z=B::read(a.axis).normalized();
            if(z.is_zero_approx())return nullptr;
            const auto x=(Math::abs(z.y)<.9?Vector3(0,1,0):Vector3(1,0,0)).cross(z).normalized();
            axes.set_column(0,x);axes.set_column(1,z.cross(x));axes.set_column(2,z);
            auto* hinge=memnew(HingeJoint3D);
            hinge->set_param(HingeJoint3D::PARAM_LIMIT_LOWER,a.low[0]);
            hinge->set_param(HingeJoint3D::PARAM_LIMIT_UPPER,a.high[0]);
            hinge->set_flag(HingeJoint3D::FLAG_USE_LIMIT,true);
            node=hinge;
        }else if(a.type==4){
            const Vector3 x=B::read(a.axis).normalized();
            if(x.is_zero_approx())return nullptr;
            const Vector3 y=(Math::abs(x.y)<.9?Vector3(0,1,0):Vector3(0,0,1)).cross(x).normalized();
            axes.set_column(0,x);axes.set_column(1,y);axes.set_column(2,x.cross(y));
            auto* guide=memnew(Generic6DOFJoint3D);
            if(!set_guide(guide,a.low[0],a.high[0],a.low[1],a.high[1])){memdelete(guide);return nullptr;}
            node=guide;
        }else if(a.type==3){
            Vector3 x=B::read(a.axis).normalized(),z=B::read(a.axis+6).normalized();
            Vector3 y=z.cross(x).normalized();
            if(y.is_zero_approx())return nullptr;
            axes.set_column(0,x);axes.set_column(1,y);axes.set_column(2,x.cross(y));
            using Joint=Generic6DOFJoint3D;
            auto *joint=memnew(Joint);
            joint->set_flag_x(Joint::FLAG_ENABLE_LINEAR_LIMIT,true);
            joint->set_flag_x(Joint::FLAG_ENABLE_ANGULAR_LIMIT,true);
            joint->set_param_x(Joint::PARAM_ANGULAR_LOWER_LIMIT,a.low[0]);
            joint->set_param_x(Joint::PARAM_ANGULAR_UPPER_LIMIT,a.high[0]);
            joint->set_flag_y(Joint::FLAG_ENABLE_LINEAR_LIMIT,true);
            joint->set_flag_y(Joint::FLAG_ENABLE_ANGULAR_LIMIT,true);
            joint->set_param_y(Joint::PARAM_ANGULAR_LOWER_LIMIT,a.low[1]);
            joint->set_param_y(Joint::PARAM_ANGULAR_UPPER_LIMIT,a.high[1]);
            joint->set_flag_z(Joint::FLAG_ENABLE_LINEAR_LIMIT,true);
            joint->set_flag_z(Joint::FLAG_ENABLE_ANGULAR_LIMIT,true);
            joint->set_param_z(Joint::PARAM_ANGULAR_LOWER_LIMIT,a.low[2]);
            joint->set_param_z(Joint::PARAM_ANGULAR_UPPER_LIMIT,a.high[2]);
            node=joint;
        }else return nullptr;
        node->set_exclude_nodes_from_collision(true);
        node->set_transform(Transform3D(axes,B::read(a.anchor)));
        for(unsigned i=0;i<(a.type==4?2:a.type);++i){
            // HingeJoint3D defaults to 1 rad/s even with the motor disabled.
            // Restore explicit zero commands just like active ones.
            if(!apply_channel(node,a,i)){
                memdelete(node);return nullptr;
            }
        }
        return node;
    }
    // Guide slots 0/1 are metres/radians on the same local X axis.
    static bool apply_channel(Joint3D* joint,const GammaPlay::Articulation& a,unsigned slot){
        const bool guide=a.type==4;
        if(guide&&slot==1&&a.low[1]==a.high[1])return true;
        return set_drive(joint,guide?0:slot,a.speed[slot],a.effort[slot],guide&&slot==0);
    }
public:
    static bool set_guide(Generic6DOFJoint3D* g,float low,float high,float twist_low,float twist_high){
        if(!Thread::is_main_thread()||!g||g->is_queued_for_deletion()||
           !Math::is_finite(low)||!Math::is_finite(high)||
           !Math::is_finite(twist_low)||!Math::is_finite(twist_high)||
           twist_low<-float(Math::PI)||twist_high>float(Math::PI)||twist_low>0||twist_high<0)return false;
        using J=Generic6DOFJoint3D;
        g->set_meta("gamma_guide",true);
        g->set_param_x(J::PARAM_LINEAR_LOWER_LIMIT,low);
        g->set_param_x(J::PARAM_LINEAR_UPPER_LIMIT,high);
        g->set_flag_x(J::FLAG_ENABLE_LINEAR_LIMIT,low<=high);
        for(auto param:{J::PARAM_LINEAR_LOWER_LIMIT,J::PARAM_LINEAR_UPPER_LIMIT}){
            g->set_param_y(param,0);g->set_param_z(param,0);
        }
        g->set_flag_y(J::FLAG_ENABLE_LINEAR_LIMIT,true);
        g->set_flag_z(J::FLAG_ENABLE_LINEAR_LIMIT,true);
        g->set_param_x(J::PARAM_ANGULAR_LOWER_LIMIT,twist_low);
        g->set_param_x(J::PARAM_ANGULAR_UPPER_LIMIT,twist_high);
        for(auto param:{J::PARAM_ANGULAR_LOWER_LIMIT,J::PARAM_ANGULAR_UPPER_LIMIT}){
            g->set_param_y(param,0);g->set_param_z(param,0);
        }
        if(twist_low==twist_high)set_drive(g,0,0,0,false);
        g->set_flag_x(J::FLAG_ENABLE_ANGULAR_LIMIT,twist_high-twist_low<float(Math::TAU)-.0001f);
        g->set_flag_y(J::FLAG_ENABLE_ANGULAR_LIMIT,true);
        g->set_flag_z(J::FLAG_ENABLE_ANGULAR_LIMIT,true);
        return true;
    }
    static bool set_drive(Joint3D* joint,int axis,float speed,float effort,bool linear){
        if(!Thread::is_main_thread()||!joint||joint->is_queued_for_deletion()||axis<0||axis>2||
           !Math::is_finite(speed)||!Math::is_finite(effort)||effort<0)return false;
        if(auto* hinge=Object::cast_to<HingeJoint3D>(joint)){
            if(linear||axis!=0)return false;
            auto* engine=Engine::get_singleton();
            const double dt=engine->get_effective_time_scale()/engine->get_user_physics_ticks_per_second();
            if((effort>0&&!(dt>0))||!Math::is_finite(float(dt*effort)))return false;
            hinge->set_param(HingeJoint3D::PARAM_MOTOR_TARGET_VELOCITY,speed);
            const float impulse=float(effort*dt);
            hinge->set_param(HingeJoint3D::PARAM_MOTOR_MAX_IMPULSE,impulse);
            hinge->set_meta("gamma_motor_limit",Vector2(impulse,effort));
            hinge->set_flag(HingeJoint3D::FLAG_ENABLE_MOTOR,effort>0);
            return true;
        }
        using J=Generic6DOFJoint3D;
        auto* g=Object::cast_to<J>(joint);
        if(!g)return false;
        if(g->has_meta("gamma_guide")){
            if(axis!=0)return false;
            if(!linear&&effort>0&&g->get_flag_x(J::FLAG_ENABLE_ANGULAR_LIMIT)&&
               g->get_param_x(J::PARAM_ANGULAR_LOWER_LIMIT)==g->get_param_x(J::PARAM_ANGULAR_UPPER_LIMIT))return false;
        }
        const auto velocity=linear?J::PARAM_LINEAR_MOTOR_TARGET_VELOCITY:J::PARAM_ANGULAR_MOTOR_TARGET_VELOCITY;
        const auto limit=linear?J::PARAM_LINEAR_DRIVE_FORCE_LIMIT:J::PARAM_ANGULAR_DRIVE_TORQUE_LIMIT;
        const auto enabled=linear?J::FLAG_ENABLE_LINEAR_MOTOR:J::FLAG_ENABLE_ANGULAR_MOTOR;
        if(axis==0){g->set_param_x(velocity,speed);g->set_param_x(limit,effort);g->set_flag_x(enabled,effort>0);}
        if(axis==1){g->set_param_y(velocity,speed);g->set_param_y(limit,effort);g->set_flag_y(enabled,effort>0);}
        if(axis==2){g->set_param_z(velocity,speed);g->set_param_z(limit,effort);g->set_flag_z(enabled,effort>0);}
        return true;
    }
    static Dictionary drive_state(Joint3D* joint){
        Dictionary result;
        if(!Thread::is_main_thread()||!joint)return result;
        GammaPlay::Articulation a{};
        if(Object::cast_to<HingeJoint3D>(joint))a.type=1;
        else if(Object::cast_to<Generic6DOFJoint3D>(joint))a.type=joint->has_meta("gamma_guide")?4:3;
        else return result;
        if(!sample_drive(joint,a))return result;
        result["motor_speeds"]=B::read(a.speed);
        result["motor_limits"]=B::read(a.effort);
        return result;
    }
    // Only query solver data on the synchronized physics tick.
    static Vector2 joint_load(Joint3D* joint){
#ifdef MODULE_JOLT_PHYSICS_ENABLED
        if(!Thread::is_main_thread()||!Engine::get_singleton()->is_in_physics_frame()||
           !joint||!joint->is_inside_tree()||joint->is_queued_for_deletion())return Vector2(-1,-1);
        auto* s=JoltPhysicsServer3D::get_singleton();
        RID rid=joint->get_rid();
        if(!s||!rid.is_valid()||!s->get_joint(rid))return Vector2(-1,-1);
        switch(s->joint_get_type(rid)){
            case PS3DE::JOINT_TYPE_PIN:return Vector2(s->pin_joint_get_applied_force(rid),0);
            case PS3DE::JOINT_TYPE_HINGE:return Vector2(s->hinge_joint_get_applied_force(rid),s->hinge_joint_get_applied_torque(rid));
            case PS3DE::JOINT_TYPE_6DOF:return Vector2(s->generic_6dof_joint_get_applied_force(rid),s->generic_6dof_joint_get_applied_torque(rid));
            case PS3DE::JOINT_TYPE_CONE_TWIST:return Vector2(s->cone_twist_joint_get_applied_force(rid),s->cone_twist_joint_get_applied_torque(rid));
            case PS3DE::JOINT_TYPE_SLIDER:return Vector2(s->slider_joint_get_applied_force(rid),s->slider_joint_get_applied_torque(rid));
            default:break;
        }
#endif
        return Vector2(-1,-1);
    }
    bool set_step_height(int id,float meters){
        Link* l=active.getptr(id);
        if(!l||l->rig||!(meters>=0&&meters<=.6f))return false;
        l->step_height=meters;
        return true;
    }
    bool set_damage_scale(int id,float value){
        Link* l=active.getptr(id);
        if(!l||l->rig||!(value>=0&&value<=1))return false;
        l->control.damageScale=value;
        return true;
    }
    Array take_events(){
        Array result=events;
        events=Array();
        return result;
    }
    Node3D* get(int id) const{
        const Link* l=active.getptr(id);
        return l?lookup<Node3D>(l->node):nullptr;
    }
    bool set_break_limits(GammaR4::Session *session,int id,int index,float force,float torque){
        if(!Thread::is_main_thread()||id<=0||id>=65535||index<0||index>=32||
           !Math::is_finite(force)||!Math::is_finite(torque)||force<0||torque<0)return false;
        auto *l=active.getptr(id);
        if(l&&(!l->rig||l->rig->source!=GammaPlay::RigSource::Prop||unsigned(index)>=l->rig->joints||
           (l->rig->broken&(1u<<index))||
           ((l->live&(1u<<l->rig->links[index].a))&&!lookup<Joint3D>(l->joints[index]))))return false;
        auto edit=std::make_unique<GammaPlay::Rig>();
        edit->token=l?l->rig->token:0;
        edit->editJoint=unsigned(index);
        edit->links[index].maxForce=force;
        edit->links[index].maxTorque=torque;
        if(!GammaR4::rig(session,id,GammaPlay::ConfigureBreak,*edit))return false;
        if(l){
            l->rig->links[index].maxForce=force;
            l->rig->links[index].maxTorque=torque;
        }
        return true;
    }
    Dictionary inspect(GammaR4::Session *session,int id,bool rig) const{
        Dictionary out;
        if(id<0||id>=65535||!Thread::is_main_thread())return out;
        if(!rig){
            GammaPlay::Controller c{};
            if(!GammaR4::controller(session,id,GammaPlay::Inspect,c))return out;
            out["size"]=B::read(c.size);out["center"]=B::read(c.center);
            out["position"]=B::read(c.position);out["velocity"]=B::read(c.velocity);
            out["grounded"]=bool(c.grounded);
            if(id==0)out["pending_jolt"]=GammaR4::controller(session,id,GammaPlay::PlayerPending,c);
            out["mass"]=c.mass;out["min_crash_speed"]=c.minimum;out["max_crash_speed"]=c.maximum;
        }else{
            auto r=std::make_unique<GammaPlay::Rig>();
            if(!GammaR4::rig(session,id,GammaPlay::Inspect,*r))return out;
            PackedInt32Array bones,types,fixed,parents,children;
            out["native_prop"]=r->source==GammaPlay::RigSource::Prop;
            out["native_ragdoll"]=r->source==GammaPlay::RigSource::Ragdoll;
            out["active"]=r->token!=0;
            const auto *adopted=active.getptr(id);
            PackedInt32Array resident;
            if(adopted&&adopted->rig&&adopted->rig->token==r->token)
                for(unsigned i=0;i<r->count&&i<32;++i)if(adopted->live&(1u<<i))resident.push_back(r->bones[i]);
            out["resident_bones"]=resident;
            GammaPlay::RigGroups groups;
            unsigned supports=0;
            if(r->count>32)return Dictionary();
            for(unsigned i=0;i<r->count;++i)if(r->fixed[i]){
                fixed.push_back(r->bones[i]);
                supports|=1u<<i;
            }
            if(!groups.build(r->parts,r->count,r->links,r->joints,supports,r->broken))return Dictionary();
            PackedInt32Array roots,anchored;
            PackedFloat64Array masses;
            for(unsigned i=0;i<r->count;++i){
                roots.push_back(r->bones[groups.root[i]]);
                masses.push_back(groups.mass[groups.root[i]]);
                if(groups.anchored(i))anchored.push_back(r->bones[i]);
            }
            out["component_roots"]=roots;
            out["component_masses"]=masses;
            out["anchored_bones"]=anchored;
            for(unsigned i=0;i<r->joints;++i){
                const auto &link=r->links[i];
                parents.push_back(int(r->bones[link.a]));
                children.push_back(link.b==GammaPlay::worldAnchor?-1:int(r->bones[link.b]));
            }
            out["fixed_bones"]=fixed;
            out["joint_parents"]=parents;
            out["joint_children"]=children;
            Array poses;
            PackedInt32Array sleeping;
            PackedVector3Array linear,angular;
            double total_mass=0.0;
            for(unsigned i=0;i<r->count;++i){
                const auto& d=r->parts[i];
                total_mass+=d.mass;
                bones.push_back(r->bones[i]);
                poses.push_back(B::pose(d));
                linear.push_back(B::read(d.linear));
                angular.push_back(B::read(d.angular));
                if(d.sleeping)sleeping.push_back(r->bones[i]);
            }
            out["total_mass"]=total_mass;
            out["bone_poses"]=poses;
            out["bone_linear_velocities"]=linear;
            out["bone_angular_velocities"]=angular;
            out["sleeping_bones"]=sleeping;
            for(unsigned i=0;i<r->joints;++i)types.push_back(r->links[i].type);
            PackedVector2Array limits;
            for(unsigned i=0;i<r->joints;++i)limits.push_back(Vector2(r->links[i].maxForce,r->links[i].maxTorque));
            PackedVector3Array speeds,efforts,low,high;
            for(unsigned i=0;i<r->joints;++i){
                const auto& a=r->links[i];
                speeds.push_back(B::read(a.speed));efforts.push_back(B::read(a.effort));
                low.push_back(B::read(a.low));high.push_back(B::read(a.high));
            }
            out["motor_speeds"]=speeds;out["motor_limits"]=efforts;
            out["joint_lower"]=low;out["joint_upper"]=high;
            PackedInt32Array severed;
            for(unsigned i=0;i<r->joints;++i)if(r->broken&(1u<<i))severed.push_back(i);
            out["broken_joints"]=severed;
            out["break_limits"]=limits;
            out["bones"]=bones;out["joints"]=types;out["position"]=B::read(r->parts[0].origin);
        }
        return out;
    }
private:
    static uint32_t select_parts(const Link& l,const Vector3& eye,float radius,const AABB& bounds,int held){
        const auto& r=*l.rig;
        if(!r.count||r.count>32)return 0;
        if(!radius||!r.broken||r.source!=GammaPlay::RigSource::Prop)
            return r.count==32?UINT32_MAX:(1u<<r.count)-1;
        GammaPlay::RigGroups groups;
        if(!groups.build(r.parts,r.count,r.links,r.joints,0,r.broken))return 0;
        // Never cut a live constraint at the window edge. One nearby part
        // admits its island, but every part must still have static coverage.
        unsigned wanted=0,outside=0,selected=0;
        for(unsigned i=0;i<r.count;++i){
            const auto pos=B::read(r.parts[i].origin);
            const unsigned group=1u<<groups.root[i];
            const float range=radius+((l.live&(1u<<i))?2.f:0.f);
            if(pos.distance_squared_to(eye)<range*range||int(r.bones[i])==held)wanted|=group;
            if(!bounds.has_point(pos))outside|=group;
        }
        for(unsigned i=0;i<r.count;++i)
            if((wanted&~outside)&(1u<<groups.root[i]))selected|=1u<<i;
        return selected;
    }
    static bool create_parts(int id,Link& l,Node3D *root,Node3D *holder,unsigned add){
        auto& r=*l.rig;
        const bool has_rest=r.source!=GammaPlay::RigSource::Shell;
        for(unsigned i=0;i<r.count;++i){
            if(!(add&(1u<<i)))continue;
            auto* body=B::make_part(id,r.parts[i],l.layer,l.mask);
            l.parts[i]=body->get_instance_id();
            body->set_name("Bone_"+String::num_int64(r.bones[i]));
            body->set_meta("bone_id",int(r.bones[i]));
            if(has_rest)body->set_transform(B::pose(r.rest[i]));
            body->set_freeze_enabled(r.fixed[i]!=0);
            holder->add_child(body);
        }
        for(unsigned j=0;j<r.joints;++j){
            if((r.broken&(1u<<j))||!(add&(1u<<r.links[j].a)))continue;
            auto& a=r.links[j];
            auto* joint=make_joint(a);
            if(!joint)return false;
            joint->set_name("Joint_"+String::num_int64(j));
            l.joints[j]=joint->get_instance_id();
            auto* first=lookup<RigidBody3D>(l.parts[a.a]);
            joint->set_node_a(NodePath(String("../")+String(first->get_name())));
            joint->set_meta("gamma_frame_a",first->get_transform().inverse()*joint->get_transform());
            if(a.b!=GammaPlay::worldAnchor){
                auto* second=lookup<RigidBody3D>(l.parts[a.b]);
                joint->set_node_b(NodePath(String("../")+String(second->get_name())));
                joint->set_meta("gamma_frame_b",second->get_transform().inverse()*joint->get_transform());
            }
            holder->add_child(joint);
        }
        if(!holder->get_parent())root->add_child(holder,false,Node::INTERNAL_MODE_BACK);
#ifdef MODULE_JOLT_PHYSICS_ENABLED
        // A chain attached to the world can pull the top link away from
        // its anchor during self-contact. Raise the iteration floor only
        // for its connected solver island, leaving the scene defaults alone.
        if((add&1u)&&r.source==GammaPlay::RigSource::Prop&&r.joints>1&&r.links[0].b==GammaPlay::worldAnchor){
            auto* server=JoltPhysicsServer3D::get_singleton();
            auto* anchor=lookup<Joint3D>(l.joints[0]);
            if(server&&anchor&&server->get_joint(anchor->get_rid())){
                const RID rid=anchor->get_rid();
                if(JoltProjectSettings::simulation_velocity_steps<20)server->joint_set_solver_velocity_iterations(rid,20);
                if(JoltProjectSettings::simulation_position_steps<10)server->joint_set_solver_position_iterations(rid,10);
            }
        }
#endif
        for(unsigned i=0;i<r.count;++i){
            if(!(add&(1u<<i)))continue;
            auto *body=lookup<RigidBody3D>(l.parts[i]);
            if(!body)return false;
            // Joint3D has now captured the two rest frames during POST_ENTER_TREE.
            // Return the bodies to their live pose before the first solver step.
            if(has_rest){
                body->set_transform(B::pose(r.parts[i]));
                body->reset_physics_interpolation();
            }
            if(r.fixed[i])continue;
            body->set_linear_velocity(root->get_global_basis().xform(B::read(r.parts[i].linear)));
            body->set_angular_velocity(root->get_global_basis().xform(B::read(r.parts[i].angular)));
            if(has_rest&&r.parts[i].sleeping)body->set_sleeping(true);
        }
        l.live|=add;
        return true;
    }
    static void park_parts(Link& l,Node3D* holder,unsigned remove){
        auto& r=*l.rig;
        // The last committed pose remains in the rig. Remove constraints
        // before their bodies and vacate the bone paths in this same tick.
        for(unsigned j=0;j<r.joints;++j){
            if((r.broken&(1u<<j))||!(remove&(1u<<r.links[j].a)))continue;
            if(auto *joint=lookup<Joint3D>(l.joints[j])){
                joint->queue_free();
                holder->remove_child(joint);
            }
            l.joints[j]=ObjectID();
        }
        for(unsigned i=0;i<r.count;++i){
            if(!(remove&(1u<<i)))continue;
            if(auto *body=lookup<RigidBody3D>(l.parts[i])){
                body->queue_free();
                holder->remove_child(body);
            }
            l.parts[i]=ObjectID();
        }
        l.live&=~remove;
    }
public:
    // -1 keeps the normal whole-object policy. Zero retires the last island.
    int stream_fragments(int id,Vector3 eye,float radius,AABB bounds,int held){
        if(!Thread::is_main_thread()||!eye.is_finite()||!(radius>0&&radius<=12)||!bounds.is_finite())return 0;
        auto* l=active.getptr(id);
        if(!l||!l->rig||!l->rig->broken||l->rig->source!=GammaPlay::RigSource::Prop)return -1;
        auto *root=lookup<Node3D>(l->root);
        auto *holder=lookup<Node3D>(l->node);
        if(!root||!usable(holder,root)||holder->get_parent()!=root)return 0;
        const unsigned selected=select_parts(*l,eye,radius,bounds,held);
        if(!selected)return 0;
        if(selected==l->live)return 1;
        const unsigned add=selected&~l->live;
        if(add&&!create_parts(id,*l,root,holder,add))return 0;
        park_parts(*l,holder,l->live&~selected);
        return 1;
    }
    Node3D *take(GammaR4::Session* session,int id,Node3D* root,bool rig,uint32_t layer,uint32_t mask,
                 Vector3 eye,float radius,AABB bounds,int held){
        if(!eye.is_finite()||!(radius>=0&&radius<=12)||!bounds.is_finite())return nullptr;
        if(!Thread::is_main_thread()||id<0||id>=65535||!root||!root->is_inside_world()||
           !usable(root,root)||active.has(id)||active.size()>=64)return nullptr;
        Link l;
        l.root=root->get_instance_id();
        if(rig){
            l.rig=std::make_shared<GammaPlay::Rig>();
            auto& r=*l.rig;
            if(!GammaR4::rig(session,id,GammaPlay::Acquire,r))return nullptr;
            auto* holder=memnew(Node3D);
            l.node=holder->get_instance_id();
            holder->set_name("Rig_"+String::num_int64(id));
            holder->set_meta("alife_id",id);
            if(r.source==GammaPlay::RigSource::Prop)holder->set_meta("native_prop",true);
            if(r.source==GammaPlay::RigSource::Ragdoll)holder->set_meta("native_ragdoll",true);
            holder->set_meta("root_bone",int(r.bones[0]));
            l.layer=layer;l.mask=mask;
            const auto selected=select_parts(l,eye,radius,bounds,held);
            if(!selected||!create_parts(id,l,root,holder,selected)){
                GammaR4::rig(session,id,GammaPlay::Cancel,r);
                memdelete(holder);return nullptr;
            }
            apply_hits(id,l,root);
        }else{
            auto& c=l.control;
            c.space=this;c.fit=fit_capsule;c.sweep=sweep_capsule;
            if(!GammaR4::controller(session,id,GammaPlay::Acquire,c))return nullptr;
            auto *body=memnew(CharacterBody3D);
            l.node=body->get_instance_id();
            body->set_name("Character_"+String::num_int64(id));
            body->set_meta("alife_id",id);
            body->set_position(B::read(c.position));
            body->set("up_direction",root->get_global_basis().get_column(1));
            body->set_floor_snap_length(.15f);
            body->set_collision_layer(layer);body->set_collision_mask(mask);
            auto *shape=memnew(CollisionShape3D);
            Ref<CapsuleShape3D> capsule;
            capsule.instantiate();
            shape->set_shape(capsule);
            l.shape=shape->get_instance_id();
            body->add_child(shape);
            prepare(body,l);
            body->set_velocity(root->get_global_basis().xform(B::read(c.velocity)));
            root->add_child(body,false,Node::INTERNAL_MODE_BACK);
        }
        auto *node=lookup<Node3D>(l.node);
        if(!node||node->get_parent()!=root){discard(session,id,l,true);return nullptr;}
        active.insert(id,l);
        return node;
    }
    Dictionary sweep_character(int id,const Vector3& destination){
        Dictionary out;
        if(!Thread::is_main_thread()||!destination.is_finite())return out;
        const auto* l=active.getptr(id);
        if(!l||l->rig)return out;
        auto* root=lookup<Node3D>(l->root);
        if(!root||!root->is_inside_world())return out;
        float goal[3],reached[3];
        B::write(goal,root->to_local(destination));
        if(!sweep_capsule(this,id,l->control.token,goal,reached))return out;
        const Vector3 point=root->to_global(B::read(reached));
        out["position"]=point;
        out["clear"]=point.distance_squared_to(destination)<=.002f*.002f;
        return out;
    }
    int player_grip() const{
        const auto* l=active.getptr(0);
        return l&&!l->rig?l->control.grabTarget:-1;
    }
    int player_grip_bone() const{
        const auto* l=active.getptr(0);
        return l&&!l->rig&&l->control.grabTarget>=0?l->control.grabBone:-1;
    }
    bool set_player_grip(GammaR4::Session* session,int target,int bone=-1){
        if(!Thread::is_main_thread()||target< -1||target==0||target>=65535||bone< -1||bone>=65535)return false;
        auto* l=active.getptr(0);
        if(!l||l->rig)return false;
        auto state=l->control;
        state.grabTarget=target;
        state.grabBone=bone;
        if(!GammaR4::controller(session,0,GammaPlay::Grip,state))return false;
        l->control.grabTarget=target;
        l->control.grabBone=state.grabBone;
        return true;
    }
    int character_gravity(int id) const{
        const auto* l=active.getptr(id);
        return l&&!l->rig?int(!l->control.ignoreGravity):-1;
    }
    bool set_character_gravity(GammaR4::Session* session,int id,bool enabled){
        if(!Thread::is_main_thread())return false;
        auto* l=active.getptr(id);
        if(!l||l->rig)return false;
        auto state=l->control;
        state.ignoreGravity=!enabled;
        if(!GammaR4::controller(session,id,GammaPlay::Gravity,state))return false;
        l->control.ignoreGravity=state.ignoreGravity;
        return true;
    }
    int floor_material(int id) const{
        const auto* l=active.getptr(id);
        return l&&!l->rig?l->control.floorMaterial:-1;
    }
    int player_stance() const{
        const auto* l=active.getptr(0);
        return l&&!l->rig?l->applied_stance:-1;
    }
    bool set_player_stance(GammaR4::Session* session,int stance){
        if(!Thread::is_main_thread()||stance < -1||stance>2)return false;
        const auto* l=active.getptr(0);
        if(!l||l->rig)return false;
        auto request=l->control;
        request.stance=stance;
        return GammaR4::controller(session,0,GammaPlay::RequestStance,request);
    }
    bool apply_impulse(int id,const Vector3& impulse){
        if(!Thread::is_main_thread()||!impulse.is_finite()||impulse.is_zero_approx())return false;
        auto* l=active.getptr(id);
        if(!l||l->rig||l->relocating||!(l->control.mass>0)||
            impulse.length_squared()>1.e8f||(l->impulse+impulse).length_squared()>1.e8f)return false;
        l->impulse+=impulse;
        return true;
    }
    bool request_relocation(int id,const Vector3& destination){
        if(!Thread::is_main_thread()||!destination.is_finite())return false;
        auto* l=active.getptr(id);
        if(!l||l->rig||l->relocating)return false;
        l->destination=destination;l->relocating=true;
        return true;
    }
    bool command(int id,Vector3 velocity,bool jump,float speed){
        auto* l=active.getptr(id);
        if(!l||l->rig||!velocity.is_finite()||velocity.length_squared()>10000||!(speed>0&&speed<=25))return false;
        l->commanded=true;l->input=velocity;l->input.y=jump?1:0;l->jump_speed=speed;return true;
    }
    bool release(GammaR4::Session* session,int id){
        Link* l=active.getptr(id);
        if(!l||!GammaR4::service_ready(session))return false;
        auto* root=lookup<Node3D>(l->root);
        bool ok=root&&root->is_inside_world()&&B::valid_pose(root->get_global_transform())&&
            (l->rig?project(session,id,*l,root,true):move(session,id,*l,root,0,true));
        discard(session,id,*l,!ok);
        active.erase(id);
        return ok;
    }
    void sync(GammaR4::Session *session,double delta,bool closing){
        if(active.is_empty()||(!closing&&!GammaR4::service_ready(session)))return;
        LocalVector<int> ids;
        for(auto& pair:active)ids.push_back(pair.key);
        for(int id:ids){
            auto* l=active.getptr(id);
            if(!l)continue;
            auto* root=lookup<Node3D>(l->root);
            const bool valid=root&&root->is_inside_world()&&B::valid_pose(root->get_global_transform());
            const int previous_floor=l->control.floorMaterial;
            if(!closing&&!l->rig){
                GammaPlay::Controller requested{};
                requested.token=l->control.token;
                const bool scripted=GammaR4::controller(session,id,GammaPlay::ReadRelocation,requested);
                l->control.ignoreGravity=requested.ignoreGravity;
                l->control.ballistic=requested.ballistic;
                l->control.ladder=requested.ladder;
                l->control.water=requested.water;
                // The host samples authored water volumes in the same Jolt space
                // immediately before step(). Higher overlapping surfaces win.
                if(!id&&valid&&root->has_meta(SNAME("gamma_liquid_column"))){
                    const Vector2 column=root->get_meta(SNAME("gamma_liquid_column"));
                    if(column.is_finite()&&column.y>=0&&column.y<16384&&
                       (!requested.water.material||column.x>requested.water.surface)){
                        l->control.water.surface=column.x;
                        l->control.water.material=unsigned(column.y)+1;
                    }
                }
                l->control.airAcceleration=requested.airAcceleration;
                if(valid)l->impulse+=root->get_global_basis().xform(B::read(requested.kick));
                auto* body=lookup<CharacterBody3D>(l->node);
                const Vector3 velocity=requested.overrideVelocity?B::read(requested.velocity):Vector3();
                if(scripted||l->relocating){
                    // A graph request queued after the previous game tick takes precedence.
                    const Vector3 target=l->relocating?l->destination:
                        (valid?root->to_global(B::read(requested.position)):Vector3());
                    const bool graph=l->relocating;
                    l->relocating=false;
                    const bool accepted=valid&&usable(body,root)&&body->get_parent()==root&&prepare(body,*l)&&
                        relocate(session,id,*l,root,body,target,graph?Vector3():velocity);
                    Dictionary event;
                    event["id"]=id;event["destination"]=target;event["accepted"]=accepted;
                    events.push_back(event);
                    if(accepted){report_floor(id,*l,previous_floor);continue;}
                }else if(requested.overrideVelocity&&valid&&usable(body,root)&&velocity.is_finite()){
                    body->set_velocity(root->get_global_basis().xform(velocity));
                    if(velocity.y>0)l->support={};
                }
            }
            bool ok=valid&&
                (l->rig?project(session,id,*l,root,closing):move(session,id,*l,root,delta,closing));
            if(ok&&!closing&&l->rig&&!l->rig->fracture){
                for(unsigned part=0;part<l->rig->count;++part){
                    if((l->live&(1u<<part))&&!l->rig->fixed[part])GammaBuoyancy::apply(session,root,lookup<RigidBody3D>(l->parts[part]),delta);
                }
            }
            if(ok&&!closing)report_floor(id,*l,previous_floor);
            const bool broken=ok&&l->rig&&l->rig->fracture;
            if(ok&&!closing&&events.size()<128&&(broken||(!l->rig&&l->control.impact>=.5f))){
                Dictionary event;
                event["id"]=id;
                if(broken){
                    event["joint"]=int(l->rig->fracture-1);
                    event["force"]=l->load.x;event["torque"]=l->load.y;
                }else{
                    event["speed"]=l->control.impact;event["power"]=l->control.hitPower;
                    event["normal"]=l->contact.normal;event["point"]=l->contact.point;
                }
                events.push_back(event);
            }
            if(!ok||closing||broken){
                discard(session,id,*l,!ok);
                active.erase(id);
            }
        }
    }
};
