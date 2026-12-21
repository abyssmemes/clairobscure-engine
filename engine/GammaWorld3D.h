#pragma once
#include <algorithm>
#include "core/config/engine.h"
#include "core/templates/local_vector.h"
#include "core/io/resource_loader.h"
#include "core/io/compression.h"
#include "core/io/file_access.h"
#include "core/crypto/crypto_core.h"
#include "core/object/worker_thread_pool.h"
#include "core/io/marshalls.h"
#include "core/os/os.h"
#include "core/object/callable_mp.h"
#include "scene/3d/camera_3d.h"
#include "scene/3d/physics/character_body_3d.h"
#include "scene/3d/physics/rigid_body_3d.h"
#include "scene/main/viewport.h"
#include "scene/resources/3d/world_3d.h"
#include "scene/resources/3d/capsule_shape_3d.h"
#include "scene/resources/3d/box_shape_3d.h"
#include "servers/physics_3d/direct_states/physics_direct_space_state_3d.h"
#include "scene/resources/packed_scene.h"
#include "GammaBallistics.h"
#ifdef WINDOWS_ENABLED
#include "GammaLevelResource.h"
#endif

// The registry never owns a second transform, collision body or render proxy.
// Keys survive an unload, instance IDs are valid only for live scene nodes.
class GammaWorld3D : public Node3D {
    GDCLASS(GammaWorld3D, Node3D);
    HashMap<StringName, ObjectID> objects;
    HashMap<ObjectID, StringName> reverse;
    HashSet<ObjectID> regions;
    NodePath observer_path;
    Vector3 last, predicted;
    ObjectID previous;
    uint64_t tick = UINT64_MAX;
    int remaining = 0;
    int budget = 2;
    int retire_limit = 2, load_limit = 8;
    // Soft limit between indivisible scene/physics commits. Reading and
    // cancellation still progress when there is no time left to install.
    uint64_t stream_budget_us=1500,stream_last_us=0,stream_peak_us=0,stream_overruns=0;
    uint64_t stream_installs=0,stream_retires=0,stream_deferrals=0;
    bool install_first=false;
    // A local box plus a round radius. For a capsule the box degenerates
    // into the segment between its hemisphere centres. Project directly
    // into each region's axes so rotating the atlas never shrinks coverage.
    struct Sweep {
        Basis basis;
        Vector3 half;
        real_t radius=0, margin=0;
        Vector3 extent(const Basis &inverse) const {
            const Basis m=inverse*basis;
            Vector3 size;
            for(int i=0;i<3;i++)
                size[i]=m[i].abs().dot(half)+radius*m[i].length()+margin*inverse[i].length();
            return size;
        }
    };
    bool sweep_ready(const Vector3 &from,const Vector3 &to,bool projectile,const Sweep *shape,bool callbacks) const;
    enum StreamPriority {Discard, Retire, Inside, Near, Ahead, Keep};
    struct RegionWork {
        ObjectID id;
        int priority;
        real_t distance;
        StringName collision;
        bool busy=false;
        bool operator<(const RegionWork &b) const {
            if(priority!=b.priority)return priority<b.priority;
            if(distance!=b.distance)return distance<b.distance;
            if(collision.is_empty()!=b.collision.is_empty())return !collision.is_empty();
            if(id!=b.id)return id<b.id;
            return StringName::AlphCompare()(collision,b.collision);
        }
    };
    LocalVector<RegionWork> work;
    void stream_regions();
    double ahead = 1.0;
    GammaBallistics ballistics;
#ifdef WINDOWS_ENABLED
    struct Window {
        Ref<GammaXRayLevel> data;
        Vector2i cell;
        bool populated;
        bool contains(const Vector3 &p) const {
            return p.x >= (real_t(cell.x)-1)*32 && p.x < (real_t(cell.x)+2)*32 &&
                   p.z >= (real_t(cell.y)-1)*32 && p.z < (real_t(cell.y)+2)*32;
        }
    };
    HashMap<ObjectID,Window> windows;
    struct Zone {
        AABB bounds;
        ObjectID body;
    };
    // Keep authored bounds registered even while the CFORM worker has no
    // body. Windows and bodies are owned by the atlas, with no extra shape.
    using Zones=HashMap<StringName,Zone>;
    HashMap<ObjectID,Zones> atlases;
    ObjectID gathering;
    LocalVector<ObjectID> atlas_ids;
    // Called only during the read-only planning pass. No signal or worker
    // launch until submissions from every atlas and scene have been sorted.
    void queue_collision(Node3D *atlas,const StringName &key,Vector3 point,bool wanted,bool near_now,bool busy){
        if(!atlas||atlas->get_instance_id()!=gathering||!point.is_finite())return;
        const auto *areas=atlases.getptr(gathering);
        const auto *zone=areas?areas->getptr(key):nullptr;
        if(!zone)return;
        const AABB &box=zone->bounds;
        const Vector3 closest=point.clamp(box.position,box.get_end());
        const real_t distance=atlas->get_global_basis().xform(closest-point).length_squared();
        const int priority=!wanted?Retire:box.has_point(point)?Inside:near_now?Near:Ahead;
        work.push_back(RegionWork{gathering,priority,wanted?distance:-distance,key,busy});
    }
#endif

protected:
    bool has_streams() const{
#ifdef WINDOWS_ENABLED
        if(!atlases.is_empty())return true;
#endif
        return !regions.is_empty();
    }
    static void _bind_methods() {
#ifdef WINDOWS_ENABLED
        ClassDB::bind_method(D_METHOD("_queue_collision","atlas","region","point","wanted","near_now","busy"),
                &GammaWorld3D::queue_collision);
        ClassDB::bind_method(D_METHOD("set_collision_atlas","atlas","areas"),&GammaWorld3D::set_collision_atlas);
        ClassDB::bind_method(D_METHOD("set_level_window","body","reader","cell","region","populated"),
                &GammaWorld3D::set_level_window,DEFVAL(StringName()),DEFVAL(true));
#endif
        ClassDB::bind_method(D_METHOD("launch_round","origin","velocities","profile","source"),&GammaWorld3D::launch_round,DEFVAL(Variant()));
        ClassDB::bind_method(D_METHOD("projectile_count"),&GammaWorld3D::projectile_count);
        ADD_SIGNAL(MethodInfo("projectile_hit", PropertyInfo(Variant::DICTIONARY,"event")));
        ADD_SIGNAL(MethodInfo("projectile_expired", PropertyInfo(Variant::DICTIONARY,"event")));
        ClassDB::bind_static_method("GammaWorld3D",D_METHOD("find_world","node"),&GammaWorld3D::find_world);
        ClassDB::bind_method(D_METHOD("ray_query","from","to","mask"),&GammaWorld3D::ray_query,DEFVAL(UINT32_MAX));
        ClassDB::bind_method(D_METHOD("is_collision_path_ready","from","to"),&GammaWorld3D::is_collision_path_ready);
        ClassDB::bind_method(D_METHOD("is_body_segment_ready","body","from","to"),&GammaWorld3D::is_body_segment_ready);
        ClassDB::bind_method(D_METHOD("is_body_path_ready","body","destination"),&GammaWorld3D::is_body_path_ready);
        ClassDB::bind_method(D_METHOD("is_capsule_path_ready","from","to","radius","height"),&GammaWorld3D::is_capsule_path_ready);
        ClassDB::bind_method(D_METHOD("is_space_ready","point"),&GammaWorld3D::is_space_ready);
        ClassDB::bind_method(D_METHOD("checkpoint_region_pages"),&GammaWorld3D::checkpoint_region_pages);
        ClassDB::bind_method(D_METHOD("_commit_region_pages","before","after"),&GammaWorld3D::commit_region_pages);
        ClassDB::bind_method(D_METHOD("snapshot_region_pages"),&GammaWorld3D::snapshot_region_pages);
        ClassDB::bind_method(D_METHOD("snapshot_regions"),&GammaWorld3D::snapshot_regions);
        ClassDB::bind_method(D_METHOD("can_restore_regions","snapshot"),&GammaWorld3D::can_restore_regions);
        ClassDB::bind_method(D_METHOD("restore_regions","snapshot"),&GammaWorld3D::restore_regions);
        ClassDB::bind_method(D_METHOD("reset_regions"),&GammaWorld3D::reset_regions);
        ClassDB::bind_method(D_METHOD("set_observer_path","path"), &GammaWorld3D::set_observer_path);
        ClassDB::bind_method(D_METHOD("get_observer_path"), &GammaWorld3D::get_observer_path);
        ClassDB::bind_method(D_METHOD("get_observer"), &GammaWorld3D::get_observer);
        ClassDB::bind_method(D_METHOD("set_lookahead","seconds"), &GammaWorld3D::set_lookahead);
        ClassDB::bind_method(D_METHOD("get_lookahead"), &GammaWorld3D::get_lookahead);
        ClassDB::bind_method(D_METHOD("set_activation_budget","count"), &GammaWorld3D::set_activation_budget);
        ClassDB::bind_method(D_METHOD("get_activation_budget"), &GammaWorld3D::get_activation_budget);
        ClassDB::bind_method(D_METHOD("track_entity","key","node"), &GammaWorld3D::track_entity);
        ClassDB::bind_method(D_METHOD("release_entity","key","node"), &GammaWorld3D::release_entity);
        ClassDB::bind_method(D_METHOD("get_entity","key"), &GammaWorld3D::get_entity);
        ClassDB::bind_method(D_METHOD("identify","node"), &GammaWorld3D::identify);
        ADD_PROPERTY(PropertyInfo(Variant::NODE_PATH,"observer_path",PROPERTY_HINT_NODE_PATH_VALID_TYPES,"Node3D"),"set_observer_path","get_observer_path");
        ADD_PROPERTY(PropertyInfo(Variant::FLOAT,"lookahead",PROPERTY_HINT_RANGE,"0,5,0.05,suffix:s"),"set_lookahead","get_lookahead");
        ClassDB::bind_method(D_METHOD("set_retirement_budget","count"),&GammaWorld3D::set_retirement_budget);
        ClassDB::bind_method(D_METHOD("get_retirement_budget"),&GammaWorld3D::get_retirement_budget);
        ClassDB::bind_method(D_METHOD("set_streaming_budget_ms","milliseconds"),&GammaWorld3D::set_streaming_budget_ms);
        ClassDB::bind_method(D_METHOD("get_streaming_budget_ms"),&GammaWorld3D::get_streaming_budget_ms);
        ClassDB::bind_method(D_METHOD("get_streaming_stats"),&GammaWorld3D::get_streaming_stats);
        ADD_PROPERTY(PropertyInfo(Variant::FLOAT,"streaming_budget_ms",PROPERTY_HINT_RANGE,"0,16,0.05,suffix:ms"),"set_streaming_budget_ms","get_streaming_budget_ms");
        ClassDB::bind_method(D_METHOD("set_streaming_limit","count"),&GammaWorld3D::set_streaming_limit);
        ClassDB::bind_method(D_METHOD("get_streaming_limit"),&GammaWorld3D::get_streaming_limit);
        ADD_PROPERTY(PropertyInfo(Variant::INT,"streaming_limit",PROPERTY_HINT_RANGE,"1,64"),"set_streaming_limit","get_streaming_limit");
        ADD_PROPERTY(PropertyInfo(Variant::INT,"retirement_budget",PROPERTY_HINT_RANGE,"1,32"),"set_retirement_budget","get_retirement_budget");
        ADD_PROPERTY(PropertyInfo(Variant::INT,"activation_budget",PROPERTY_HINT_RANGE,"1,32"),"set_activation_budget","get_activation_budget");
        ADD_SIGNAL(MethodInfo("entity_entered",PropertyInfo(Variant::STRING_NAME,"key"),PropertyInfo(Variant::OBJECT,"node",PROPERTY_HINT_NODE_TYPE,"Node3D")));
        ADD_SIGNAL(MethodInfo("entity_left",PropertyInfo(Variant::STRING_NAME,"key")));
    }
    void _notification(int what) {
        if (what==NOTIFICATION_INTERNAL_PHYSICS_PROCESS) {
            if(ballistics.count())ballistics.step(*this,get_physics_process_delta_time());
            // Flush after all node physics callbacks, before SceneTree drains
            // its deletion queue. Use the observer's pose from this same tick.
            if(has_streams()&&!Engine::get_singleton()->is_editor_hint())
                callable_mp(this,&GammaWorld3D::stream_regions).call_deferred();
            else if(!ballistics.count())set_physics_process_internal(false);
        }
        if (what==NOTIFICATION_EXIT_TREE) {
            ballistics.clear();
#ifdef WINDOWS_ENABLED
            windows.clear();atlases.clear();
#endif
            objects.clear();reverse.clear();previous=ObjectID();tick=UINT64_MAX;
        }
    }

public:
    Dictionary snapshot_regions() const;
    Dictionary snapshot_region_pages() const;
    Dictionary checkpoint_region_pages() const{return capture_regions(true,true);}
    void commit_region_pages(const Dictionary &before,const Dictionary &after);
    Dictionary capture_regions(bool pages,bool defer=false) const;
    bool can_restore_regions(const Dictionary &snapshot) const;
    bool restore_regions(const Dictionary &snapshot);
    void reset_regions();
    void add_region(ObjectID id){
        regions.insert(id);
        if(!Engine::get_singleton()->is_editor_hint())set_physics_process_internal(true);
    }
    void remove_region(ObjectID id){regions.erase(id);}
    bool has_streamed_collision() const {return has_streams();}
    bool path_ready(const Vector3 &from,const Vector3 &to,bool projectile) const{
        return sweep_ready(from,to,projectile,nullptr,true);
    }
    bool capsule_ready(const Transform3D &center,Vector3 motion,real_t radius,real_t height,real_t margin,bool callbacks) const{
        if(!center.is_finite()||!Math::is_finite(radius)||!Math::is_finite(height)||radius<=0||height<radius*2)return false;
        const Sweep capsule{center.basis,Vector3(0,height*.5f-radius,0),radius,margin};
        return sweep_ready(center.origin,center.origin+motion,false,&capsule,callbacks);
    }
    bool is_capsule_path_ready(Vector3 from,Vector3 to,real_t radius,real_t height) const{
        return capsule_ready(Transform3D(Basis(),from+Vector3(0,height*.5f,0)),to-from,radius,height,0,true);
    }
    // Use actual enabled shapes, including local offsets and posture changes.
    // xrGame previews run on its fiber and must never call project scripts.
    bool body_ready(CharacterBody3D *body,Vector3 from,Vector3 to,bool callbacks=true) const{
        if(!body||!body->is_inside_world()||body->is_queued_for_deletion()||body->get_world_3d()!=get_world_3d()||
                !from.is_finite()||!to.is_finite())return false;
        if(!has_streams())return true;
        const Basis basis=body->get_global_basis();
        List<uint32_t> owners;
        body->get_shape_owners(&owners);
        bool tested=false;
        for(uint32_t owner:owners){
            if(body->is_shape_owner_disabled(owner))continue;
            const Transform3D relative=body->shape_owner_get_transform(owner);
            const Vector3 offset=basis.xform(relative.origin);
            for(int i=0;i<body->shape_owner_get_shape_count(owner);++i){
                const Ref<Shape3D> shape=body->shape_owner_get_shape(owner,i);
                if(shape.is_null())continue;
                Sweep bound;
                bound.basis=basis*relative.basis;
                bound.margin=body->get_safe_margin();
                if(auto *capsule=Object::cast_to<CapsuleShape3D>(shape.ptr())){
                    bound.radius=capsule->get_radius();
                    bound.half.y=MAX(real_t(0),capsule->get_height()*.5f-bound.radius);
                }else if(auto *box=Object::cast_to<BoxShape3D>(shape.ptr())){
                    bound.half=box->get_size()*.5f;
                }else{
                    bound.radius=shape->get_enclosing_radius();
                }
                if(!sweep_ready(from+offset,to+offset,false,&bound,callbacks))return false;
                tested=true;
            }
        }
        return tested||sweep_ready(from,to,false,nullptr,callbacks);
    }
    bool is_body_segment_ready(CharacterBody3D *body,Vector3 from,Vector3 to) const{
        return body_ready(body,from,to);
    }
    bool is_body_path_ready(CharacterBody3D *body,Vector3 destination) const{
        return body&&body->is_inside_world()&&body_ready(body,body->get_global_position(),destination);
    }
    bool is_space_ready(Vector3 point) const{return path_ready(point,point,false);}
    bool is_collision_path_ready(Vector3 from,Vector3 to) const{return path_ready(from,to,false);}
    static GammaWorld3D *find_world(Node *node){
        for(Node *p=node;p;p=p->get_parent())if(auto *world=Object::cast_to<GammaWorld3D>(p))return world;
        return nullptr;
    }
#ifdef WINDOWS_ENABLED
    bool set_collision_atlas(Node3D *atlas,const Dictionary &areas){
        if(!atlas)return false;
        const ObjectID id=atlas->get_instance_id();
        if(areas.is_empty()){atlases.erase(id);return true;}
        if(find_world(atlas)!=this||!atlas->is_inside_world()||atlas->get_world_3d()!=get_world_3d()||
                areas.size()>256)return false;
        Zones next;
        for(const KeyValue<Variant,Variant> &pair:areas){
            if((pair.key.get_type()!=Variant::STRING_NAME&&pair.key.get_type()!=Variant::STRING)||
                    pair.value.get_type()!=Variant::AABB)return false;
            const StringName key=pair.key;
            const AABB box=pair.value;
            if(key==StringName()||next.has(key)||!box.is_finite()||!box.has_volume())return false;
            next.insert(key,Zone{box,ObjectID()});
        }
        atlases.insert(id,std::move(next));
        if(!Engine::get_singleton()->is_editor_hint())set_physics_process_internal(true);
        return true;
    }
    void set_level_window(CollisionObject3D *body,const Ref<GammaXRayLevel> &reader,Vector2i cell,
            const StringName &region=StringName(),bool populated=true) {
        if(!body)return;
        const ObjectID id=body->get_instance_id();
        if(reader.is_null()){windows.erase(id);return;}
        if(find_world(body)!=this)return;
        if(region!=StringName()){
            auto *areas=atlases.getptr(body->get_parent()->get_instance_id());
            auto *area=areas?areas->getptr(region):nullptr;
            if(!area)return;
            area->body=id;
        }
        windows.insert(id,Window{reader,cell,populated});
    }
#endif
    // Merge contacts by actual segment distance. The local mesh remains
    // authoritative inside the 3x3 window and all dynamic bodies use Jolt.
    bool intersect(PhysicsDirectSpaceState3D *space, const PS3DT::RayParameters &query,
            PS3DT::RayResult &result, int64_t &flags, int64_t &source_face) const {
        bool hit = space->intersect_ray(query,result);
#ifdef WINDOWS_ENABLED
        for (const auto &pair : windows) {
            auto *body = Object::cast_to<CollisionObject3D>(ObjectDB::get_instance(pair.key));
            if (!body || !body->is_inside_world() || body->is_queued_for_deletion() ||
                    !(body->get_collision_layer() & query.collision_mask) ||
                    query.exclude.has(body->get_rid()) || body->get_world_3d()!=get_world_3d()) continue;
            const Transform3D pose = body->get_global_transform();
            if (Math::is_zero_approx(pose.basis.determinant())) continue;
            const auto inverse = pose.affine_inverse();
            const auto a = inverse.xform(query.from);
            const auto b = inverse.xform(hit ? result.position : query.to);
            if (pair.value.contains(a) && pair.value.contains(b)) continue;
            GammaCore::LevelContact contact;
            if (!pair.value.data->trace(a,b,contact) || (hit && contact.fraction>=.999999f)) continue;
            result.position=pose.xform(a.lerp(b,contact.fraction));
            result.normal=inverse.basis.transposed().xform(Vector3(contact.normal[0],contact.normal[1],contact.normal[2])).normalized();
            result.collider_id=pair.key;
            result.rid=body->get_rid();
            result.shape=0;
            result.face_index=-1;
            flags=contact.flags;
            source_face=contact.face;
            hit=true;
        }
#endif
        return hit;
    }

    static void describe_static(Dictionary &result,int64_t flags,int64_t source_face) {
        result["source_face"]=source_face;
        if (flags>=0) {
            result["material"]=flags&0x3fff;
            result["sector"]=(flags>>16)&0xffff;
        }
    }
    int projectile_count() const { return ballistics.count(); }
    int64_t launch_round(Vector3 origin, const PackedVector3Array &velocities, const Dictionary &profile, CollisionObject3D *source) {
        if (!is_inside_world() || Engine::get_singleton()->is_editor_hint() || !is_space_ready(origin) ||
                (source && (!source->is_inside_world() || source->get_world_3d()!=get_world_3d()))) return 0;
        int64_t id=ballistics.launch(origin,velocities,profile,source,identify(source));
        if (id) set_physics_process_internal(true);
        return id;
    }
    Dictionary ray_query(Vector3 from,Vector3 to,uint32_t mask) const {
        Dictionary result;
        if (!is_inside_world()||!from.is_finite()||!to.is_finite()||from==to||!Engine::get_singleton()->is_in_physics_frame())return result;
        auto *space=get_world_3d()->get_direct_space_state();
        PS3DT::RayParameters query;
        query.from=from;query.to=to;query.collision_mask=mask;
        PS3DT::RayResult hit;
        int64_t flags=-1,source_face=-1;
        if(!space||!intersect(space,query,hit,flags,source_face))return result;
        Node *collider=Object::cast_to<Node>(ObjectDB::get_instance(hit.collider_id));
        result["position"]=hit.position;result["normal"]=hit.normal;
        result["face"]=hit.face_index;
        describe_contact(result,collider,hit.face_index);
        describe_static(result,flags,source_face);
        return result;
    }
    void describe_contact(Dictionary &result, Node *collider, int face) const {
        result["key"]=identify(collider);
        result["collider"]=collider;
        result["material"]=-1;result["sector"]=-1;
        if(collider && face>=0 && collider->has_method("gamma_face_flags")){
            int64_t flags=collider->call("gamma_face_flags",face);
            if(flags>=0){
                result["material"]=flags&0x3fff;
                result["sector"]=(flags>>16)&0xffff;
            }
        }
    }
    NodePath get_observer_path() const { return observer_path; }
    void set_observer_path(const NodePath &path) { observer_path=path;previous=ObjectID(); }
    Node3D *get_observer() const {
        if (!is_inside_tree()) return nullptr;
        Node3D *n=observer_path.is_empty()? get_viewport()->get_camera_3d(): Object::cast_to<Node3D>(get_node_or_null(observer_path));
        return n && n->is_inside_world() && n->get_world_3d()==get_world_3d() ? n : nullptr;
    }
    void set_lookahead(double seconds) { if (std::isfinite(seconds)) ahead=CLAMP(seconds,0.0,5.0); }
    double get_lookahead() const {return ahead;}
    void set_retirement_budget(int count){retire_limit=CLAMP(count,1,32);}
    int get_retirement_budget() const{return retire_limit;}
    void set_streaming_budget_ms(double ms){
        if(std::isfinite(ms))stream_budget_us=uint64_t(CLAMP(ms,0.0,16.0)*1000.0+.5);
    }
    double get_streaming_budget_ms() const{return double(stream_budget_us)*.001;}
    Dictionary get_streaming_stats() const{
        Dictionary result;
        result["last_us"]=int64_t(stream_last_us);result["peak_us"]=int64_t(stream_peak_us);
        result["overruns"]=int64_t(stream_overruns);result["deferrals"]=int64_t(stream_deferrals);
        result["installs"]=int64_t(stream_installs);result["retirements"]=int64_t(stream_retires);
        return result;
    }
    void set_streaming_limit(int count){load_limit=CLAMP(count,1,64);}
    int get_streaming_limit() const{return load_limit;}
    void set_activation_budget(int count) {budget=CLAMP(count,1,32);}
    int get_activation_budget() const {return budget;}
    void sample(Node3D *focus,Vector3 &now,Vector3 &future) {
        const uint64_t frame=Engine::get_singleton()->get_physics_frames();
        now=focus->get_global_position();
        if (tick!=frame) {
            const double dt=get_physics_process_delta_time();
            predicted=now;
            if (tick+1==frame && previous==focus->get_instance_id() && dt>0 && now.distance_squared_to(last)<64)
                predicted+=((now-last)*(ahead/dt)).limit_length(64);
            previous=focus->get_instance_id();last=now;tick=frame;remaining=budget;
        }
        future=predicted;
    }
    bool reserve_activation(){if (remaining<=0) return false;--remaining;return true;}
    Node3D *get_entity(const StringName &key) const {
        const ObjectID *id=objects.getptr(key);
        Node3D *n=id?Object::cast_to<Node3D>(ObjectDB::get_instance(*id)):nullptr;
        return n && n->is_inside_world() && !n->is_queued_for_deletion() && is_ancestor_of(n) && n->get_world_3d()==get_world_3d()?n:nullptr;
    }
    StringName identify(Node *n) const {
        for (;n && n!=this;n=n->get_parent()) {
            const StringName *key=reverse.getptr(n->get_instance_id());
            if (key && get_entity(*key)==n) return *key;
        }
        return {};
    }
    bool release_entity(const StringName &key,Node3D *n) {
        const ObjectID *id=objects.getptr(key);
        if (!id || !n || *id!=n->get_instance_id())return false;
        Callable exit=callable_mp(this,&GammaWorld3D::entity_exit).bind(key,*id);
        if (n->is_connected("tree_exiting",exit))n->disconnect("tree_exiting",exit);
        entity_exit(key,*id);
        return true;
    }
    void entity_exit(StringName key,ObjectID id) {
        const ObjectID *found=objects.getptr(key);
        if (!found || *found!=id)return;
        objects.erase(key);reverse.erase(id);
        emit_signal("entity_left",key);
    }
    bool track_entity(const StringName &key,Node3D *n) {
        if (key==StringName() || !n || !is_inside_world() || !n->is_inside_world() ||
            !is_ancestor_of(n) || n->get_world_3d()!=get_world_3d() || n->is_queued_for_deletion())return false;
        const ObjectID id=n->get_instance_id();
        if (objects.has(key))return objects[key]==id;
        if (reverse.has(id))return false;
        if (n->connect("tree_exiting",callable_mp(this,&GammaWorld3D::entity_exit).bind(key,id),CONNECT_ONE_SHOT)!=OK)return false;
        objects.insert(key,id);reverse.insert(id,key);
        emit_signal("entity_entered",key,n);
        return true;
    }
};

class GammaRegion3D : public Node3D {
    GDCLASS(GammaRegion3D,Node3D);
    StringName key;
    String path,loading;
    AABB bounds=AABB(Vector3(-32,-16,-32),Vector3(64,32,64));
    double radius=64,retention=16;
    bool failed=false;
    ObjectID live;
    struct Costs {
        uint64_t create=0,defaults=0,restore=0,attach=0,sync=0,capture=0,encode=0,detach=0;
    } costs;
    Dictionary state;
    // Only the main thread touches Nodes. A page contains value types and
    // relative paths, so its dictionary conversion can run off the game loop.
    struct RegionPoses {
        struct Motion {
            Vector3 linear,angular;
            bool sleeping=false,has_linear=true,has_angular=true,has_sleep=true;
        };
        struct Pose {
            NodePath key;
            Transform3D transform;
            int motion=-1;
        };
        LocalVector<Pose> poses;
        LocalVector<Motion> motions;
        Dictionary spawns;

        void capture(Node *node,const Vector<StringName> &names={}){
            if(node->is_in_group(SNAME("gamma_persistent"))){
                if(auto *n=Object::cast_to<Node3D>(node)){
                    Pose p{names.is_empty()?NodePath("."):NodePath(names,false),n->get_transform()};
                    if(auto *b=Object::cast_to<RigidBody3D>(n)){
                        p.motion=int(motions.size());
                        motions.push_back(Motion{b->get_linear_velocity(),b->get_angular_velocity(),b->is_sleeping()});
                    }
                    poses.push_back(std::move(p));
                }
            }
            const int count=node->get_child_count(false);
            for(int i=0;i<count;++i){
                Node *child=node->get_child(i,false);
                Vector<StringName> child_names=names;
                child_names.push_back(child->get_name());
                capture(child,child_names);
            }
        }
        Dictionary objects() const{
            Dictionary result;
            for(const auto &p:poses){
                Dictionary entry;
                entry["transform"]=p.transform;
                if(p.motion>=0){
                    const auto &m=motions[p.motion];
                    if(m.has_linear)entry["linear"]=m.linear;
                    if(m.has_angular)entry["angular"]=m.angular;
                    if(m.has_sleep)entry["sleeping"]=m.sleeping;
                }
                result[p.key]=entry;
            }
            for(const Variant &relative:spawns.keys()){
                Dictionary entry=result.get(relative,Dictionary());
                entry["spawn"]=spawns[relative];
                result[relative]=entry;
            }
            return result;
        }
        void decode(const Dictionary &objects){
            poses.reserve(objects.size());
            for(const Variant &relative:objects.keys()){
                const Dictionary entry=objects[relative];
                if(entry.has("spawn"))spawns[relative]=Dictionary(entry["spawn"]).duplicate();
                if(!entry.has("transform"))continue;
                Pose p{relative,entry["transform"]};
                Motion m;
                m.has_linear=entry.has("linear");
                m.has_angular=entry.has("angular");
                m.has_sleep=entry.has("sleeping");
                if(m.has_linear||m.has_angular||m.has_sleep){
                    if(m.has_linear)m.linear=entry["linear"];
                    if(m.has_angular)m.angular=entry["angular"];
                    if(m.has_sleep)m.sleeping=entry["sleeping"];
                    p.motion=int(motions.size());
                    motions.push_back(m);
                }
                poses.push_back(std::move(p));
            }
        }
        void apply_one(Node *root,const Pose &p,bool entered,LocalVector<uint32_t> *sync,uint32_t index) const{
            auto *n=Object::cast_to<Node3D>(root->get_node_or_null(p.key));
            if(!n||!n->is_in_group(SNAME("gamma_persistent")))return;
            const bool changed=!entered&&n->get_transform()!=p.transform;
            if(changed)n->set_transform(p.transform);
            if(sync&&(changed||p.motion>=0))sync->push_back(index);
            if(n->is_inside_tree()){
                n->force_update_transform();
                n->reset_physics_interpolation();
            }
            if(p.motion>=0){
                if(auto *b=Object::cast_to<RigidBody3D>(n)){
                    const auto &m=motions[p.motion];
                    if(m.has_linear)b->set_linear_velocity(m.linear);
                    if(m.has_angular)b->set_angular_velocity(m.angular);
                    if(m.has_sleep)b->set_sleeping(m.sleeping);
                }
            }
        }
        void apply(Node *root,LocalVector<uint32_t> *sync=nullptr) const{
            for(uint32_t i=0;i<poses.size();++i)apply_one(root,poses[i],false,sync,i);
        }
    } initial;
    // Keys are relative to the packed scene root, never to the generated
    // instance name. Keep only encoded keys once the region goes cold.
    Dictionary spawn_bindings;
    HashSet<ObjectID> content_holds;
    static bool valid_spawn(const Dictionary &record){
        if(record.size()!=4||record.get("identity",Variant()).get_type()!=Variant::INT||
           int64_t(record["identity"])<INT64_C(4294967296)||
           record.get("activating",Variant()).get_type()!=Variant::BOOL)return false;
        for(const char *field:{"section","level"}){
            const Variant value=record.get(field,Variant());
            if(value.get_type()!=Variant::STRING||String(value).length()>63||
               !String(value).is_valid_ascii_identifier())return false;
        }
        return true;
    }
    // Unloaded regions retain only encoded values. Packed arrays are shared
    // copy-on-write with the checkpoint worker, never with live scene nodes.
    PackedByteArray frozen;
    static bool unpack(const PackedByteArray &bytes,Dictionary &out) {
        if(bytes.is_empty()||bytes.size()>64*1024*1024)return false;
        Variant value;
        int consumed=0;
        if(decode_variant(value,bytes.ptr(),int(bytes.size()),&consumed,false)!=OK||
           consumed!=bytes.size()||value.get_type()!=Variant::DICTIONARY)return false;
        out=value;
        return true;
    }
    static PackedByteArray pack(const Dictionary &objects) {
        PackedByteArray data;
        int size=0;
        if(encode_variant(objects,nullptr,size)!=OK||size<=0||size>64*1024*1024||
           data.resize(size)!=OK)return PackedByteArray();
        if(encode_variant(objects,data.ptrw(),size)!=OK||size!=data.size())return PackedByteArray();
        return data;
    }
    // Version 3 checkpoints retain a verified index entry, not the contents
    // of a distant scene. Jobs never read the scene tree or write node state.
    struct DiskPage {
        String directory,digest;
        int raw=0,stored=0;
        bool parse(const Dictionary &entry){
            if(entry.get("directory",Variant()).get_type()!=Variant::STRING||
               entry.get("digest",Variant()).get_type()!=Variant::STRING||
               entry.get("raw",Variant()).get_type()!=Variant::INT||
               entry.get("stored",Variant()).get_type()!=Variant::INT)return false;
            directory=entry["directory"];digest=entry["digest"];
            const int64_t r=entry["raw"],s=entry["stored"];
            if(r<1||r>64*1024*1024||s<1||s>r||digest.length()!=64||
               !digest.is_valid_hex_number(false)||digest.to_lower()!=digest||
               !directory.begins_with("user://gre_")||!directory.ends_with(".sav.pages")||
               !directory.trim_prefix("user://").trim_suffix(".sav.pages").is_valid_ascii_identifier())return false;
            for(int i=0;i<64;i++)if(!((digest[i]>='0'&&digest[i]<='9')||(digest[i]>='a'&&digest[i]<='f')))return false;
            raw=int(r);stored=int(s);
            return true;
        }
        PackedByteArray read() const{
            auto f=FileAccess::open(directory.path_join(digest+".grb"),FileAccess::READ);
            if(f.is_null()||f->get_length()!=uint64_t(stored))return {};
            PackedByteArray blob=f->get_buffer(int64_t(stored));
            unsigned char hash[32];
            if(blob.size()!=stored||CryptoCore::sha256(blob.ptr(),stored,hash)!=OK||
               String::hex_encode_buffer(hash,32)!=digest)return {};
            if(stored==raw)return blob;
            PackedByteArray data;
            if(data.resize(raw)!=OK||Compression::decompress(data.ptrw(),raw,blob.ptr(),stored,Compression::MODE_ZSTD)!=raw)return {};
            return data;
        }
    };
    Dictionary disk;
    struct PageWrite {
        RegionPoses captured;
        PackedByteArray encoded;
        Dictionary overflow;
        uint64_t elapsed=0;
        static void run(void *ptr){
            auto &job=*static_cast<PageWrite*>(ptr);
            auto *clock=OS::get_singleton();
            const auto start=clock->get_ticks_usec();
            {
                Dictionary objects=job.captured.objects();
                job.encoded=pack(objects);
                if(job.encoded.is_empty())job.overflow=objects;
                job.captured=RegionPoses{};
            }
            job.elapsed=clock->get_ticks_usec()-start;
        }
    } write_job;
    WorkerThreadPool::TaskID write_task=WorkerThreadPool::INVALID_TASK_ID;
    bool finish_write(bool wait){
        if(!is_page_encoding())return true;
        auto *pool=WorkerThreadPool::get_singleton();
        if(!wait&&!pool->is_task_completed(write_task))return false;
        if(pool->wait_for_task_completion(write_task)!=OK)return false;
        write_task=WorkerThreadPool::INVALID_TASK_ID;
        costs.encode=write_job.elapsed;
        frozen=write_job.encoded;
        state=write_job.overflow;
        write_job=PageWrite{};
        return true;
    }
    void encode_page(){
        costs.encode=0;
        write_task=WorkerThreadPool::get_singleton()->add_native_task(&PageWrite::run,&write_job,false,"Gamma region encode");
        if(!is_page_encoding()){
            // Submission failure must not discard a detached region.
            state=write_job.captured.objects();
            write_job=PageWrite{};
        }
    }
    struct PageRead {
        DiskPage source;
        PackedByteArray encoded;
        RegionPoses poses;
        bool ok=false;
        static void run(void *ptr){
            auto &job=*static_cast<PageRead*>(ptr);
            const PackedByteArray bytes=job.encoded.is_empty()?job.source.read():job.encoded;
            Dictionary objects;
            job.ok=unpack(bytes,objects)&&valid_objects(objects);
            if(job.ok)job.poses.decode(objects);
        }
    } read_job;
    WorkerThreadPool::TaskID read_task=WorkerThreadPool::INVALID_TASK_ID;
    bool page_ready=false;
    struct Preparation {
        ObjectID root;
        RegionPoses defaults;
        LocalVector<uint32_t> sync;
        bool captured=false,restored=false;
    } stage;
    void cancel_preparation(){
        if(!is_preparing())return;
        auto *root=Object::cast_to<Node>(ObjectDB::get_instance(stage.root));
        stage=Preparation{};
        if(root&&!root->get_parent()&&!root->is_queued_for_deletion())root->queue_free();
    }
    void drop_read(){
        cancel_preparation();
        if(read_task!=WorkerThreadPool::INVALID_TASK_ID){
            WorkerThreadPool::get_singleton()->wait_for_task_completion(read_task);
            read_task=WorkerThreadPool::INVALID_TASK_ID;
        }
        read_job=PageRead{};
        page_ready=false;
    }
    bool poll_page(bool wanted){
        if(disk.is_empty()&&frozen.is_empty())return true;
        auto *pool=WorkerThreadPool::get_singleton();
        if(read_task!=WorkerThreadPool::INVALID_TASK_ID){
            if(!pool->is_task_completed(read_task))return false;
            const Error err=pool->wait_for_task_completion(read_task);
            read_task=WorkerThreadPool::INVALID_TASK_ID;
            if(wanted&&(err!=OK||!read_job.ok)){drop_read();fail();return false;}
            page_ready=read_job.ok;
        }
        if(!wanted){if(page_ready)drop_read();return false;}
        if(page_ready)return true;
        if(!frozen.is_empty())read_job.encoded=frozen;
        else if(!read_job.source.parse(disk)){fail();return false;}
        read_task=pool->add_native_task(&PageRead::run,&read_job,false,"Gamma region state");
        if(read_task==WorkerThreadPool::INVALID_TASK_ID)fail();
        return false;
    }
    Ref<PackedScene> ready;

    GammaWorld3D *owner_world() const {
        return GammaWorld3D::find_world(get_parent());
    }
    Dictionary save_nodes(Node *root) const{
        RegionPoses current;
        current.capture(root);
        current.spawns=spawn_bindings.duplicate(true);
        return current.objects();
    }
    void apply_state(Node *root,const Dictionary &objects){
        RegionPoses restored;
        restored.decode(objects);
        spawn_bindings=restored.spawns;
        restored.apply(root);
    }
    friend class GammaWorld3D;
    bool pending_stream() const{
        return !loading.is_empty()||ready.is_valid()||is_page_encoding()||is_page_loading()||page_ready;
    }
    void advance(GammaWorld3D *world,bool wanted,bool allow_install,uint64_t deadline,bool &full){
        Node3D *root=get_content();
        if(root){
            if(wanted){
                if(!world->get_entity(key))world->track_entity(key,root);
            }else{
                auto *clock=OS::get_singleton();
                const auto start=clock->get_ticks_usec();
                write_job.captured.poses.reserve(initial.poses.size());
                write_job.captured.capture(root);
                write_job.captured.spawns=spawn_bindings;
                spawn_bindings=Dictionary();content_holds.clear();
                live=ObjectID();initial=RegionPoses{};
                encode_page();
                const auto encoded=clock->get_ticks_usec();
                costs.capture=encoded-start;
                const ObjectID outgoing=root->get_instance_id();
                remove_child(root);
                // Exit callbacks may hand the node to another parent.
                auto *detached=Object::cast_to<Node>(ObjectDB::get_instance(outgoing));
                if(detached&&!detached->get_parent())detached->queue_free();
                costs.detach=clock->get_ticks_usec()-encoded;
                emit_signal("unloaded");
            }
            return;
        }
        if(!finish_write(false))return;
        const bool data_ready=poll_page(wanted);
        if(failed)return;
        if(!loading.is_empty()){
            auto status=ResourceLoader::load_threaded_get_status(loading);
            if(status==ResourceLoader::THREAD_LOAD_IN_PROGRESS)return;
            if(status!=ResourceLoader::THREAD_LOAD_INVALID_RESOURCE)ready=ResourceLoader::load_threaded_get(loading);
            loading.clear();
            if(ready.is_null()){fail();return;}
        }
        if(!wanted){if(is_preparing())drop_read();ready.unref();return;}
        if(ready.is_null()){
            if(ResourceLoader::load_threaded_request(path,"PackedScene")!=OK){fail();return;}
            loading=path;return;
        }
        if(world->get_entity(key)){fail();return;}
        if(!data_ready||!allow_install)return;
        auto *clock=OS::get_singleton();
        auto exhausted=[&](){
            if(deadline&&clock->get_ticks_usec()>=deadline){full=true;return true;}
            return false;
        };
        if(!is_preparing()){
            const auto start=clock->get_ticks_usec();
            Node *created=ready->instantiate();
            root=Object::cast_to<Node3D>(created);
            if(!root){if(created)memdelete(created);fail();return;}
            stage.root=root->get_instance_id();
            costs.create=clock->get_ticks_usec()-start;
            if(exhausted())return;
        }else{
            root=Object::cast_to<Node3D>(ObjectDB::get_instance(stage.root));
            if(!root||root->get_parent()||root->is_queued_for_deletion()){fail();return;}
        }
        // The saved page remains the authority until publication. A snapshot
        // or a change of direction must never expose partially restored nodes.
        if(!stage.captured){
            const auto start=clock->get_ticks_usec();
            if(!page_ready&&!state.is_empty())read_job.poses.decode(state);
            stage.defaults.poses.reserve(read_job.poses.poses.size());
            stage.defaults.capture(root);
            stage.captured=true;
            costs.defaults=clock->get_ticks_usec()-start;
            if(exhausted())return;
        }
        if(!stage.restored){
            const auto start=clock->get_ticks_usec();
            read_job.poses.apply(root,&stage.sync);
            stage.restored=true;
            costs.restore=clock->get_ticks_usec()-start;
            if(exhausted())return;
        }
        if(!world->reserve_activation())return;
        const auto restored=clock->get_ticks_usec();
        RegionPoses pending=std::move(read_job.poses);
        spawn_bindings=pending.spawns;
        initial=std::move(stage.defaults);
        LocalVector<uint32_t> sync=std::move(stage.sync);
        live=stage.root;
        stage=Preparation{};
        ready.unref();
        drop_read();
        add_child(root,false,Node::INTERNAL_MODE_BACK);
        const auto attached=clock->get_ticks_usec();
        costs.attach=attached-restored;
        // _ready saw the local pose. Flush only changed transforms and
        // motion records before restoring Jolt sleep after attachment.
        for(uint32_t i:sync)pending.apply_one(root,pending.poses[i],true,nullptr,i);
        if(!world->track_entity(key,root)){
            live=ObjectID();remove_child(root);root->queue_free();
            spawn_bindings.clear();content_holds.clear();fail();return;
        }
        frozen.clear();disk.clear();
        state=Dictionary();
        costs.sync=clock->get_ticks_usec()-attached;
        emit_signal("loaded",root);
    }
    void fail(){
        failed=true;
        cancel_preparation();
        ready.unref();
        emit_signal("load_failed",path);
    }
protected:
    void _notification(int what){
        if(what==NOTIFICATION_ENTER_TREE){
            if(auto *world=owner_world())world->add_region(get_instance_id());
        }
        if(what==NOTIFICATION_EXIT_TREE){
            finish_write(true);
            drop_read();
            if(auto *world=owner_world())world->remove_region(get_instance_id());
            if(!loading.is_empty()){ResourceLoader::load_threaded_get(loading);loading.clear();}
            ready.unref();
        }
    }
    static void _bind_methods(){
        ClassDB::bind_method(D_METHOD("set_region_id","id"),&GammaRegion3D::set_region_id);
        ClassDB::bind_method(D_METHOD("get_region_id"),&GammaRegion3D::get_region_id);
        ClassDB::bind_method(D_METHOD("set_scene_path","path"),&GammaRegion3D::set_scene_path);
        ClassDB::bind_method(D_METHOD("get_scene_path"),&GammaRegion3D::get_scene_path);
        ClassDB::bind_method(D_METHOD("set_bounds","bounds"),&GammaRegion3D::set_bounds);
        ClassDB::bind_method(D_METHOD("get_bounds"),&GammaRegion3D::get_bounds);
        ClassDB::bind_method(D_METHOD("set_radius","metres"),&GammaRegion3D::set_radius);
        ClassDB::bind_method(D_METHOD("get_radius"),&GammaRegion3D::get_radius);
        ClassDB::bind_method(D_METHOD("set_retention","metres"),&GammaRegion3D::set_retention);
        ClassDB::bind_method(D_METHOD("get_retention"),&GammaRegion3D::get_retention);
        ClassDB::bind_method(D_METHOD("is_stream_pending"),&GammaRegion3D::pending_stream);
        ClassDB::bind_method(D_METHOD("get_content"),&GammaRegion3D::get_content);
        ClassDB::bind_method(D_METHOD("get_streaming_costs"),&GammaRegion3D::get_streaming_costs);
        ClassDB::bind_method(D_METHOD("retry"),&GammaRegion3D::retry);
        ClassDB::bind_method(D_METHOD("has_deferred_page"),&GammaRegion3D::has_deferred_page);
        ClassDB::bind_method(D_METHOD("is_page_loading"),&GammaRegion3D::is_page_loading);
        ClassDB::bind_method(D_METHOD("is_page_encoding"),&GammaRegion3D::is_page_encoding);
        ClassDB::bind_method(D_METHOD("is_preparing"),&GammaRegion3D::is_preparing);
        ClassDB::bind_method(D_METHOD("snapshot_region"),&GammaRegion3D::snapshot_region);
        ClassDB::bind_method(D_METHOD("hold_content","owner","enabled"),&GammaRegion3D::hold_content);
        ClassDB::bind_method(D_METHOD("is_content_held"),&GammaRegion3D::is_content_held);
        ClassDB::bind_method(D_METHOD("bind_spawn","marker","level","section","identity","activating"),&GammaRegion3D::bind_spawn);
        ClassDB::bind_method(D_METHOD("spawn_binding","marker"),&GammaRegion3D::spawn_binding);
        ClassDB::bind_method(D_METHOD("restore_region","snapshot"),&GammaRegion3D::restore_region);
        ADD_PROPERTY(PropertyInfo(Variant::STRING_NAME,"region_id"),"set_region_id","get_region_id");
        ADD_PROPERTY(PropertyInfo(Variant::STRING,"scene_path",PROPERTY_HINT_FILE,"*.tscn,*.scn"),"set_scene_path","get_scene_path");
        ADD_PROPERTY(PropertyInfo(Variant::AABB,"bounds"),"set_bounds","get_bounds");
        ADD_PROPERTY(PropertyInfo(Variant::FLOAT,"radius",PROPERTY_HINT_RANGE,"0,4096,1,suffix:m"),"set_radius","get_radius");
        ADD_PROPERTY(PropertyInfo(Variant::FLOAT,"retention",PROPERTY_HINT_RANGE,"0,512,1,suffix:m"),"set_retention","get_retention");
        ADD_SIGNAL(MethodInfo("loaded",PropertyInfo(Variant::OBJECT,"node",PROPERTY_HINT_NODE_TYPE,"Node3D")));
        ADD_SIGNAL(MethodInfo("unloaded"));
        ADD_SIGNAL(MethodInfo("load_failed",PropertyInfo(Variant::STRING,"path")));
    }
public:
    Dictionary get_streaming_costs() const{
        Dictionary d;
        d["instantiate_us"]=costs.create;d["defaults_us"]=costs.defaults;
        d["restore_us"]=costs.restore;d["attach_us"]=costs.attach;d["sync_us"]=costs.sync;
        d["capture_us"]=costs.capture;d["worker_encode_us"]=costs.encode;d["detach_us"]=costs.detach;
        return d;
    }
    StringName get_region_id() const{return key;}
    void set_region_id(const StringName &id){
        if(!get_content()&&key!=id){reset_region();key=id;failed=false;}
    }
    bool has_deferred_page() const{return !disk.is_empty();}
    bool is_preparing() const{return stage.root.is_valid();}
    bool is_page_encoding() const{return write_task!=WorkerThreadPool::INVALID_TASK_ID;}
    bool is_page_loading() const{return read_task!=WorkerThreadPool::INVALID_TASK_ID;}
    String get_scene_path() const{return path;}
    void set_scene_path(const String &value){
        if(get_content()||!loading.is_empty()||path==value)return;
        reset_region();path=value;ready.unref();failed=false;
    }
    void retry(){failed=false;}
    bool hold_content(Node *owner,bool enabled){
        if(!owner)return false;
        if(!enabled)return content_holds.erase(owner->get_instance_id());
        auto *root=get_content();
        if(!root||!owner->is_inside_tree()||(root!=owner&&!root->is_ancestor_of(owner)))return false;
        content_holds.insert(owner->get_instance_id());
        return true;
    }
    bool is_content_held() const{
        const auto *root=get_content();
        if(!root)return false;
        for(const ObjectID &id:content_holds){
            auto *owner=Object::cast_to<Node>(ObjectDB::get_instance(id));
            if(owner&&owner->is_inside_tree()&&!owner->is_queued_for_deletion()&&
               (owner==root||root->is_ancestor_of(owner)))return true;
        }
        return false;
    }
    bool bind_spawn(Node3D *marker,const String &level,const String &section,int64_t identity,bool activating){
        auto *root=get_content();
        if(!root||!marker||(marker!=root&&!root->is_ancestor_of(marker)))return false;
        Dictionary record;
        record["level"]=level;record["section"]=section;
        record["identity"]=identity;record["activating"]=activating;
        if(!valid_spawn(record))return false;
        spawn_bindings[root->get_path_to(marker)]=record;
        return true;
    }
    Dictionary spawn_binding(Node3D *marker) const{
        auto *root=get_content();
        if(!root||!marker||(marker!=root&&!root->is_ancestor_of(marker)))return {};
        return Dictionary(spawn_bindings.get(root->get_path_to(marker),Dictionary())).duplicate();
    }
    Dictionary snapshot_region(){
        if(!finish_write(true))return {};
        Dictionary value;
        if(auto *root=get_content()){
            value["region"]=key;value["path"]=path;value["objects"]=save_nodes(root);
            return value;
        }
        Dictionary objects;
        if(!disk.is_empty()){
            DiskPage page;
            if(!page.parse(disk)||!unpack(page.read(),objects)||!valid_objects(objects))return Dictionary();
        }else if(!frozen.is_empty()){
            if(!unpack(frozen,objects))return Dictionary();
        }else objects=state.duplicate(true);
        value["region"]=key;value["path"]=path;value["objects"]=objects;
        return value;
    }
    Dictionary snapshot_page(bool defer=false){
        if(!finish_write(true))return {};
        Dictionary value;
        value["region"]=key;value["path"]=path;
        if(!disk.is_empty()){
            if(defer){value["page"]=disk.duplicate();return value;}
            DiskPage page;
            if(!page.parse(disk))return {};
            const auto bytes=page.read();
            if(bytes.is_empty())return {};
            value["objects"]=bytes;
            return value;
        }
        if(!frozen.is_empty()){value["objects"]=frozen;return value;}
        if(auto *root=get_content())state=save_nodes(root);
        if(!valid_objects(state))return Dictionary();
        PackedByteArray bytes=pack(state);
        if(bytes.is_empty())return Dictionary();
        if(get_content())state=Dictionary();
        value["objects"]=bytes;
        return value;
    }
    bool can_restore_region(const Dictionary& value,bool pages=false) const{
        if(value.get("region",Variant())!=Variant(key)||value.get("path",Variant())!=Variant(path))return false;
        const Variant objects=value.get("objects",Variant());
        if(!pages)return objects.get_type()==Variant::DICTIONARY&&valid_objects(objects);
        Dictionary next;
        return objects.get_type()==Variant::PACKED_BYTE_ARRAY&&unpack(objects,next)&&valid_objects(next);
    }
    static bool valid_objects(const Dictionary &next){
        const Array paths=next.keys();
        for(int i=0;i<paths.size();i++){
            if(paths[i].get_type()!=Variant::NODE_PATH)return false;
            const NodePath p=paths[i];
            if(p.is_absolute()||p.is_empty()||p.get_subname_count())return false;
            for(int j=0;j<p.get_name_count();j++)if(p.get_name(j)==StringName(".."))return false;
            if(next[p].get_type()!=Variant::DICTIONARY)return false;
            Dictionary entry=next[p];
            if(entry.has("spawn")){
                if(entry["spawn"].get_type()!=Variant::DICTIONARY||!valid_spawn(entry["spawn"]))return false;
                if(entry.size()==1)continue;
            }
            if(entry.has("sleeping")&&entry["sleeping"].get_type()!=Variant::BOOL)return false;
            if(entry.get("transform",Variant()).get_type()!=Variant::TRANSFORM3D || !Transform3D(entry["transform"]).is_finite())return false;
            for(const char *name:{"linear","angular"}){
                if(entry.has(name)&&(entry[name].get_type()!=Variant::VECTOR3||!Vector3(entry[name]).is_finite()))return false;
            }
        }
        return true;
    }
    bool matches_page(const Dictionary &record) const{
        DiskPage page;
        return record.get("region",Variant())==Variant(key)&&record.get("path",Variant())==Variant(path)&&
            record.get("page",Variant()).get_type()==Variant::DICTIONARY&&page.parse(record["page"]);
    }
    // Prepare all resident regions before applying any transforms. Never
    // trust serialized offsets or file paths from a checkpoint manifest.
    bool prepare_page(const Dictionary &record,Dictionary &staged) const{
        if(!matches_page(record))return false;
        if(!get_content())return true;
        DiskPage page;
        return page.parse(record["page"])&&unpack(page.read(),staged)&&valid_objects(staged);
    }
    void apply_deferred(const Dictionary &record,const Dictionary &staged){
        reset_region();
        if(auto *root=get_content()){
            apply_state(root,staged);
        }else disk=Dictionary(record["page"]).duplicate();
    }
    void commit_page(const Dictionary &before,const Dictionary &record){
        if(get_content()||!matches_page(record)||is_page_encoding()||is_page_loading()||page_ready)return;
        // A save may finish after a region has loaded, changed and unloaded.
        // Only evict bytes still owned by the exact captured snapshot.
        if(!frozen.is_empty()&&before.get("objects",Variant()).get_type()==Variant::PACKED_BYTE_ARRAY){
            const PackedByteArray bytes=before["objects"];
            if(bytes.ptr()!=frozen.ptr())return;
        }else if(disk.is_empty()||before.get("page",Variant())!=Variant(disk))return;
        disk=Dictionary(record["page"]).duplicate();
        frozen.clear();
    }
    void reset_region(){
        finish_write(true);
        drop_read();disk.clear();failed=false;spawn_bindings.clear();
        if(auto *root=get_content())initial.apply(root);
        state=Dictionary();
        frozen.clear();
    }
    // The world has validated all pages before we touch any resident nodes.
    bool apply_page(const PackedByteArray &data){
        reset_region();
        if(auto *root=get_content()){
            if(!unpack(data,state))return false;
            apply_state(root,state);
            state=Dictionary();
        }else frozen=data;
        return true;
    }
    bool restore_region(Dictionary value){
        if(!can_restore_region(value))return false;
        reset_region();
        Dictionary next=value["objects"];
        if(auto *root=get_content()){
            apply_state(root,next);
        }else{
            frozen=pack(next);
            if(frozen.is_empty())state=next.duplicate(true);
        }
        return true;
    }
    AABB get_bounds() const{return bounds;}
    void set_bounds(AABB box){if(box.is_finite()&&box.size.x>=0&&box.size.y>=0&&box.size.z>=0)bounds=box;}
    double get_radius() const{return radius;}
    void set_radius(double v){if(std::isfinite(v))radius=CLAMP(v,0.0,4096.0);}
    double get_retention() const{return retention;}
    void set_retention(double v){if(std::isfinite(v))retention=CLAMP(v,0.0,512.0);}
    Node3D *get_content() const{return Object::cast_to<Node3D>(ObjectDB::get_instance(live));}
};

inline void GammaWorld3D::stream_regions(){
    if(!is_inside_world()||is_queued_for_deletion()||!can_process()||!has_streams())return;
    const uint64_t frame=Engine::get_singleton()->get_physics_frames();
    if(tick==frame)return;
    auto *clock=OS::get_singleton();
    const uint64_t start=clock->get_ticks_usec();
    const uint64_t limit=stream_budget_us;
    auto *focus=get_observer();
    Vector3 now,future;
    if(focus&&!focus->is_queued_for_deletion()){
        sample(focus,now,future);
    }else{
        // An atlas can follow its own explicit target without a world camera.
        focus=nullptr;
        previous=ObjectID();tick=frame;remaining=budget;
    }
    const bool plan_scenes=focus&&now.is_finite()&&future.is_finite();
    work.clear();
    int pending=0;
#ifdef WINDOWS_ENABLED
    atlas_ids.clear();
    for(const auto &item:atlases)atlas_ids.push_back(item.key);
    for(ObjectID id:atlas_ids){
        auto *atlas=Object::cast_to<Node3D>(ObjectDB::get_instance(id));
        if(!atlas||!atlas->is_inside_tree()||atlas->is_queued_for_deletion()||
           !atlases.has(id)||!atlas->has_method("_gather_collision_stream"))continue;
        if(!atlas->can_process()||!atlas->is_physics_processing()){
            pending+=int(atlas->call("pending_windows"));
            continue;
        }
        gathering=id;
        // A missing observer can leave previous reads waiting for a target.
        pending+=int(atlas->call("_gather_collision_stream",get_physics_process_delta_time()));
        gathering=ObjectID();
    }
    for(const auto &job:work)pending+=int(job.busy);
#endif
    // No callbacks while walking the registry. Every queued ID is resolved
    // again after earlier regions have emitted their signals.
    for(const ObjectID &id:regions){
        auto *r=Object::cast_to<GammaRegion3D>(ObjectDB::get_instance(id));
        if(!r||r->is_queued_for_deletion()||r->path.is_empty()||
           r->key==StringName()||r->failed)continue;
        auto *root=r->get_content();
        const bool busy=r->pending_stream();
        if(busy)++pending;
        if(!plan_scenes||!r->can_process())continue;
        const AABB area=r->get_global_transform().xform(r->bounds);
        const AABB warm=area.grow(r->radius+(root?r->retention:0.0));
        const bool near_now=warm.has_point(now);
        const bool wanted=near_now||warm.has_point(future)||(future!=now&&warm.intersects_segment(now,future));
        if(!wanted&&!root&&!busy)continue;
        if(wanted&&root&&get_entity(r->key)==root)continue;
        const auto distance=now.distance_squared_to(now.clamp(area.position,area.get_end()));
        const int priority=!wanted?(root?Retire:Discard):root?Keep:area.has_point(now)?Inside:near_now?Near:Ahead;
        work.push_back(RegionWork{id,priority,priority==Retire?-distance:distance,StringName(),busy});
    }
    work.sort();
    int retire=retire_limit;
    const int available=remaining,retire_count=retire;
    // If a retirement used the last step, let incoming work go first.
    // Keep discards ahead of both so cancelled reads release their slots.
    uint32_t first=0,split=0;
    if(install_first&&limit){
        while(first<work.size()&&work[first].priority==Discard)++first;
        split=first;
        while(split<work.size()&&work[split].priority==Retire)++split;
        if(split>first&&split<work.size())
            std::rotate(work.ptr()+first,work.ptr()+split,work.ptr()+work.size());
    }
    install_first=false;
    bool full=false,deferred=false;
    for(const auto &job:work){
        if(!full&&limit&&(remaining<available||retire<retire_count))
            full=clock->get_ticks_usec()-start>=limit;
        if(!is_inside_world()||is_queued_for_deletion())break;
#ifdef WINDOWS_ENABLED
        if(!job.collision.is_empty()){
            auto *atlas=Object::cast_to<Node3D>(ObjectDB::get_instance(job.id));
            if(!atlas||!atlas->is_inside_tree()||!atlas->can_process()||!atlas->is_physics_processing()||
                    atlas->is_queued_for_deletion()||!atlases.has(job.id))continue;
            const bool wanted=job.priority!=Retire;
            if(wanted?(!job.busy&&pending>=load_limit):!retire)continue;
            if(!wanted&&full){deferred=true;continue;}
            // GammaXRayCollision.StreamResult. A finished read awaiting
            // installation still holds its slot, including after a turn.
            enum { Idle, Pending, Installed, Retired };
            const int result=atlas->call("_advance_collision",job.collision,wanted,!full&&remaining>0);
            if(wanted&&full&&result==Pending&&remaining>0)deferred=true;
            pending+=int(result==Pending)-int(job.busy);
            if(result==Installed)--remaining;
            if(result==Retired)--retire;
            continue;
        }
#endif
        auto *r=Object::cast_to<GammaRegion3D>(ObjectDB::get_instance(job.id));
        if(!r||!regions.has(job.id)||!r->is_inside_tree()||!r->can_process()||r->is_queued_for_deletion()||
           r->owner_world()!=this||r->failed||r->path.is_empty()||r->key==StringName())continue;
        const bool wanted=job.priority>=Inside;
        const bool busy=r->pending_stream();
        if(job.priority==Retire){
            if(!retire||r->is_content_held())continue;
            if(full){deferred=true;continue;}
            --retire;
        }
        if(wanted&&!busy&&!r->get_content()&&pending>=load_limit)continue;
        r->advance(this,wanted,!full&&remaining>0,limit?start+limit:0,full);
        r=Object::cast_to<GammaRegion3D>(ObjectDB::get_instance(job.id));
        if(r&&full&&wanted&&remaining>0&&r->ready.is_valid())deferred=true;
        pending+=int(r&&r->pending_stream())-int(busy);
    }
    stream_last_us=clock->get_ticks_usec()-start;
    stream_peak_us=MAX(stream_peak_us,stream_last_us);
    stream_installs+=available-remaining;
    stream_retires+=retire_count-retire;
    if(limit&&stream_last_us>limit)++stream_overruns;
    if(deferred){
        ++stream_deferrals;
        install_first=retire<retire_count&&remaining==available;
    }
}

inline bool GammaWorld3D::sweep_ready(const Vector3 &from,const Vector3 &to,bool projectile,const Sweep *shape,bool callbacks) const {
    if(!from.is_finite()||!to.is_finite())return false;
    const bool stationary=from==to;
    // A segment may enter and leave a narrow region in a single step.
    auto clip=[stationary](const AABB &box,const Vector3 &a,const Vector3 &b,Vector3 &enter,Vector3 &exit){
        enter=a;exit=b;
        if(stationary)return box.has_point(a);
        if(!box.has_point(a)&&!box.intersects_segment(a,b,&enter))return false;
        return box.has_point(b)||box.intersects_segment(b,a,&exit);
    };
#ifdef WINDOWS_ENABLED
    for(const auto &item:atlases){
        auto *atlas=Object::cast_to<Node3D>(ObjectDB::get_instance(item.key));
        if(!atlas||!atlas->is_inside_world()||atlas->is_queued_for_deletion())continue;
        const Transform3D pose=atlas->get_global_transform();
        if(Math::is_zero_approx(pose.basis.determinant()))return false;
        const Transform3D inverse=pose.affine_inverse();
        const Vector3 a=inverse.xform(from),b=inverse.xform(to);
        const Vector3 pad=shape?shape->extent(inverse.basis):Vector3();
        if(!pad.is_finite())return false;
        for(const auto &part:item.value){
            const Zone &zone=part.value;
            Vector3 enter,exit;
            if(!clip(AABB(zone.bounds.position-pad,zone.bounds.size+pad*2),a,b,enter,exit))continue;
            const auto *w=windows.getptr(zone.body);
            if(!w)return false;
            auto *body=Object::cast_to<CollisionObject3D>(ObjectDB::get_instance(zone.body));
            if(!body||body->get_parent()!=atlas||!body->is_inside_world()||body->is_queued_for_deletion())return false;
            // Ballistics trace the full resident CFORM beyond the Jolt window.
            if(projectile)continue;
            if(!w->populated)return false;
            const Transform3D relative=body->get_transform();
            if(Math::is_zero_approx(relative.basis.determinant()))return false;
            const Transform3D local=relative.affine_inverse();
            // The 3x3 window spans full height. Both projected endpoints
            // must fit in XZ, including the overhang at a tile boundary.
            const Vector3 extent=shape?shape->extent(local.basis*inverse.basis):Vector3();
            const Vector3 lo=local.xform(enter),hi=local.xform(exit);
            if(!w->contains(lo-extent)||!w->contains(lo+extent)||
               !w->contains(hi-extent)||!w->contains(hi+extent))return false;
        }
    }
#endif
    for(const ObjectID &id:regions){
        auto *region=Object::cast_to<GammaRegion3D>(ObjectDB::get_instance(id));
        if(!region||region->get_scene_path().is_empty())continue;
        Vector3 enter,exit;
        const Transform3D pose=region->get_global_transform();
        if(Math::is_zero_approx(pose.basis.determinant()))return false;
        const Transform3D inverse=pose.affine_inverse();
        const Vector3 pad=shape?shape->extent(inverse.basis):Vector3();
        if(!pad.is_finite())return false;
        const AABB box=region->get_bounds();
        if(!clip(AABB(box.position-pad,box.size+pad*2),inverse.xform(from),inverse.xform(to),enter,exit))continue;
        Node3D *contents=region->get_content();
        if(!contents||contents->is_queued_for_deletion()||region->is_queued_for_deletion())return false;
        if(callbacks&&contents->has_method("gamma_collision_ready")){
            const Vector3 first=pose.xform(enter.clamp(box.position,box.get_end()));
            const Vector3 finish=pose.xform(exit.clamp(box.position,box.get_end()));
            if(!bool(contents->call("gamma_collision_ready",first)))return false;
            if(!stationary&&!bool(contents->call("gamma_collision_ready",finish)))return false;
        }
    }
    return true;
}

inline Dictionary GammaWorld3D::snapshot_regions() const {return capture_regions(false);}
inline Dictionary GammaWorld3D::snapshot_region_pages() const {return capture_regions(true);}
inline Dictionary GammaWorld3D::capture_regions(bool pages,bool defer) const {
    Dictionary entries;
    for(const ObjectID &id:regions){
        auto *r=Object::cast_to<GammaRegion3D>(ObjectDB::get_instance(id));
        if(!r||r->get_scene_path().is_empty())continue;
        const StringName key=r->get_region_id();
        if(key==StringName()||entries.has(key))return Dictionary();
        const Dictionary record=pages?r->snapshot_page(defer):r->snapshot_region();
        if(record.is_empty())return Dictionary();
        entries[key]=record;
    }
    Dictionary snapshot;
    snapshot["version"]=defer?3:(pages?2:1);
    snapshot["entries"]=entries;
    return snapshot;
}

inline bool GammaWorld3D::can_restore_regions(const Dictionary &snapshot) const {
    const bool deferred=snapshot.get("version",0)==Variant(3);
    const bool pages=deferred||snapshot.get("version",0)==Variant(2);
    if((!pages&&snapshot.get("version",0)!=Variant(1))||snapshot.get("entries",Variant()).get_type()!=Variant::DICTIONARY)return false;
    const Dictionary entries=snapshot["entries"];
    HashSet<StringName> seen;
    for(const ObjectID &id:regions){
        auto *r=Object::cast_to<GammaRegion3D>(ObjectDB::get_instance(id));
        if(!r||r->get_scene_path().is_empty())continue;
        const StringName key=r->get_region_id();
        if(key==StringName()||seen.has(key)||entries.get(key,Variant()).get_type()!=Variant::DICTIONARY)return false;
        const Dictionary entry=entries[key];
        if(deferred&&entry.has("page")){
            if(entry.has("objects")||!r->matches_page(entry))return false;
        }else if(!r->can_restore_region(entry,pages))return false;
        seen.insert(key);
    }
    return int(seen.size())==entries.size();
}
inline bool GammaWorld3D::restore_regions(const Dictionary &snapshot) {
    // Validate every region before touching even the first resident body.
    if(!can_restore_regions(snapshot))return false;
    const Dictionary entries=snapshot["entries"];
    Dictionary staged;
    if(snapshot["version"]==Variant(3)){
        for(const ObjectID &id:regions){
            auto *r=Object::cast_to<GammaRegion3D>(ObjectDB::get_instance(id));
            if(!r||r->get_scene_path().is_empty())continue;
            const StringName key=r->get_region_id();
            const Dictionary entry=entries[key];
            if(!entry.has("page"))continue;
            Dictionary decoded;
            if(!r->prepare_page(entry,decoded))return false;
            staged[key]=decoded;
        }
    }
    for(const ObjectID &id:regions){
        auto *r=Object::cast_to<GammaRegion3D>(ObjectDB::get_instance(id));
        if(!r||r->get_scene_path().is_empty())continue;
        const Dictionary record=entries[r->get_region_id()];
        if(staged.has(r->get_region_id())){
            r->apply_deferred(record,staged[r->get_region_id()]);
        }else if(snapshot["version"]!=Variant(1)){
            if(!r->apply_page(record["objects"]))return false;
        }else if(!r->restore_region(record))return false;
    }
    return true;
}
inline void GammaWorld3D::commit_region_pages(const Dictionary &before,const Dictionary &after){
    for(const ObjectID &id:regions){
        auto *r=Object::cast_to<GammaRegion3D>(ObjectDB::get_instance(id));
        if(!r||r->get_scene_path().is_empty())continue;
        const StringName key=r->get_region_id();
        if(before.get(key,Variant()).get_type()==Variant::DICTIONARY&&after.get(key,Variant()).get_type()==Variant::DICTIONARY)
            r->commit_page(before[key],after[key]);
    }
}
inline void GammaWorld3D::reset_regions() {
    for(const ObjectID &id:regions){
        auto *r=Object::cast_to<GammaRegion3D>(ObjectDB::get_instance(id));
        if(r)r->reset_region();
    }
}
