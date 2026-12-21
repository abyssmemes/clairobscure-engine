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
    game.motion_policy=1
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
    mark.auto_spawn=false
    mark.snap_to_ground=false
    mark.position=where
    mark.rotation.y=.65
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
        if link.online or not failures.is_empty():break
    var id:=mark.spawned_id
    print("PHYSICS SPAWN ",label," id ",id," online ",link.online," errors ",failures)
    if not link.online:return null
    var row:=game.read_entity(id)
    var info:=game.inspect_motion(id,true)
    print("LIVE ASSEMBLY ",label," native ",link.has_native_assembly()," shell ",row.has_shell()," joints ",info.get("joints")," bones ",info.get("bones")," fixed ",info.get("fixed_bones"))
    if not link.has_native_assembly() or row.has_shell() or not game.adopt_rig(id,0,0):return null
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
    var link:=await place("AssemblyLink","dynamics/door/stol_8_ph_door",GammaR4Spawn.PhysicsMode.SKELETON,Vector3(253.8,20.01,-550.824))
    if not link:return false
    var state:=link.joint_state(0)
    print("LIVE GUIDE ",state)
    if not state.has("travel") or link.drive_joint(0,1,1,10) or not link.drive_joint(0,0,-1.5,300):return false
    for tick in 45:await get_tree().physics_frame
    state=link.joint_state(0)
    print("LIVE OPEN ",state)
    if absf(state.travel+.5)>.002:return false
    if link.lamp_state()!=-1 or link.set_lamp_enabled(false):return false
    var lamp:=await place("Lamp","meshes/Dynamics/light/light_illicha_1.ogf",GammaR4Spawn.PhysicsMode.SKELETON,Vector3(254.8,21.6,-550.824))
    if not lamp:return false
    var hanging:=lamp.inspect_rig()
    print("LIVE LAMP ",lamp.lamp_state()," rig ",hanging.joints," root ",hanging.fixed_bones)
    if lamp.lamp_state()!=1 or hanging.joints!=PackedInt32Array([0]) or hanging.fixed_bones!=PackedInt32Array([0]):return false
    var toggle:=Node.new()
    toggle.set_script(load("res://lamp-test.torch"))
    game.add_child(toggle)
    print("GRAPH LAMP ",lamp.lamp_state())
    toggle.queue_free()
    if lamp.lamp_state()!=0 or not lamp.set_lamp_enabled(false):return false
    var lamp_key:=lamp.marker.spawned_identity
    var key:=link.marker.spawned_identity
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
        if link.online and lamp.online and link.has_native_assembly() and lamp.has_native_assembly():break
    var slot:=link.marker.spawned_id
    print("GUIDE LOADED ",loaded," ",failures," active ",link.online," slot ",slot)
    if loaded!=[60] or not failures.is_empty() or link.marker.spawned_identity!=key or not link.has_native_assembly():return false
    print("LAMP RESTORED ",lamp.lamp_state()," key ",lamp.marker.spawned_identity," rig ",lamp.has_native_assembly())
    if lamp.marker.spawned_identity!=lamp_key or lamp.lamp_state()!=0 or not lamp.has_native_assembly() or not lamp.set_lamp_enabled(true):return false
    if not game.get_motion(slot) and not game.adopt_rig(slot,0,0):return false
    state=link.joint_state(0)
    print("LIVE RESTORED ",state)
    if absf(state.travel+.5)>.002 or state.motor_speeds.x!=-1.5 or state.motor_limits.x!=300 or game.read_entity(slot).has_shell():return false
    return await chains()

func chains() -> bool:
    var visual:="dynamics/light/light_illicha_1"
    var hanging:=await place("Hanging",visual,GammaR4Spawn.PhysicsMode.FIXED_CHAIN,Vector3(253.8,21.6,-550.824))
    if not hanging:return false
    var falling:=await place("Falling",visual,GammaR4Spawn.PhysicsMode.FREE_CHAIN,Vector3(254.8,21.6,-550.824))
    if not falling:return false
    var fixed:=hanging.inspect_rig()
    var free:=falling.inspect_rig()
    if fixed.bones.size()!=5 or free.bones!=fixed.bones or fixed.joints.size()!=5 or free.joints.size()!=4:return false
    if fixed.joint_children[0]!=-1 or free.joint_children.has(-1) or absf(fixed.total_mass-12.5)>.001 or absf(free.total_mass-12.5)>.001:return false
    for i in fixed.joints.size():
        if fixed.joints[i]!=3 or absf(fixed.joint_lower[i].x+PI/2)>.001 or absf(fixed.joint_upper[i].x-PI/2)>.001:return false
    var point:Vector3=hanging.joint_state(0).anchor_b
    var root:=falling.rig_bone(free.bones[0])
    var height:=root.global_position.y
    var end:=hanging.rig_bone(fixed.bones[-1])
    var start:=end.global_position
    if not hanging.apply_rig_impulse(Vector3(1.5,0,0),fixed.bones[-1]):return false
    var gap:=0.0
    var swing:=0.0
    for tick in 24:
        await get_tree().physics_frame
        var state:=hanging.joint_state(0)
        gap=maxf(gap,point.distance_to(state.anchor_a))
        swing=maxf(swing,end.global_position.distance_to(start))
    print("CHAIN gap ",gap," swing ",swing," drop ",height-root.global_position.y)
    return gap<.01 and swing>.005 and height-root.global_position.y>.3
