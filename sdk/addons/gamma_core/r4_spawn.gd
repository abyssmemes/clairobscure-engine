extends Marker3D
class_name GammaR4Spawn

## Places one A-Life object per play session on the active level.
## The marker remains an authoring anchor even if the item is picked up.
const World = preload("res://addons/gamma_core/r4_world.gd")
signal spawned(id: int)
signal activated(id: int)
signal restored(id: int)
signal failed(reason: String)
@export var world: World
@export var section := "bandage"
@export var level_name := "zaton"
@export var auto_spawn := true
@export var snap_to_ground := true
@export_group("Physics Object")
## Use section physic_object. The path is relative to the game's meshes directory.
@export var physics_visual: String
enum PhysicsMode { FIXED_CHAIN=1, FREE_CHAIN=2, SKELETON=3 }
@export var physics_mode: PhysicsMode = PhysicsMode.SKELETON
## Total chain mass. Skeletal props use the mass authored on their OGF bones.
@export_range(0.1,10000,.1,"suffix:kg") var chain_mass:=10.0
@export_group("Breakable Joint")
## Select the joint index from inspect_rig(). Leave -1 to use authored OGF limits.
@export_range(-1,31) var break_joint_index:=-1
## Zero disables this limit. Pin joints only support force.
@export_range(0,1000000,.01,"or_greater","suffix:N") var break_force:=0.0
@export_range(0,1000000,.01,"or_greater","suffix:N·m") var break_torque:=0.0
@export_group("Sliding Guide")
## Select a joint on a skeletal prop. -1 keeps the original OGF limits.
@export_range(-1,31) var guide_index:=-1
@export_range(-180,0,.1,"radians_as_degrees") var twist_lower:=0.0
@export_range(0,180,.1,"radians_as_degrees") var twist_upper:=0.0
@export_group("Hanging Lamp")
## Use lights_hanging_lamp with a rigid OGF and a non-root emissive bone.
@export var lamp_bone:="bone_lamp"
@export_color_no_alpha var lamp_color:=Color.WHITE
@export_range(.01,100,.01) var lamp_brightness:=1.0
@export_range(.1,100,.1,"suffix:m") var lamp_range:=10.0
@export var lamp_shadows:=false
var spawned_identity: int = 0
var spawned_id: int:
    get:
        return world.resolve_id(spawned_identity) if is_instance_valid(world) else -1
var _token := 0
var _command := ""
var _region: GammaRegion3D

# Only validated identifiers and finite numbers are interpolated into this chunk.
const CREATE := """
local section, target = '%s', '%s'
if level.name() ~= target then error('Wrong active level') end
""" + preload("res://addons/gamma_core/r4_items.gd").VALIDATE + """
local mutants={SM_DOG_S=true,SM_BOARW=true,SM_FLESH=true,SM_P_DOG=true,SM_BLOOD=true,
    SM_BURER=true,SM_CHIMS=true,SM_CONTR=true,SM_GIANT=true,SM_SNORK=true,SM_TUSHK=true,
    SM_DOG_P=true,SM_POLTR=true,SM_CAT_S=true,SM_IZLOM=true,SM_ZOMBI=true}
local character=cls=='AI_STL_S' or mutants[cls]
if mutants[cls] then
    if cls=='SM_POLTR' and not ini:line_exist(section,'type') then error('Missing poltergeist type') end
    if not ini:line_exist(section,'visual') or not ini:line_exist(section,'species') then error('Incomplete mutant section') end
elseif not character then validate_item() end
local x,y,z = %.8f,%.8f,%.8f
local node,ground = gre_level_vertex(x,y,z)
local graph = cross_table():vertex(node):game_vertex_id()
if not game_graph():valid_vertex_id(graph) then error('No game vertex') end
if %s then y = ground + (character and 0.03 or 0.12) end
local item = alife():create(section,vector():set(x,y,z),node,graph)
if not item then error('Item creation failed') end
return assert(level.gamma_id(item.id))
"""

func _ready():
    var cursor:=get_parent()
    while cursor:
        if cursor is GammaRegion3D and not _region:
            var content:Node3D=cursor.get_content()
            if content and (content==self or content.is_ancestor_of(self)):_region=cursor
        if cursor is World:
            if not world:world=cursor
            break
        cursor=cursor.get_parent()
    if not world:
        _reject("GammaR4Spawn requires a GammaR4World")
        return
    if _region and GammaWorld3D.find_world(_region)!=GammaWorld3D.find_world(world):
        _reject("A-Life markers and their region must share the same world")
        return
    world._markers[get_instance_id()]=weakref(self)
    world.stopped.connect(_clear_spawn)
    world.level_activated.connect(_on_level)
    _on_level(world.active_level_name())

func _exit_tree():
    if is_instance_valid(world):
        world._markers.erase(get_instance_id())
        if world.level_activated.is_connected(_on_level):world.level_activated.disconnect(_on_level)
        if world.stopped.is_connected(_clear_spawn):world.stopped.disconnect(_clear_spawn)
        _clear_spawn()
    _region=null
    request_ready()

func _submitted(token:int):
    _token=token
    # A submitted command can still create an A-Life object. Keep its marker
    # until the reply has supplied a persistent identity for the page.
    if _region:_region.hold_content(self,true)

func _clear_spawn():
    if _token and is_instance_valid(_region):_region.hold_content(self,false)
    _token=0
    _command=""
    spawned_identity=0
    if world.object_entered.is_connected(_entered):world.object_entered.disconnect(_entered)

func _save_binding(activating:bool):
    if _region and not _region.bind_spawn(self,level_name,section,spawned_identity,activating):
        _reject("Cannot bind A-Life marker to its region")

func _resume_region() -> bool:
    if not _region or spawned_identity:return false
    var state:=_region.spawn_binding(self)
    if state.is_empty():return false
    if state.level!=level_name or state.section!=section:
        # A graph may still set the section in spawn_physics or spawn_lamp.
        if auto_spawn:_reject("Region marker section or level changed")
        return auto_spawn
    _rebind(state.identity)
    if state.activating and is_inside_tree() and spawned_identity:
        _await_activation()
    return true

func _on_level(active: String):
    if not is_inside_tree() or active.is_empty():return
    if _resume_region():return
    # A consumed item can still have a saved key with no live slot.
    if auto_spawn and not spawned_identity:
        if not level_name.is_valid_ascii_identifier() or level_name.length()>63:
            _reject("Invalid spawn level")
        elif active==level_name:
            spawn()

func _reject(reason: String):
    push_warning(reason)
    failed.emit(reason)

const CREATE_PHYSICS := """
if level.name() ~= '%s' then error('Wrong active level') end
return assert(level.gamma_id(gre_spawn_physics(%.8f,%.8f,%.8f,'%s',%d,%.8f,%.8f,%s%s,%.10f,%.10f)))
"""

func _mesh_key() -> String:
    var path:=physics_visual.to_lower().replace("\\","/").trim_prefix("meshes/").trim_suffix(".ogf")
    if path.is_empty() or path.length()>180:return ""
    for part in path.split("/"):
        if part.is_empty():return ""
        for c in part:
            if not c in "abcdefghijklmnopqrstuvwxyz0123456789_-":return ""
    return path

## Queue a single authored A-Life prop. Activation and failure use the marker's signals.
func spawn_physics(visual:String, mode:PhysicsMode=PhysicsMode.SKELETON, mass_kg:float=10.0) -> void:
    if _token or not _command.is_empty() or spawned_identity:return
    section="physic_object"
    physics_visual=visual
    physics_mode=mode
    chain_mass=mass_kg
    spawn()

func spawn_lamp(visual:String, bone:String="bone_lamp") -> void:
    if _token or not _command.is_empty() or spawned_identity:return
    section="lights_hanging_lamp"
    physics_visual=visual
    lamp_bone=bone
    physics_mode=PhysicsMode.SKELETON
    spawn()

func spawn() -> void:
    if _token or not _command.is_empty() or spawned_id >= 0:
        return
    if not is_instance_valid(world) or world.current.is_empty() or world._resuming:
        _reject("R4 world is not ready")
        return
    if not world.active_level_name().is_empty() and world.active_level_name()!=level_name:
        _reject("Wrong active level")
        return
    if _resume_region():return
    var p := world.to_local(global_position)
    if not p.is_finite() or not section.is_valid_ascii_identifier() or section.length()>63 or not level_name.is_valid_ascii_identifier() or level_name.length()>63:
        _reject("Invalid position, level or item section")
        return
    var snap:="true" if snap_to_ground else "false"
    if section=="physic_object" or section=="lights_hanging_lamp":
        var key:=_mesh_key()
        var facing:=world.global_basis.inverse()*global_basis
        if key.is_empty() or not facing.is_finite() or not facing.get_scale().is_equal_approx(Vector3.ONE) or not facing.is_conformal() or facing.determinant()<=0:
            _reject("Expected a rigid OGF path and an unscaled marker")
            return
        if not is_finite(chain_mass) or chain_mass<.1 or chain_mass>10000 or physics_mode<1 or physics_mode>3:
            _reject("Invalid chain mass or physics mode")
            return
        if section=="physic_object" and guide_index!=-1 and (physics_mode!=PhysicsMode.SKELETON or guide_index<0 or guide_index>=32 or not is_finite(twist_lower) or not is_finite(twist_upper) or twist_lower < -PI or twist_lower>0 or twist_upper<0 or twist_upper>PI):
            _reject("Invalid sliding guide index, mode or twist limits")
            return
        if break_joint_index< -1 or break_joint_index>=32 or not is_finite(break_force) or not is_finite(break_torque) or break_force<0 or break_torque<0:
            _reject("Invalid breakable joint index or limit")
            return
        var options:=""
        if section=="lights_hanging_lamp":
            if not lamp_bone.is_valid_ascii_identifier() or lamp_bone.length()>63 or physics_mode!=PhysicsMode.SKELETON:
                _reject("Expected a lamp bone and Skeleton mode")
                return
            if not Vector3(lamp_color.r,lamp_color.g,lamp_color.b).is_finite() or not is_finite(lamp_brightness) or lamp_brightness<=0 or lamp_brightness>100 or not is_finite(lamp_range) or lamp_range<.1 or lamp_range>100:
                _reject("Invalid lamp color, range or brightness")
                return
            options=",'%s',%d,%.8f,%.8f,%s"%[lamp_bone,(lamp_color.to_rgba32()>>8)&0xffffff,lamp_brightness,lamp_range,"true" if lamp_shadows else "false"]
        # X-Ray setXYZ uses YXZ with the opposite bank after mirroring Z.
        var angles:=facing.get_euler(EULER_ORDER_YXZ)
        _command=CREATE_PHYSICS % [level_name,p.x,p.y,-p.z,key,physics_mode,chain_mass,angles.y,snap,options,angles.x,-angles.z]
    else:
        _command = CREATE % [section,level_name,p.x,p.y,-p.z,snap]
    world._queue_placement(self)

func _reply(token: int, result: Dictionary):
    if not _token or token!=_token:
        return
    if _region:_region.hold_content(self,false)
    _token = 0
    _command = ""
    if result.status or result.text.length()!=16 or not result.text.is_valid_hex_number(false):
        _reject("R4 spawn failed for %s: %s" % [section,result.text])
        return
    spawned_identity = result.text.hex_to_int()
    var slot := spawned_id
    if slot<=0:
        _reject("Missing spawn identity")
        return
    _save_binding(true)
    spawned.emit(slot)
    if is_instance_valid(world) and is_inside_tree() and spawned_identity:_await_activation()

func _await_activation():
    var slot:=spawned_id
    if slot<=0:return
    if world.has_active_object(slot) and world.objects[slot].identity==spawned_identity:
        _activate(slot)
    else:
        world.object_entered.connect(_entered)

func _activate(slot:int):
    # Apply an inspector override once. A loaded object owns its saved limits.
    if section=="physic_object" and guide_index>=0:
        if not world.set_guide_twist(slot,guide_index,twist_lower,twist_upper):
            _reject("Spawned object has no matching sliding guide")
            return
    if section in ["physic_object","lights_hanging_lamp"] and break_joint_index>=0:
        if not world.set_joint_break_limits(slot,break_joint_index,break_force,break_torque):
            _reject("Failed to configure breakable prop joint")
            return
    _save_binding(false)
    activated.emit(slot)

func _entered(id: int, active_section: String):
    if id!=spawned_id:
        return
    world.object_entered.disconnect(_entered)
    if active_section==section:
        _activate(id)
    else:
        _reject("A-Life ID reused before activation")

func _rebind(identity: int):
    if world.object_entered.is_connected(_entered):
        world.object_entered.disconnect(_entered)
    spawned_identity = identity
    restored.emit(spawned_id)
