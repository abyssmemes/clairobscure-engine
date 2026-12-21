extends Node3D
class_name GammaR4Object

## Persistent ID follows one A-Life object. Network ID follows the current occupant of a slot.
## The server graph is authoritative when the local object goes offline.
const World = preload("res://addons/gamma_core/r4_world.gd")
@export var world: World
@export_enum("Network ID", "Spawn marker", "Squad commander", "Persistent ID") var source := 0
## 16 hexadecimal characters, as returned by level.gamma_id in Lua.
@export var persistent_key := ""
@export_range(0,65534) var object_id := 0
@export var marker: GammaR4Spawn
@export var squad: GammaR4Squad
## Default on entry until a graph or script issues an order. -1 leaves control with AI.
@export_range(-1,255,1) var initial_psy_phantoms:=-1
## An explicit order follows the A-Life identity and takes precedence on reload.
@export_enum("Unchanged:-1","Airborne:0","Solid:1") var initial_poltergeist_form:int=-1
signal target_changed(id: int)
var _expected := ""
@export var follow_position := true
## Optional passive GRE body for Area3D triggers. Reserve a separate layer.
@export_flags_3d_physics var trigger_layer := 0
@export_range(0.05,2.0,0.05,"suffix:m") var trigger_radius := 0.32
@export_range(-2.0,2.0,0.05,"suffix:m") var trigger_height := 0.85
## Only dedicated RigidBody3D layers. Keep them out of the passive sensor layer.
@export_flags_3d_physics var contact_mask := 0
@export_range(0.0,1.0,0.01) var restitution := 0.1
@export_range(0.1,10000.0,0.1) var max_impulse := 200.0
signal contact_impulse(id: int, other: RigidBody3D, impulse: Vector3)
var _query: PhysicsShapeQueryParameters3D
var _sensor: AnimatableBody3D
var _sphere: SphereShape3D
@export_range(0.1,30.0,0.1,"suffix:s") var server_interval := 1.0
signal online_changed(online: bool)
signal server_updated(data: Dictionary)
var online := false
var section := ""
var server := {}
var _elapsed := 0.0
var _token := 0
var _id := -1
var _identity := 0
var _registry: GammaWorld3D
var _key: StringName

func _ready():
    _registry = GammaWorld3D.find_world(self)
    if not world:
        var ancestor:=get_parent()
        while ancestor and not ancestor is World:ancestor=ancestor.get_parent()
        world = ancestor as World
    if not world:
        set_process(false)
        push_error("GammaR4Object needs a GammaR4World")
        return
    world.reply.connect(_reply)
    world.stopped.connect(_reset)

func _reset():
    _disable_sensor()
    _unregister()
    _token = 0
    _id = -1
    _identity = 0
    _elapsed = 0
    section = ""
    server = {}
    if online:
        online = false
        online_changed.emit(false)

func tracked_id() -> int:
    match source:
        0: return object_id if object_id>=0 and object_id<65535 else -1
        1:
            if is_instance_valid(marker) and marker.is_inside_tree() and marker.world==world and marker.spawned_id>0:
                return marker.spawned_id
        2:
            if is_instance_valid(squad) and squad.is_inside_tree() and squad.world==world and squad.squad_id>0 and squad.commander_id>0 and squad.commander_id<65535:
                return world.resolve_id(squad.commander_identity)
        3:
            if is_instance_valid(world) and persistent_key.length()==16 and persistent_key.is_valid_hex_number(false):
                return world.resolve_id(persistent_key.hex_to_int())
    return -1

func tracked_identity() -> int:
    if not is_instance_valid(world):return 0
    return world.persistent_id(tracked_id())

## A binding survives an offline switch, and never follows a replacement in the same slot.
func follow_identity(identity: int) -> bool:
    if identity<4294967296:return false
    persistent_key="%016x"%identity
    source=3
    return true

func follow_spawn(value: GammaR4Spawn) -> bool:
    if not is_instance_valid(value) or (world and value.world and world!=value.world):
        return false
    marker = value
    source = 1
    return true

func follow_commander(value: GammaR4Squad) -> bool:
    if not is_instance_valid(value) or (world and value.world and world!=value.world):
        return false
    squad = value
    source = 2
    return true

func _process(delta: float):
    if not is_instance_valid(world) or world.current.is_empty() or world._resuming:
        _disable_sensor()
        _unregister()
        return
    var id := tracked_id()
    var expected := marker.section if source==1 and id>0 else ""
    var identity:=world.persistent_id(id)
    if _id!=id or _expected!=expected or identity!=_identity:
        _reset()
        _id = id
        _identity = identity
        _expected = expected
        target_changed.emit(id)
    if id<0 or id!=tracked_id():
        return
    var data: Dictionary = world.objects.get(id,{})
    var present: bool = not data.is_empty() and data.identity==identity and (expected.is_empty() or data.section==expected)
    if present:
        section = data.section
        if follow_position:
            global_position = world.to_global(data.position)
    # Keep the passive overlap proxy on its dedicated layer for existing Area3D graphs.
    if present and trigger_layer!=0 and not world.get_body(id):
        _move_sensor(world.to_global(data.position))
    else:
        _disable_sensor()
    if present and is_instance_valid(_registry) and _key==&"":
        var key := world.registry_key(id,&"xr")
        if _registry.track_entity(key,self):
            _key = key
    elif not present:
        _unregister()
    if online!=present:
        online = present
        _elapsed = 0
        # A corpse can come online again after travel or loading a checkpoint.
        if online and (initial_psy_phantoms>=0 or initial_poltergeist_form>=0):
            var actor:=world.read_entity(id)
            if actor and actor.alive():
                if initial_psy_phantoms>=0 and world._psy_phantoms(id,5,initial_psy_phantoms)!=1:
                    push_warning("Cannot apply initial psy-dog phantom count")
                if initial_poltergeist_form>=0 and world._poltergeist_form(id,2+initial_poltergeist_form)!=initial_poltergeist_form:
                    push_warning("Cannot apply initial poltergeist form")
        online_changed.emit(online)
    _elapsed -= delta
    if not _token and _elapsed<=0:
        _token = world.query_alife(id)
        _elapsed = server_interval

func _reply(token: int, result: Dictionary):
    if not _token or _token!=token:
        return
    _token = 0
    if _id!=tracked_id() or _identity!=world.persistent_id(_id) or world._resuming:
        return
    server = result if result.status==0 and (_expected.is_empty() or result.text==_expected) else {}
    if not online:
        section = server.get("text","")
        if follow_position and not server.is_empty():
            global_position = world.to_global(server.position)
    server_updated.emit(server)

func track(id: int) -> bool:
    if id<0 or id>=65535:
        return false
    source = 0
    object_id = id
    return true

func _binding_matches() -> bool:
    return is_instance_valid(world) and _id>=0 and _id==tracked_id() and _identity==world.persistent_id(_id)

func read_entity(first: int=0) -> GammaGameEntity:
    if not _binding_matches():
        return null
    var row:=world.read_entity(_id,first)
    if not row or (not _expected.is_empty() and row.section()!=_expected):
        return null
    return row

func has_native_prop() -> bool:
    var row:=read_entity()
    return row!=null and row.has_native_prop()

func adopt_body(layer: int=1, mask: int=1) -> RigidBody3D:
    var row:=read_entity()
    if not row or not (row.has_shell() or row.has_native_prop()):return null
    var body:=world.adopt_body(_id,layer,mask)
    if body:_disable_sensor()
    return body

func get_body() -> RigidBody3D:
    return world.get_body(_id) if _binding_matches() else null

func release_body() -> bool:
    return get_body()!=null and world.release_body(_id)

func adopt_character(layer: int=4, mask: int=7) -> CharacterBody3D:
    if not read_entity():return null
    var body:=world.adopt_character(_id,layer,mask)
    if body:_disable_sensor()
    return body

func adopt_rig(layer: int=4, mask: int=7) -> Node3D:
    if not read_entity():return null
    var holder:=world.adopt_rig(_id,layer,mask)
    if holder:_disable_sensor()
    return holder

func drive_character(velocity: Vector3, jump: bool=false, jump_speed: float=5.0) -> bool:
    return _binding_matches() and world.drive_character(_id,velocity,jump,jump_speed)

func grab_rig(bone_id:int=-1) -> bool:
    return _binding_matches() and world.grab_rig(_id,bone_id)

## Query a physical bone from inspect_rig().bones, including parked assemblies.
func rig_component(bone_id:int) -> Dictionary:
    return world.rig_component(_id,bone_id) if _binding_matches() else {}

func held_mass() -> float:
    return world.held_mass() if _binding_matches() and world.held_body()==_id else 0.0

func held_bone() -> int:
    return world.held_bone() if _binding_matches() and world.held_body()==_id else -1

func drop_body() -> bool:
    return _binding_matches() and world.held_body()==_id and world.drop_body()

func character_exposure() -> Vector4:
    return world.character_exposure(_id) if _binding_matches() else Vector4.ZERO

func player_exposure() -> Vector4:
    return world.player_exposure() if _id==0 and _binding_matches() else Vector4.ZERO

func body_immersion(bone_id:int=-1) -> Dictionary:
    return world.body_immersion(_id,bone_id) if _binding_matches() else {}

func water_state() -> int:
    return world.water_state() if _id==0 and _binding_matches() else 0

func immersion_depth() -> float:
    return world.immersion_depth() if _id==0 and _binding_matches() else 0.0

func water_material() -> int:
    return world.water_material() if _id==0 and _binding_matches() else -1

func active_ladder() -> int:
    return world.active_ladder() if _id==0 and _binding_matches() else 0

func drive_ladder(id:int,direction:float,jump:bool=false) -> bool:
    return _id==0 and _binding_matches() and world.drive_ladder(id,direction,jump)

func uses_navigation() -> bool:
    var data:=read_entity()
    return data!=null and data.uses_navigation()

func navigation_step(displacement:Vector3) -> bool:
    return _id>0 and _binding_matches() and world.navigation_step(_id,displacement)

func lamp_state() -> int:
    return world.lamp_state(_id) if _id>0 and _binding_matches() else -1

func set_lamp_enabled(enabled:bool) -> bool:
    return _id>0 and _binding_matches() and world.set_lamp_enabled(_id,enabled)

func poltergeist_form() -> int:
    return world.poltergeist_form(_id) if _id>0 and _binding_matches() else -1

func manifest_poltergeist(solid:bool) -> bool:
    return _id>0 and _binding_matches() and world.manifest_poltergeist(_id,solid)

func set_psy_phantoms(count:int) -> bool:
    return _id>0 and _binding_matches() and world.set_psy_phantoms(_id,count)

func psy_phantom_count() -> int:
    return world.psy_phantom_count(_id) if _id>0 and _binding_matches() else -1

func psy_phantom_target() -> int:
    return world.psy_phantom_target(_id) if _id>0 and _binding_matches() else -2

func psy_phantom_limit() -> int:
    return world.psy_phantom_limit(_id) if _id>0 and _binding_matches() else -1

func psy_phantom_id(index:int) -> int:
    return world.psy_phantom_id(_id,index) if _id>0 and _binding_matches() else -1

func leap_to(marker_node:Node3D, seconds:float) -> bool:
    if _id<=0 or not _binding_matches():return false
    if not is_instance_valid(marker_node) or not marker_node.is_inside_tree() or marker_node.is_queued_for_deletion():return false
    return marker_node.get_world_3d()==world.get_world_3d() and world.monster_leap(_id,marker_node.global_position,seconds)

func is_leaping() -> bool:
    return _id>0 and _binding_matches() and world.monster_leaping(_id)

func rig_bone(bone_id:int=-1) -> RigidBody3D:
    if not is_instance_valid(world) or _id<0 or _id!=tracked_id():return null
    return world.rig_bone(_id,bone_id)

func apply_rig_impulse(impulse:Vector3, bone_id:int=-1) -> bool:
    return _binding_matches() and world.apply_rig_impulse(_id,impulse,bone_id)

func rig_joint(index:int) -> Joint3D:
    if not _binding_matches():return null
    return world.rig_joint(_id,index)

func has_native_assembly() -> bool:
    var row:=read_entity()
    return row!=null and row.has_native_rig() and not row.is_living()

## Inspect the last committed direct rig pose without changing Jolt ownership.
func inspect_rig() -> Dictionary:
    if not _binding_matches():return {}
    return world.inspect_motion(_id,true)

func joint_state(index:int) -> Dictionary:
    if not is_instance_valid(world) or _id<0 or _id!=tracked_id():return {}
    return world.joint_state(_id,index)

func set_joint_break_limits(index:int,force:float,torque:float) -> bool:
    return _binding_matches() and world.set_joint_break_limits(_id,index,force,torque)

func is_joint_broken(index:int) -> bool:
    return _binding_matches() and world.is_joint_broken(_id,index)

func set_guide_twist(index:int,lower:float,upper:float) -> bool:
    return _binding_matches() and world.set_guide_twist(_id,index,lower,upper)

func drive_joint(index:int, axis:int, speed:float, effort:float) -> bool:
    return _binding_matches() and world.drive_joint(_id,index,axis,speed,effort)

func set_character_gravity(enabled:bool) -> bool:
    return _binding_matches() and world.set_character_gravity(_id,enabled)

func character_gravity() -> int:
    if not _binding_matches():return -1
    return world.character_gravity(_id)

func floor_material() -> int:
    if not _binding_matches():return -1
    return world.floor_material(_id)

func sweep_character(destination:Vector3) -> Dictionary:
    if not _binding_matches():return {}
    return world.sweep_character(_id,destination)

func apply_character_impulse(impulse:Vector3) -> bool:
    return _binding_matches() and world.apply_character_impulse(_id,impulse)

func request_relocation(destination:Vector3) -> bool:
    return _binding_matches() and world.request_relocation(_id,destination)

func set_step_height(meters:float) -> bool:
    return _binding_matches() and world.set_step_height(_id,meters)

func set_impact_damage(scale:float) -> bool:
    return _binding_matches() and world.set_impact_damage(_id,scale)

func release_motion() -> bool:
    return _binding_matches() and world.release_motion(_id)

func apply_impulse(impulse: Vector3) -> bool:
    if not online or not _binding_matches() or not impulse.is_finite():
        return false
    return not world.physics_body(_id,impulse.limit_length(clampf(max_impulse,0.1,10000))).is_empty()

func _physics_process(_delta: float):
    if not contact_mask or not online or not _binding_matches() or world._resuming:
        return
    if world.get_body(_id) or world.get_motion(_id):return
    # Use the current server record instead of the throttled display snapshot.
    var record:=world.alife_record(_id)
    if not record.get("online",false) or record.section!=section:
        return
    if not _query:
        _query=PhysicsShapeQueryParameters3D.new()
        _query.shape=SphereShape3D.new()
    var sphere:=_query.shape as SphereShape3D
    if not is_equal_approx(sphere.radius,trigger_radius):
        sphere.radius=trigger_radius
    _query.transform=Transform3D(Basis.IDENTITY,record.position+Vector3.UP*trigger_height)
    _query.collision_mask=contact_mask
    var hit:=get_world_3d().direct_space_state.get_rest_info(_query)
    if hit.is_empty():return
    var other:=instance_from_id(hit.collider_id) as RigidBody3D
    if not other or other.freeze or other.is_queued_for_deletion():return
    var body:=world.physics_body(_id)
    if body.is_empty() or not is_finite(body.mass) or body.mass<=0.0:return
    var normal: Vector3=hit.normal
    var closing:=normal.dot(other.linear_velocity-body.velocity)
    if closing<=0.01:return
    var strength: float=(1.0+clampf(restitution,0,1))*closing/(1.0/body.mass+1.0/other.mass)
    var impulse:=normal*minf(strength,clampf(max_impulse,0.1,10000))
    if apply_impulse(impulse):
        other.apply_central_impulse(-impulse)
        contact_impulse.emit(_id,other,impulse)

func _move_sensor(point: Vector3):
    if not is_instance_valid(_sensor):
        _sensor = AnimatableBody3D.new()
        _sensor.name = "InteractionBody"
        _sensor.sync_to_physics = false
        _sensor.collision_mask = 0
        _sensor.collision_layer = 0
        var shape := CollisionShape3D.new()
        _sphere = SphereShape3D.new()
        shape.shape = _sphere
        _sensor.add_child(shape)
        add_child(_sensor,false,Node.INTERNAL_MODE_BACK)
        _sensor.top_level = true
    if not is_equal_approx(_sphere.radius,trigger_radius):
        _sphere.radius = maxf(0.05,trigger_radius)
    _sensor.global_position = point+Vector3.UP*trigger_height
    _sensor.collision_layer = trigger_layer

func _disable_sensor():
    if is_instance_valid(_sensor):
        _sensor.collision_layer = 0

func _unregister():
    if is_instance_valid(_registry) and _key!=&"":
        _registry.release_entity(_key,self)
    _key = &""
