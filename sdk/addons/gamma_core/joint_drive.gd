extends Node
class_name GammaJointDrive3D

## Attach below a HingeJoint3D or Generic6DOFJoint3D, or assign a scene joint.
## A guide slides along local X. Set a twist range to allow rotation about X too.
enum Drive { HINGE, GUIDE, ANGULAR_X, ANGULAR_Y, ANGULAR_Z }

@export var joint:Joint3D
@export var mode:Drive=Drive.HINGE
@export var start_enabled:=true
@export var target_speed:=1.0
@export_range(0,10000,0.1,"or_greater") var max_effort:=10.0
@export_group("Guide")
@export_range(-100,0,.01,"or_less","suffix:m") var lower:=-.5
@export_range(0,100,.01,"or_greater","suffix:m") var upper:=.5

@export_range(-180,0,.1,"radians_as_degrees") var twist_lower:=0.0
@export_range(0,180,.1,"radians_as_degrees") var twist_upper:=0.0
@export var twist_speed:=0.0
@export_range(0,10000,.1,"or_greater") var max_torque:=0.0

signal drive_changed(speed:float, effort:float)
signal twist_changed(speed:float, torque:float)
var _running:=false

func _ready():
    if not joint:joint=get_parent() as Joint3D
    if not is_instance_valid(joint):return
    if mode==Drive.GUIDE:
        if not joint is Generic6DOFJoint3D or lower>upper:return
        if not GammaR4Runtime.configure_guide(joint,lower,upper,twist_lower,twist_upper):return
        if start_enabled and max_torque>0:set_twist_target(twist_speed,max_torque)
    if start_enabled:set_target(target_speed,max_effort)

func _apply(speed:float, effort:float) -> bool:
    if not is_instance_valid(joint) or joint.is_queued_for_deletion():return false
    if mode==Drive.HINGE:
        if not joint is HingeJoint3D:return false
    elif not joint is Generic6DOFJoint3D:return false
    var axis:=maxi(0,mode-Drive.ANGULAR_X)
    if not GammaR4Runtime.set_joint_drive(joint,axis,speed,effort,mode==Drive.GUIDE):return false
    _running=effort>0
    _wake()
    return true

func _wake():
    for path in [joint.node_a,joint.node_b]:
        if path.is_empty():continue
        var body:=joint.get_node_or_null(path) as RigidBody3D
        if body and not body.freeze:body.sleeping=false

func set_target(speed:float, effort:float) -> bool:
    if not _apply(speed,effort):return false
    target_speed=speed
    max_effort=effort
    drive_changed.emit(speed,effort)
    return true

func release_drive() -> bool:
    if not _apply(0,0):return false
    drive_changed.emit(0,0)
    return true

func resume_drive() -> bool:
    return set_target(target_speed,max_effort)

func is_driving() -> bool:
    return _running and is_instance_valid(joint) and not joint.is_queued_for_deletion()

## Independent guide motor in rad/s and N·m. Zero torque leaves the linear motor alone.
func set_twist_target(speed:float, torque:float) -> bool:
    if mode!=Drive.GUIDE or not is_instance_valid(joint) or not joint.has_meta(&"gamma_guide"):return false
    if not GammaR4Runtime.set_joint_drive(joint,0,speed,torque,false):return false
    twist_speed=speed
    max_torque=torque
    _wake()
    twist_changed.emit(speed,torque)
    return true
