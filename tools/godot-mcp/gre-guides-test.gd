extends Node

func _ready():
    run.call_deferred()

func run():
    var ok:=await exercise() and await original()
    for node in get_children():node.queue_free()
    await get_tree().process_frame
    if ok:ok=await live()
    print("GUIDES ",ok," standalone ",not OS.has_feature("editor"))
    get_tree().quit(0 if ok else 1)

func exercise() -> bool:
    var anchor:=StaticBody3D.new()
    var weight:=RigidBody3D.new()
    var shape:=CollisionShape3D.new()
    shape.shape=BoxShape3D.new()
    weight.add_child(shape)
    weight.mass=2
    weight.gravity_scale=0
    weight.can_sleep=false
    add_child(anchor)
    add_child(weight)
    var guide:=Generic6DOFJoint3D.new()
    guide.name="TestGuide"
    guide.rotation.y=PI/2
    if not GammaR4Runtime.configure_guide(guide,-.15,.3):return false
    if GammaR4Runtime.set_joint_drive(guide,0,1,20,false):return false
    if GammaR4Runtime.configure_guide(guide,-.15,.3,NAN,.45):return false
    if GammaR4Runtime.configure_guide(guide,-.15,.3,.3,-.45):return false
    add_child(guide)
    guide.node_a=guide.get_path_to(anchor)
    guide.node_b=guide.get_path_to(weight)
    var drive:=GammaJointDrive3D.new()
    drive.name="Drive"
    drive.mode=GammaJointDrive3D.Drive.GUIDE
    drive.lower=-.15
    drive.upper=.3
    drive.twist_lower=-.25
    drive.twist_upper=.45
    drive.target_speed=1.5
    drive.max_effort=90
    guide.add_child(drive)
    var graph:=Node.new()
    graph.set_script(load("res://twist-test.torch"))
    add_child(graph)
    var motors:=GammaR4Runtime.joint_drive_state(guide)
    print("GUIDE MOTORS ",motors)
    if motors.motor_speeds!=Vector3(1.5,1.5,0) or motors.motor_limits!=Vector3(90,18,0):return false
    if GammaR4Runtime.set_joint_drive(guide,1,1,10,false) or drive.set_twist_target(NAN,1):return false
    weight.apply_central_impulse(Vector3(3,2,0))
    weight.apply_torque_impulse(Vector3(1,1,0))
    for step in 32:await get_tree().physics_frame
    print("GUIDE UPPER ",weight.position," ",weight.rotation)
    if weight.position.distance_to(Vector3.FORWARD*.3)>.018 or weight.rotation.distance_to(Vector3.BACK*.45)>.018:return false
    if not drive.set_target(-1.5,90) or not drive.set_twist_target(-1.5,18):return false
    for step in 43:await get_tree().physics_frame
    print("GUIDE LOWER ",weight.position," ",weight.rotation)
    if weight.position.distance_to(Vector3.BACK*.15)>.018 or weight.rotation.distance_to(Vector3.FORWARD*.25)>.018:return false
    if not drive.set_twist_target(0,0) or not drive.set_target(1.5,90):return false
    if GammaR4Runtime.joint_drive_state(guide).motor_limits!=Vector3(90,0,0):return false
    for step in 8:await get_tree().physics_frame
    if weight.position.z>.05 or not drive.set_twist_target(1,12) or not drive.release_drive():return false
    if GammaR4Runtime.joint_drive_state(guide).motor_limits!=Vector3(0,12,0):return false
    if not GammaR4Runtime.configure_guide(guide,-.15,.3):return false
    return GammaR4Runtime.joint_drive_state(guide).motor_limits==Vector3.ZERO

func original() -> bool:
    var db:=GammaXRayDatabase.new()
    if not db.mount(OS.get_cmdline_user_args()[0].replace("\\","/").get_base_dir()):return false
    var model:=GammaSkeletalModel3D.new()
    model.auto_start=false
    model.failed.connect(func(reason):print("GUIDE MODEL ERROR ",reason))
    model.position=Vector3(10,0,0)
    add_child(model)
    if not model.load_visual(db,"dynamics/door/stol_8_ph_door"):return false
    var skeleton:=model.get_skeleton()
    var name_a:=skeleton.get_bone_name(0)
    var name_b:=skeleton.get_bone_name(1)
    print("OGF GUIDE ",name_a," ",name_b)
    if not model.set_ragdoll(true):return false
    var anchor:=model.bone_body(name_a)
    var drawer:=model.bone_body(name_b)
    var joint:=model.bone_joint(name_b) as Generic6DOFJoint3D
    if not joint or not anchor or not drawer or not joint.has_meta(&"gamma_guide"):return false
    if not anchor.freeze or anchor.get_child_count()!=0:return false
    drawer.gravity_scale=0
    var start:=drawer.global_transform
    var axis:=-start.basis.z.normalized()
    print("OGF FRAME ",joint.global_basis.x," expected ",axis)
    if not joint.global_basis.x.is_equal_approx(axis):return false
    if GammaR4Runtime.set_joint_drive(joint,0,2,100,false):return false
    if not GammaR4Runtime.set_joint_drive(joint,0,-1.5,300,true):return false
    for step in 42:await get_tree().physics_frame
    var delta:=drawer.global_position-start.origin
    var drift:=start.basis.get_rotation_quaternion().angle_to(drawer.global_basis.get_rotation_quaternion())
    print("OGF TRAVEL ",delta.dot(axis)," side ",delta.slide(axis).length()," drift ",drift)
    if delta.distance_to(-.5*axis)>.002 or drift>.002:return false
    if not GammaR4Runtime.set_joint_drive(joint,0,1.5,300,true):return false
    for step in 42:await get_tree().physics_frame
    print("OGF RETURN ",drawer.global_position.distance_to(start.origin))
    if drawer.global_position.distance_to(start.origin)>.002:return false
    # Stock CoP guide bones all lock rotation. Exercise an explicit GRE
    # override on the imported joint, without modifying the archive.
    var drive:=GammaJointDrive3D.new()
    drive.mode=GammaJointDrive3D.Drive.GUIDE
    drive.lower=-.5
    drive.upper=0
    drive.twist_lower=-.12
    drive.twist_upper=.2
    drive.target_speed=-1.5
    drive.max_effort=300
    drive.twist_speed=1
    drive.max_torque=35
    joint.add_child(drive)
    for step in 42:await get_tree().physics_frame
    var twist:=drawer.global_basis.y.signed_angle_to(start.basis.y,axis)
    var travel:=(drawer.global_position-start.origin).dot(axis)
    print("OGF OVERRIDE ",travel," ",twist)
    if absf(twist-.2)>.004 or absf(travel+.5)>.002:return false
    if not model.set_ragdoll(false) or not model.get_player().active:return false
    if not model.set_ragdoll(true):return false
    joint=model.bone_joint(name_b) as Generic6DOFJoint3D
    if not joint or GammaR4Runtime.set_joint_drive(joint,0,1,1,false):return false
    if not model.set_ragdoll(false) or not model.get_player().active:return false
    return await fracture(model,db)

func fracture(model:GammaSkeletalModel3D,db:GammaXRayDatabase) -> bool:
    if not model.load_visual(db,"dynamics/scene_objects/hospital/part/hospital_arka_5_part_1"):return false
    var packed:=model.pack_model()
    if not packed or not model.load_packed(packed):return false
    var skeleton:=model.get_skeleton()
    var root:=skeleton.get_bone_name(0)
    var a:=skeleton.get_bone_name(1)
    var b:=skeleton.get_bone_name(2)
    for i in skeleton.get_bone_count():
        var data:Dictionary=skeleton.get_bone_meta(i,&"gamma_joint")
        print("OGF WELD ",data.name," parent ",data.parent," shape ",data.shape," mass ",data.mass," flags ",data.joint_flags)
    if not model.set_ragdoll(true):return false
    var body:=model.bone_body(a)
    print("OGF LIMITS ",model.bone_break_limits(a)," ",model.bone_break_limits(b))
    if not body or body==model.bone_body(root) or body==model.bone_body(b):return false
    if model.bone_break_limits(a)!=Vector2(50,50) or model.bone_break_limits(b)!=Vector2(50,50):return false
    if model.set_bone_break_limits(root,100,0) or model.set_bone_break_limits(a,NAN,0):return false
    model.name="Arch"
    var graph:=Node.new()
    graph.set_script(load("res://bone-break-test.torch"))
    add_child(graph)
    graph.queue_free()
    if model.bone_break_limits(b)!=Vector2.ZERO:return false
    var hits:=[]
    model.bone_fractured.connect(func(bone,force,torque):hits.append([bone,force,torque]))
    if not model.push_bone(a,Vector3.UP*body.mass*4):return false
    for tick in 10:await get_tree().physics_frame
    print("OGF FRACTURE ",hits)
    if hits.size()!=1 or hits[0][0]!=a or maxf(hits[0][1],hits[0][2])<=50:return false
    if not model.is_bone_broken(a) or model.bone_joint(a) or not model.bone_joint(b):return false
    if model.set_bone_break_limits(a,1,0) or model.bone_body(a)!=body:return false
    if not model.set_ragdoll(false):return false
    model.bone_break_overrides[a]=Vector2.ZERO
    model.bone_break_overrides[b]=Vector2(0,.01)
    if not model.set_ragdoll(true) or model.bone_body(a)!=model.bone_body(root):return false
    if model.bone_break_limits(b)!=Vector2(0,.01):return false
    model.bone_body(b).apply_torque_impulse(Vector3.RIGHT*50)
    for tick in 10:await get_tree().physics_frame
    print("OGF TORQUE ",hits)
    if hits.size()!=2 or hits[1][0]!=b or hits[1][2]<=.01:return false
    return model.set_ragdoll(false) and model.get_player().active

var game:=GammaR4World.new()
var scene:=GammaWorld3D.new()
var saves:=GammaR4Save.new()
var failures:=[]
var saved:=[]
var loaded:=[]

func live() -> bool:
    game.filesystem=OS.get_cmdline_user_args()[0]
    game.take_input=false
    game.motion_policy=3
    game.motion_radius=6.0
    game.motion_entered.connect(func(_id,holder):
        if holder.get_node_or_null("Joint_3") and holder.get_node_or_null("Joint_2"):
            var top:=holder.get_node("Bone_0") as RigidBody3D
            var bulb:=holder.get_node("Bone_3") as RigidBody3D
            if top.global_position.y-bulb.global_position.y<1.3:
                failures.append("Cable must hang below the suspension point")
    )
    game.scene_body_limit=0
    var observer:=Node3D.new()
    observer.name="Observer"
    observer.position=Vector3(256.24,20.01,-550.824)
    scene.add_child(observer)
    scene.observer_path=NodePath("Observer")
    var progress:=GammaProgress.new()
    progress.campaign="gre_guides"
    saves.progress=progress
    game.add_child(progress)
    game.add_child(saves)
    saves.operation_failed.connect(func(_slot,reason):failures.append(reason))
    saves.world_saved.connect(func(slot):saved.append(slot))
    saves.world_loaded.connect(func(slot):loaded.append(slot))
    scene.add_child(game)
    add_child(scene)
    var ok:=await assemblies()
    game.shutdown()
    scene.queue_free()
    await get_tree().process_frame
    return ok

func place(label:String,path:String,mode:GammaR4Spawn.PhysicsMode,where:Vector3) -> GammaR4Object:
    var mark:=GammaR4Spawn.new()
    mark.name=label+"Spawn"
    if label=="Hanging":
        mark.break_joint_index=2
        mark.break_force=1000000.0
    if label=="AssemblyLink":
        mark.guide_index=0
        mark.twist_lower=-.12
        mark.twist_upper=.2
    mark.auto_spawn=false
    mark.snap_to_ground=false
    mark.position=where
    mark.rotation=Vector3(.035,.65,.09) if label=="AssemblyLink" else Vector3(0,.65,PI)
    mark.failed.connect(func(reason):failures.append(reason))
    game.add_child(mark)
    var link:=GammaR4Object.new()
    link.name=label
    if not link.follow_spawn(mark):return null
    game.add_child(link)
    if label=="Lamp":
        mark.lamp_color=Color("ffb270")
        mark.lamp_range=8.5
        mark.lamp_brightness=1.8
        mark.lamp_shadows=true
        mark.spawn_lamp(path)
    else:
        mark.spawn_physics(path,mode,12.5)
    for tick in 180:
        await get_tree().physics_frame
        if (link.online and game.get_motion(mark.spawned_id)) or not failures.is_empty():break
    var id:=mark.spawned_id
    print("PHYSICS SPAWN ",label," id ",id," online ",link.online," errors ",failures)
    if not link.online:return null
    var row:=game.read_entity(id)
    var info:=game.inspect_motion(id,true)
    print("LIVE ASSEMBLY ",label," native ",link.has_native_assembly()," shell ",row.has_shell()," joints ",info.get("joints")," bones ",info.get("bones")," fixed ",info.get("fixed_bones"))
    if not link.has_native_assembly() or row.has_shell() or not game.get_motion(id):return null
    var moving:=link.rig_bone(info.bones[-1])
    if not moving or (moving.collision_mask&game.static_layer)==0 or moving.collision_layer!=game.motion_layer:return null
    return link

func assemblies() -> bool:
    var until:=Time.get_ticks_msec()+65000
    while Time.get_ticks_msec()<until and not game.get_motion(0):await get_tree().physics_frame
    if not game.get_motion(0):return false
    var probe:=GammaR4Spawn.new()
    for invalid in ["", "../mesh", "dynamics//lamp", "dynamics/lamp'", "C:/mesh.ogf"]:
        probe.physics_visual=invalid
        if not probe._mesh_key().is_empty():
            probe.free()
            return false
    probe.free()
    for bone in ["missing","link"]:
        var result:=game.invoke_lua("local ok,err=pcall(gre_spawn_physics,253.8,20.01,550.824,'dynamics/light/light_illicha_1',3,10,0,false,'%s',1,1,8,false) return not ok and string.find(err,'rigid skeletal OGF')~=nil"%bone)
        if result.get("text")!="true":return false
    var link:=await place("AssemblyLink","dynamics/door/stol_8_ph_door",GammaR4Spawn.PhysicsMode.SKELETON,Vector3(253.8,21.5,-550.824))
    if not link:return false
    var state:=link.joint_state(0)
    print("LIVE GUIDE ",state)
    if not state.has("travel") or absf(state.twist_lower+.12)>.0001 or absf(state.twist_upper-.2)>.0001:return false
    if state.axis.dot(link.marker.global_basis.z)<.99999:return false
    if link.set_guide_twist(0,1,2) or link.set_guide_twist(1,-.2,.3) or not link.set_guide_twist(0,0,0):return false
    if link.drive_joint(0,1,1,10) or not link.set_guide_twist(0,-.15,.2):return false
    if not link.drive_joint(0,1,1.2,500) or not link.drive_joint(0,0,-1.5,300):return false
    for tick in 45:await get_tree().physics_frame
    state=link.joint_state(0)
    print("LIVE OPEN ",state)
    if absf(state.travel+.5)>.002 or absf(state.twist-.2)>.006:return false
    if link.lamp_state()!=-1 or link.set_lamp_enabled(false):return false
    var lamp:=await place("Lamp","meshes/Dynamics/light/light_illicha_1.ogf",GammaR4Spawn.PhysicsMode.SKELETON,Vector3(254.8,21.6,-550.824))
    if not lamp:return false
    var hanging:=lamp.inspect_rig()
    print("LIVE LAMP ",lamp.lamp_state()," rig ",hanging.joints," root ",hanging.fixed_bones)
    if not lamp.rig_component(1).anchored or lamp.grab_rig(1) or lamp.grab_rig():return false
    if lamp.lamp_state()!=1 or hanging.joints!=PackedInt32Array([0]) or hanging.fixed_bones!=PackedInt32Array([0]):return false
    var toggle:=Node.new()
    toggle.set_script(load("res://lamp-test.torch"))
    game.add_child(toggle)
    print("GRAPH LAMP ",lamp.lamp_state())
    toggle.queue_free()
    if lamp.lamp_state()!=0 or not lamp.set_lamp_enabled(false):return false
    var lamp_key:=lamp.marker.spawned_identity
    var key:=link.marker.spawned_identity
    if not await cycle_area(link,lamp):return false
    if not await cycle_alife(link,lamp,false):return false
    if not await cycle_alife(link,lamp,true):return false
    if not saves.save_world(60):return false
    while saves.is_busy():await get_tree().process_frame
    print("GUIDE SAVED ",saved," ",failures)
    if saved!=[60] or not failures.is_empty():return false
    if not lamp.set_lamp_enabled(true) or lamp.lamp_state()!=1:return false
    var graph:=Node.new()
    graph.set_script(load("res://drive-hinge-test.torch"))
    game.add_child(graph)
    for tick in 65:await get_tree().physics_frame
    state=link.joint_state(0)
    print("LIVE GRAPH CLOSE ",state.travel," speed ",state.motor_speeds.x)
    if absf(state.travel)>.002 or state.motor_speeds.x!=1.0:return false
    graph.queue_free()
    if not saves.load_world(60):return false
    while saves.is_busy():await get_tree().process_frame
    for tick in 120:
        await get_tree().physics_frame
        if link.online and lamp.online and game.get_motion(link.marker.spawned_id) and game.get_motion(lamp.marker.spawned_id):break
    var slot:=link.marker.spawned_id
    print("GUIDE LOADED ",loaded," ",failures," active ",link.online," slot ",slot)
    if loaded!=[60] or not failures.is_empty() or link.marker.spawned_identity!=key or not link.has_native_assembly():return false
    print("LAMP RESTORED ",lamp.lamp_state()," key ",lamp.marker.spawned_identity," rig ",lamp.has_native_assembly())
    if lamp.marker.spawned_identity!=lamp_key or lamp.lamp_state()!=0 or not lamp.has_native_assembly() or not lamp.set_lamp_enabled(true):return false
    if not game.get_motion(slot) or not game.get_motion(lamp.marker.spawned_id):return false
    state=link.joint_state(0)
    print("LIVE RESTORED ",state)
    if link.inspect_rig().break_limits[0]!=Vector2(400000,300000):return false
    if absf(state.travel+.5)>.002 or state.motor_speeds.x!=-1.5 or state.motor_limits.x!=300 or game.read_entity(slot).has_shell():return false
    if absf(state.twist+.18)>.006 or absf(state.twist_lower+.18)>.0001 or absf(state.twist_upper-.2)>.0001:return false
    if absf(state.motor_speeds.y+1.3)>.001 or state.motor_limits.y!=500:return false
    return await chains()

func cycle_alife(link:GammaR4Object,lamp:GammaR4Object,persist:bool) -> bool:
    var policy:=GammaR4Gameplay.new()
    game.add_child(policy)
    var drawer:=link.tracked_identity()
    var light:=lamp.tracked_identity()
    var a:=game.resolve_id(drawer)
    var b:=game.resolve_id(light)
    if not policy.set_simulation_policy(a,false,true) or not policy.set_simulation_policy(b,false,true):return false
    for tick in 300:
        await get_tree().physics_frame
        if not link.online and not lamp.online and not game.read_entity(a) and not game.read_entity(b) and not game.get_motion(a) and not game.get_motion(b):break
    print("PROPS OFFLINE ",a," => ",game.resolve_id(drawer)," ",b," => ",game.resolve_id(light)," client ",link.online," ",lamp.online)
    if link.online or lamp.online or game.read_entity(a) or game.read_entity(b) or game.get_motion(a) or game.get_motion(b):return false
    if link.drive_joint(0,0,1,300) or lamp.set_lamp_enabled(true):return false
    if persist:
        if not saves.save_world(60):return false
        while saves.is_busy():await get_tree().process_frame
        if saved!=[60] or not failures.is_empty():return false
        if not saves.load_world(60):return false
        while saves.is_busy():await get_tree().process_frame
        if loaded!=[60] or not failures.is_empty():return false
        saved.clear()
        loaded.clear()
        for tick in 30:await get_tree().physics_frame
        print("PROPS OFFLINE RESTORED ",link.tracked_id()," ",lamp.tracked_id()," client ",link.online," ",lamp.online)
        if link.online or lamp.online or game.read_entity(game.resolve_id(drawer)) or game.read_entity(game.resolve_id(light)):return false
        if link.marker.spawned_identity!=drawer or lamp.marker.spawned_identity!=light:return false
    a=game.resolve_id(drawer)
    b=game.resolve_id(light)
    if a<=0 or b<=0 or not policy.set_simulation_policy(a,true,false) or not policy.set_simulation_policy(b,true,false):return false
    for tick in 360:
        await get_tree().physics_frame
        if link.online and lamp.online and game.get_motion(game.resolve_id(drawer)) and game.get_motion(game.resolve_id(light)):break
    var state:=link.joint_state(0)
    print("PROPS ONLINE ",link.tracked_id()," ",lamp.tracked_id()," client ",link.online," ",lamp.online," lamp ",lamp.lamp_state()," drive ",state)
    if link.tracked_identity()!=drawer or lamp.tracked_identity()!=light or not link.online or not lamp.online:return false
    if not link.has_native_assembly() or not lamp.has_native_assembly() or not lamp.rig_bone() or lamp.lamp_state()!=0:return false
    if not state.has("travel") or absf(state.travel+.5)>.002 or absf(state.twist+.18)>.006:return false
    if state.motor_speeds.distance_to(Vector3(-1.5,-1.3,0))>.001 or state.motor_limits!=Vector3(300,500,0):return false
    policy.queue_free()
    return true

func cycle_area(link:GammaR4Object,lamp:GammaR4Object) -> bool:
    var eye:=scene.get_observer()
    var start:=eye.global_position
    var a:=link.marker.spawned_id
    var b:=lamp.marker.spawned_id
    var first:=game.get_motion(a).get_instance_id()
    var second:=game.get_motion(b).get_instance_id()
    var axis:Vector3=link.joint_state(0).axis
    eye.global_position=start+Vector3(6.95,0,0)
    for tick in 60:
        await get_tree().physics_frame
        if not game.get_motion(a) and not game.get_motion(b):break
    print("AREA LEFT ",game.get_motion(a)," ",game.get_motion(b)," player ",game.get_motion(0))
    if game.get_motion(a) or game.get_motion(b) or not game.get_motion(0):return false
    if not link.has_native_assembly() or not lamp.has_native_assembly() or lamp.lamp_state()!=0:return false
    if not link.set_joint_break_limits(0,400000,300000) or lamp.set_joint_break_limits(0,0,3):return false
    if link.inspect_rig().break_limits[0]!=Vector2(400000,300000):return false
    if lamp.set_guide_twist(0,-.2,.2) or lamp.drive_joint(0,0,1,100):return false
    var graph:=Node.new()
    graph.set_script(load("res://parked-guide-test.torch"))
    game.add_child(graph)
    graph.queue_free()
    if game.get_motion(a) or link.drive_joint(0,2,1,10) or link.drive_joint(5,0,1,10):return false
    eye.global_position=start
    for tick in 180:
        await get_tree().physics_frame
        if game.get_motion(a) and game.get_motion(b):break
    if not game.get_motion(a) or not game.get_motion(b):return false
    if first==game.get_motion(a).get_instance_id() or second==game.get_motion(b).get_instance_id():return false
    var state:=link.joint_state(0)
    print("AREA RETURN ",state," light ",lamp.lamp_state())
    if not state.has("twist") or absf(state.twist_lower+.18)>.0001 or absf(state.motor_speeds.y+1.3)>.001:return false
    for tick in 36:await get_tree().physics_frame
    state=link.joint_state(0)
    print("AREA TWIST ",state.twist)
    if absf(state.twist+.18)>.006:return false
    return state.has("travel") and absf(state.travel+.5)<.002 and axis.dot(state.axis)>.9999 and state.motor_speeds.x==-1.5 and state.motor_limits.x==300 and lamp.lamp_state()==0

func chains() -> bool:
    var visual:="dynamics/light/light_illicha_1"
    var hanging:=await place("Hanging",visual,GammaR4Spawn.PhysicsMode.FIXED_CHAIN,Vector3(254.2,22.1,-552.824))
    if not hanging:return false
    var falling:=await place("Falling",visual,GammaR4Spawn.PhysicsMode.FREE_CHAIN,Vector3(254.8,22.1,-548.824))
    if not falling:return false
    var fixed:=hanging.inspect_rig()
    var free:=falling.inspect_rig()
    if fixed.bones!=PackedInt32Array([0,1,2,3]) or free.bones!=fixed.bones or fixed.joints.size()!=4 or free.joints.size()!=3:return false
    if fixed.joint_children[0]!=-1 or free.joint_children.has(-1) or absf(fixed.total_mass-12.5)>.001 or absf(free.total_mass-12.5)>.001:return false
    for i in fixed.joints.size():
        if fixed.joints[i]!=3 or absf(fixed.joint_lower[i].x+PI/2)>.001 or absf(fixed.joint_upper[i].x-PI/2)>.001:return false
    var point:Vector3=hanging.joint_state(0).anchor_b
    if point.distance_to(hanging.marker.global_position)>.0002 or not failures.is_empty():return false
    var root:=falling.rig_bone(free.bones[0])
    var height:=root.global_position.y
    var end:=hanging.rig_bone(fixed.bones[-1])
    var start:=end.global_position
    if hanging.rig_bone(4) or falling.rig_bone(4):return false
    var contacts:=[]
    for bone in fixed.bones:
        var body:=hanging.rig_bone(bone)
        body.max_contacts_reported=8
        body.contact_monitor=true
        body.body_entered.connect(func(hit):contacts.append(hit.name))
    var floor_hits:=[]
    for bone in free.bones:
        var body:=falling.rig_bone(bone)
        body.max_contacts_reported=8
        body.contact_monitor=true
        body.body_entered.connect(func(hit):
            if hit is StaticBody3D:floor_hits.push_back(hit.name))
    if not hanging.apply_rig_impulse(Vector3(1.5,0,0),fixed.bones[-1]):return false
    var gap:=0.0
    var swing:=0.0
    for tick in 24:
        await get_tree().physics_frame
        var state:=hanging.joint_state(0)
        gap=maxf(gap,point.distance_to(state.anchor_a))
        swing=maxf(swing,end.global_position.distance_to(start))
    print("CHAIN gap ",gap," swing ",swing," drop ",height-root.global_position.y)
    var drop:=height-root.global_position.y
    for tick in 60:
        await get_tree().physics_frame
        if not floor_hits.is_empty():break
    print("CHAIN floor ",floor_hits," final ",root.global_position," suspension contacts ",contacts)
    if not floor_hits.has(&"StaticGeometry") or gap>=.01 or swing<=.005 or drop<=.3 or not failures.is_empty():return false
    return await split_chain(hanging)

func split_chain(link:GammaR4Object) -> bool:
    var key:=link.tracked_identity()
    var id:=link.tracked_id()
    var rig:=link.inspect_rig()
    print("STRENGTH ",rig.break_limits)
    if not link.rig_component(3).anchored or link.grab_rig(3) or link.grab_rig():return false
    if not link.rig_component(65534).is_empty():return false
    if rig.break_limits[2]!=Vector2(1000000,0) or not rig.broken_joints.is_empty():return false
    if link.set_joint_break_limits(32,1,0) or link.set_joint_break_limits(0,-1,0) or link.set_joint_break_limits(1,NAN,1):return false
    var breaks:=[]
    game.rig_fractured.connect(func(slot,joint,force,torque):
        if slot==id:breaks.append([joint,force,torque]))
    var parent:=link.rig_bone(1)
    var child:=link.rig_bone(2)
    var tip:=link.rig_bone(3)
    var height:=child.global_position.y
    var graph:=Node.new()
    graph.set_script(load("res://fracture-test.torch"))
    game.add_child(graph)
    graph.queue_free()
    if link.inspect_rig().break_limits[2]!=Vector2(.25,0):return false
    if not link.apply_rig_impulse(Vector3(2,-1,0),3):return false
    for tick in 45:
        await get_tree().physics_frame
        if not breaks.is_empty():break
    print("SPLIT ",breaks," mask ",link.inspect_rig().broken_joints)
    if breaks.size()!=1 or breaks[0][0]!=2 or breaks[0][1]<=.25:return false
    if not link.is_joint_broken(2) or not link.joint_state(2).is_empty() or link.set_joint_break_limits(2,0,0) or link.drive_joint(2,0,1,1):return false
    if child!=link.rig_bone(2) or tip!=link.rig_bone(3) or parent!=link.rig_bone(1):return false
    if not child.linear_velocity.is_finite() or not tip.linear_velocity.is_finite():return false
    for tick in 40:await get_tree().physics_frame
    var after:=link.inspect_rig()
    print("SEPARATED drop ",height-child.global_position.y," mass ",after.total_mass," events ",breaks.size())
    if height-child.global_position.y<.15 or absf(after.total_mass-rig.total_mass)>.001 or breaks.size()!=1:return false
    if link.joint_state(0).is_empty() or link.joint_state(1).is_empty() or link.joint_state(3).is_empty():return false
    if game.read_entity(id).has_shell() or not saves.save_world(60):return false
    while saves.is_busy():await get_tree().process_frame
    if saved.back()!=60 or not failures.is_empty() or not saves.load_world(60):return false
    while saves.is_busy():await get_tree().process_frame
    for tick in 150:
        await get_tree().physics_frame
        if link.online and link.rig_bone(2):break
    if not link.online or link.tracked_identity()!=key or not link.rig_bone(2):return false
    var restored:=link.inspect_rig()
    print("SPLIT LOADED ",restored.broken_joints," limits ",restored.break_limits," mass ",restored.total_mass)
    if not link.is_joint_broken(2) or not link.joint_state(2).is_empty() or link.joint_state(3).is_empty():return false
    if restored.break_limits!=after.break_limits or restored.bones!=after.bones or absf(restored.total_mass-after.total_mass)>=.001 or breaks.size()!=1 or not failures.is_empty():return false
    return await lift_fragment(link)

func lift_fragment(link:GammaR4Object) -> bool:
    var id:=link.tracked_id()
    var piece:=link.rig_component(3)
    var trapped:=link.rig_component(1)
    print("FRAGMENTS ",piece," ",trapped," eye ",game.eye_position()," tip ",link.rig_bone(3).global_position)
    if piece.root_bone!=2 or piece.bones!=PackedInt32Array([2,3]) or piece.anchored or absf(piece.mass-6.25)>.001:return false
    if not trapped.anchored or trapped.bones!=PackedInt32Array([0,1]) or link.grab_rig(1):return false
    game.grab_reach=4.0
    game.grab_rig_mass_limit=6
    if not link.grab_rig(3):return false
    for tick in 3:await get_tree().physics_frame
    if game.held_body()!=-1 or game.runtime.player_grip()!=-1:return false
    game.grab_rig_mass_limit=7
    if not link.grab_rig(3):return false
    var tip:=link.rig_bone(3)
    var start:=tip.global_position
    for tick in 10:await get_tree().physics_frame
    print("LIFT ",link.held_bone()," mass ",link.held_mass()," travel ",start.distance_to(tip.global_position))
    if link.held_bone()!=3 or absf(link.held_mass()-6.25)>.001 or start.distance_to(tip.global_position)<.02:return false
    if not link.set_joint_break_limits(3,.1,0) or not link.apply_rig_impulse(Vector3(0,1.5,0),3):return false
    for tick in 12:
        await get_tree().physics_frame
        if link.is_joint_broken(3):break
    print("LIFT SPLIT ",link.held_mass()," kg ",link.rig_component(3))
    if not link.is_joint_broken(3) or absf(link.held_mass()-3.125)>.001 or link.held_bone()!=3:return false
    if link.rig_component(2).bones!=PackedInt32Array([2]) or link.rig_component(3).root_bone!=3:return false
    if game.held_body()!=id or not failures.is_empty():return false
    var key:=link.tracked_identity()
    # Saving a held fragment must restore the grip on this bone even though
    # the original rig root remains suspended and cannot be picked up.
    saved.clear()
    loaded.clear()
    if not saves.save_world(60):return false
    while saves.is_busy():await get_tree().process_frame
    if saved!=[60] or not failures.is_empty() or not link.drop_body() or link.held_mass()!=0.0:return false
    if not saves.load_world(60):return false
    while saves.is_busy():await get_tree().process_frame
    for tick in 60:
        await get_tree().physics_frame
        if not failures.is_empty() or link.online:break
    print("LIFT RESTORED ",loaded," ",failures," bone ",link.held_bone()," kg ",link.held_mass())
    if loaded!=[60] or not failures.is_empty() or key!=link.tracked_identity() or link.held_bone()!=3:return false
    if not link.is_joint_broken(2) or not link.is_joint_broken(3) or not link.rig_component(1).anchored:return false
    if absf(link.held_mass()-3.125)>=.001 or not link.drop_body() or link.held_mass()!=0.0:return false
    if not await stream_fragments(link):return false
    return await break_arch()

func stream_fragments(link:GammaR4Object) -> bool:
    var eye:=scene.get_observer()
    var start:=eye.global_position
    var slot:=link.tracked_id()
    var holder:=game.get_motion(slot)
    var key:=link.tracked_identity()
    var tip:=link.rig_bone(3)
    var top:=link.rig_bone(0)
    var anchor:Vector3=link.joint_state(0).anchor_b
    var target:=start+Vector3(10,2,0)
    tip.global_position=target
    tip.linear_velocity=Vector3(0,1.5,0)
    tip.angular_velocity=Vector3(0,.8,0)
    for tick in 15:
        await get_tree().physics_frame
        if not link.rig_bone(3):break
    var parked:=link.inspect_rig()
    print("ISLAND TIP OUT ",parked.resident_bones," velocity ",parked.bone_linear_velocities[3])
    if link.rig_bone(3) or link.rig_component(3).resident or link.rig_bone()!=top or not link.rig_component(1).resident:return false
    if parked.bone_poses[3].origin.distance_to(target)>.4 or parked.bone_linear_velocities[3].y<.5:return false
    for tick in 6:await get_tree().physics_frame
    if link.inspect_rig().bone_poses[3]!=parked.bone_poses[3]:return false
    eye.global_position=target
    for tick in 25:
        await get_tree().physics_frame
        if link.rig_bone(3) and not link.rig_bone(0):break
    var far:=link.rig_bone(3)
    print("ISLAND TIP IN ",link.inspect_rig().resident_bones," holder ",game.get_motion(slot)==holder)
    if not far or far.linear_velocity.y<.3 or far.angular_velocity.y<.3:return false
    if game.get_motion(slot)!=holder or link.rig_bone() or link.rig_bone(1) or not link.joint_state(0).is_empty():return false
    if not link.set_joint_break_limits(1,50000,0):return false
    # The same holder brings back the anchored pair and its world joint.
    eye.global_position=start
    for tick in 25:
        await get_tree().physics_frame
        if link.rig_bone(0) and not link.rig_bone(3):break
    if game.get_motion(slot)!=holder or not link.rig_bone(1) or link.rig_bone()!=link.rig_bone(0):return false
    if link.joint_state(0).is_empty() or link.joint_state(1).is_empty():return false
    if anchor.distance_to(link.joint_state(0).anchor_b)>.001 or link.inspect_rig().break_limits[1]!=Vector2(50000,0):return false
    eye.global_position=start+Vector3(0,0,11)
    for tick in 30:
        await get_tree().physics_frame
        if not game.get_motion(slot):break
    if game.get_motion(slot) or not link.inspect_rig().resident_bones.is_empty():return false
    eye.global_position=target
    for tick in 180:
        await get_tree().physics_frame
        if link.rig_bone(3):break
    print("ISLAND RECLAIM ",link.inspect_rig().resident_bones," reach ",game.current.fracture_reach.get(slot))
    if not link.rig_bone(3) or link.rig_bone() or link.tracked_identity()!=key:return false
    eye.global_position=start
    for tick in 90:
        await get_tree().physics_frame
        if game.get_motion(0) and link.rig_bone(0):break
    return game.get_motion(0)!=null and link.rig_bone(0)!=null and failures.is_empty()

func break_arch() -> bool:
    var hits:=[]
    game.rig_fractured.connect(func(slot,joint,force,torque):
        hits.append([slot,joint,force,torque,Engine.get_physics_frames()]))
    var link:=await place("Arch","dynamics/scene_objects/hospital/part/hospital_arka_5_part_1",GammaR4Spawn.PhysicsMode.SKELETON,Vector3(259.1,22.1,-550.8))
    if not link:return false
    var id:=link.tracked_id()
    var state:=link.inspect_rig()
    print("LIVE WELD ",state.break_limits," ",state.total_mass," ",hits)
    if state.break_limits.size()!=2 or not hits.is_empty():return false
    for value in state.break_limits:
        if value!=Vector2(50,50):return false
    if not link.apply_rig_impulse(Vector3.UP*200,0):return false
    for tick in 8:await get_tree().physics_frame
    print("LIVE WELD SPLIT ",hits," ",link.inspect_rig().broken_joints)
    if hits.size()!=2 or hits[0][4]!=hits[1][4] or hits[0][1]==hits[1][1]:return false
    for hit in hits:
        if hit[0]!=id or maxf(hit[2],hit[3])<=50 or not link.is_joint_broken(hit[1]):return false
    var total:=0.0
    for bone in 3:
        var part:=link.rig_component(bone)
        if part.anchored or part.bones!=PackedInt32Array([bone]):return false
        total+=part.mass
    return absf(total-state.total_mass)<.001 and failures.is_empty()
