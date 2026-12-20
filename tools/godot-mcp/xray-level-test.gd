extends Node
const Atlas = preload("res://addons/gamma_core/xray_atlas.gd")
const Collision = preload("res://addons/gamma_core/xray_collision.gd")

func _ready():
    run.call_deferred()

func run():
    var args:=OS.get_cmdline_user_args()
    if not await check_files(args[0]):get_tree().quit(1);return
    if not await check_atlas(args[0],args[1],""):get_tree().quit(2);return
    if args[2]!="-" and not await check_atlas("",args[3],args[2]):get_tree().quit(3);return
    print("XR LEVELS OK standalone ",not OS.has_feature("editor"))
    get_tree().quit()

func check_files(directory:String) -> bool:
    var camera := Camera3D.new()
    add_child(camera)
    for level in ["zaton","jupiter","pripyat"]:
        var body := Collision.new()
        body.target = camera
        body.level_file = directory.path_join(level+"/level.cform")
        body.position = Vector3(1000,3,-1000)
        camera.position = body.position+Vector3(2,300,3)
        add_child(body)
        var initial := 0
        var hit_y := 0.0
        for x in [2,128,2,8192]:
            camera.position.x = body.position.x+x
            var cell := Vector2i(floori(x/32.0),0)
            for i in 300:
                await get_tree().physics_frame
                if body._previous==cell:
                    break
            if not (body._previous==cell):return false
            if x==8192:
                if not (body.attributes.is_empty() and not body._shape.shape):return false
                continue
            if not (body.attributes.size()>0 and body.attributes.size()<body.source_faces):return false
            if not (body._shape.shape.get_faces().size()==body.attributes.size()*3):return false
            var ray := PhysicsRayQueryParameters3D.create(camera.position,camera.position-Vector3.UP*700)
            var hit := camera.get_world_3d().direct_space_state.intersect_ray(ray)
            if hit.is_empty() or hit.collider!=body:return false
            if not initial:
                initial = body.attributes.size()
                hit_y = hit.position.y
            elif x==2:
                if not (initial==body.attributes.size() and is_equal_approx(hit.position.y,hit_y)):return false
        print("CFORM OK ",level," ",initial," of ",body.source_faces)
        body.queue_free()
        await get_tree().process_frame
    camera.free()
    return true

func check_atlas(directory:String,layout:String,archive:String) -> bool:
    var world:=GammaWorld3D.new()
    add_child(world)
    var camera:=Camera3D.new()
    world.add_child(camera)
    world.observer_path=world.get_path_to(camera)
    var atlas:=Atlas.new()
    atlas.levels_directory=directory
    atlas.archive_root=archive
    atlas.layout=layout
    atlas.position=Vector3(-100,3,200)
    atlas.collision_layer=8
    camera.position=atlas.position+Vector3(2,15,3)
    world.add_child(atlas)
    if atlas.regions.size()!=5:return false
    if not directory.is_empty():
        var wrong:Dictionary=atlas.regions.zaton.duplicate()
        wrong.offset.y+=.5
        if Atlas.matches_file(directory.path_join("zaton/level.cform"),wrong):return false
    # The player only knows its parent world. No manual collision reference.
    var player:=GammaPlayer3D.new()
    player.local_input=false
    player.position=camera.position
    player.collision_mask=8
    var waits:=[]
    player.waiting_for_collision.connect(func(waiting):waits.append(waiting))
    world.add_child(player)
    atlas.set_physics_process(false)
    for i in 5:await get_tree().physics_frame
    if not player.is_waiting() or player.position!=camera.position or waits!=[true]:return false
    var crossing:=atlas.position+Vector3(0,10,3123)
    if world.is_space_ready(camera.position) or world.is_space_ready(crossing):return false
    if world.is_collision_path_ready(crossing-Vector3.RIGHT*900,crossing+Vector3.RIGHT*900):return false
    if not world.is_space_ready(atlas.position+Vector3(0,10,2200)):return false
    var origin:=atlas.position+Vector3(atlas.regions.zaton.bounds.position.x-1.0,15,3)
    var actor:=GammaCharacterBody3D.new()
    actor.position=origin
    world.add_child(actor)
    if actor.advance_motion(Vector3.RIGHT*240,50000,0,0) or not actor.is_collision_pending():return false
    if actor.position!=origin or not actor.velocity.is_zero_approx():return false
    var shape:=CollisionShape3D.new()
    var capsule:=CapsuleShape3D.new()
    capsule.height=1.8
    capsule.radius=.32
    shape.shape=capsule
    shape.position.y=.9
    actor.add_child(shape)
    var edge:=origin+Vector3.RIGHT*.8
    actor.position=edge
    if not world.is_space_ready(edge) or world.is_capsule_path_ready(edge,edge,.32,1.8):return false
    if not world.is_capsule_path_ready(edge,edge,.12,1.8) or world.is_capsule_path_ready(edge,edge,.32,.4):return false
    if world.is_body_path_ready(actor,edge):return false
    await get_tree().physics_frame
    if actor.advance_motion(Vector3.ZERO,0,0,0) or not actor.is_collision_pending():return false
    if actor.position!=edge or not actor.velocity.is_zero_approx():return false
    shape.disabled=true
    if not world.is_body_path_ready(actor,edge):return false
    shape.disabled=false
    shape.position.x=-.5
    if not world.is_body_path_ready(actor,edge):return false
    shape.position.x=0
    # A rotated, unloaded overhead region should block standing but allow crouching.
    var ceiling:=GammaRegion3D.new()
    ceiling.bounds=AABB(Vector3(-.1,1.48,-2),Vector3(.2,.3,4))
    ceiling.position=origin-Vector3.RIGHT*8
    ceiling.rotation.y=PI/4
    ceiling.scene_path="user://terrain.scn"
    ceiling.process_mode=Node.PROCESS_MODE_DISABLED
    world.add_child(ceiling)
    actor.position=ceiling.position
    if not world.is_space_ready(actor.position) or world.is_body_path_ready(actor,actor.position):return false
    capsule.height=1.1
    shape.position.y=.55
    if not world.is_body_path_ready(actor,actor.position):return false
    if world.is_body_segment_ready(actor,actor.position,actor.position+Vector3.UP*.5):return false
    ceiling.free()
    actor.free()
    print("STREAM BODY OK margin, offset, disabled, stance, lift")
    var expired:=[]
    world.projectile_expired.connect(func(event):expired.append(event.reason))
    var speeds:=PackedVector3Array([Vector3.RIGHT*600])
    if world.launch_round(origin,speeds,{"range":6,"mask":8,"gravity":0})<=0:return false
    for i in 5:
        await get_tree().physics_frame
        if expired:break
    if expired!=["unloaded"]:return false
    # Both the scene and CFORM want the observer's position in the same tick.
    world.streaming_limit=1
    world.activation_budget=1
    world.retirement_budget=1
    var area:=GammaRegion3D.new()
    area.region_id=&"terrain"
    area.position=camera.position
    area.bounds=AABB(-Vector3.ONE*2,Vector3.ONE*4)
    area.radius=700
    area.retention=0
    area.scene_path="user://terrain.scn"
    var scene:=PackedScene.new()
    var root:=Node3D.new()
    var packed:=scene.pack(root)
    root.free()
    if packed!=OK or ResourceSaver.save(scene,area.scene_path)!=OK:return false
    var activated:=[]
    var retired:=[]
    var order:=[]
    area.loaded.connect(func(_node):
        activated.append(Engine.get_physics_frames())
        order.append("scene"))
    area.unloaded.connect(func():retired.append(Engine.get_physics_frames()))
    atlas.region_window.connect(func(id,cell):
        activated.append(Engine.get_physics_frames())
        order.append([id,cell]))
    atlas.region_unloaded.connect(func(_id):retired.append(Engine.get_physics_frames()))
    world.add_child(area)
    atlas.set_physics_process(true)
    camera.position.x+=128.0
    for i in 5:
        await get_tree().physics_frame
        if atlas.pending_windows():break
    if atlas.pending_windows()!=1 or area.is_stream_pending() or area.get_content():return false
    camera.position.x-=128.0
    var old:WeakRef
    for step in [[3,"zaton"],[616,"zaton","jupiter"],[1283,"jupiter"],[3123,"pripyat"],[3,"zaton"]]:
        camera.position.z=atlas.position.z+step[0]
        if step[0]!=616 and world.is_space_ready(camera.position):return false
        var ready:=false
        for i in 480:
            await get_tree().physics_frame
            if atlas.pending_windows()+int(area.is_stream_pending())>world.streaming_limit:return false
            ready=atlas.loaded.size()==step.size()-1 and (area.get_content()!=null)==(step[0]<=616)
            for id in step.slice(1):
                var body:Collision=atlas.loaded.get(id)
                if not body or body._previous!=Vector2i(0,floori((step[0]-body.position.z)/32.0)):
                    ready=false
            if ready:break
        if not ready:
            print("ATLAS TIMEOUT ",step," ",atlas.loaded.keys()," ",atlas.unavailable)
            return false
        await get_tree().physics_frame
        if step[0]==616:
            old=weakref(atlas.loaded.zaton)
        else:
            if old and old.get_ref():return false
            if not world.is_space_ready(camera.position):return false
            var start:=camera.position+Vector3.UP*300
            var ray:=PhysicsRayQueryParameters3D.create(start,start-Vector3.UP*700,8)
            var hit:=camera.get_world_3d().direct_space_state.intersect_ray(ray)
            if hit.is_empty() or hit.collider!=atlas.loaded[step[1]]:return false
            if is_instance_valid(player):
                if player.is_waiting() or waits!=[true,false]:return false
                if order.is_empty() or order[0]!=["zaton",Vector2i.ZERO] or not order.has("scene"):return false
                # Prepare two windows together at the boundary. Install one per tick.
                world.streaming_limit=2
                player.global_position=hit.position+Vector3.UP*.5
                player.velocity=Vector3.ZERO
                for i in 90:
                    await get_tree().physics_frame
                    if player.is_on_floor():break
                if not player.is_on_floor() or absf(player.global_position.y-hit.position.y)>.2:return false
                player.free()
                var lip:=atlas.position+Vector3(63.85,15,3)
                if not world.is_collision_path_ready(camera.position,lip):return false
                if world.is_capsule_path_ready(camera.position,lip,.32,1.8):return false
                if not world.is_capsule_path_ready(camera.position,lip,.1,1.8):return false
                var far_point:=atlas.position+Vector3(128,70,3)
                if world.is_space_ready(far_point) or world.is_collision_path_ready(camera.position,far_point):return false
                var distant:=world.ray_query(far_point,far_point-Vector3.UP*150,8)
                if distant.is_empty() or distant.source_face<0:return false
                var muzzle:=atlas.position+Vector3(2,70,3)
                if world.launch_round(muzzle,speeds,{"range":126,"mask":8,"gravity":0})<=0:return false
                for tick in 30:
                    await get_tree().physics_frame
                    if expired.size()>1:break
                if expired!=["unloaded","range"]:return false
                print("ATLAS JOLT WAIT ",waits," remote face ",distant.source_face," rounds ",expired)
        print("ATLAS OK ",step[0]," ",atlas.loaded.keys()," archive ",not archive.is_empty())
    if activated.size()!=8 or retired.size()!=4:return false
    for events in [activated,retired]:
        for i in range(1,events.size()):
            if events[i]<=events[i-1]:return false
    print("ATLAS SHARED STREAM ",order," activation ",activated," retirement ",retired)
    DirAccess.remove_absolute(ProjectSettings.globalize_path(area.scene_path))
    atlas.free()
    if not world.is_space_ready(crossing):return false
    world.free()
    return true
