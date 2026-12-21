extends Node

func _ready():
    run.call_deferred()

func run():
    var ok:=await exercise() and await original()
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
