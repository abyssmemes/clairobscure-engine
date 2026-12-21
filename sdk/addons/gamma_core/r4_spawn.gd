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
var spawned_identity: int = 0
var spawned_id: int:
    get:
        return world.resolve_id(spawned_identity) if is_instance_valid(world) else -1
var _token := 0
var _command := ""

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
    if not world:
        world = get_parent() as World
    if not world:
        _reject("GammaR4Spawn requires a GammaR4World")
        return
    world._markers.append(weakref(self))
    world.stopped.connect(_clear_spawn)
    world.new_game_starting.connect(_arm_spawn)
    if auto_spawn:
        if world.current.is_empty():
            world.world_ready.connect(spawn,CONNECT_ONE_SHOT)
        else:
            spawn()

func _clear_spawn():
    _token=0
    _command=""
    spawned_identity=0
    if world.object_entered.is_connected(_entered):world.object_entered.disconnect(_entered)

func _arm_spawn():
    if auto_spawn and not world.world_ready.is_connected(spawn):
        world.world_ready.connect(spawn,CONNECT_ONE_SHOT)

func _reject(reason: String):
    push_warning(reason)
    failed.emit(reason)

func spawn() -> void:
    if _token or not _command.is_empty() or spawned_id >= 0:
        return
    if not is_instance_valid(world) or world.current.is_empty() or world._resuming:
        _reject("R4 world is not ready")
        return
    var p := world.to_local(global_position)
    if not p.is_finite() or not section.is_valid_ascii_identifier() or section.length()>63 or not level_name.is_valid_ascii_identifier() or level_name.length()>63:
        _reject("Invalid position, level or item section")
        return
    _command = CREATE % [section,level_name,p.x,p.y,-p.z,"true" if snap_to_ground else "false"]
    world._queue_placement(self)

func _reply(token: int, result: Dictionary):
    if not _token or token!=_token:
        return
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
    spawned.emit(slot)
    if not is_instance_valid(world) or not is_inside_tree():
        return
    if world.has_active_object(slot) and world.objects[slot].identity==spawned_identity:
        activated.emit(spawned_id)
    else:
        world.object_entered.connect(_entered)

func _entered(id: int, active_section: String):
    if id!=spawned_id:
        return
    world.object_entered.disconnect(_entered)
    if active_section==section:
        activated.emit(id)
    else:
        _reject("A-Life ID reused before activation")

func _rebind(identity: int):
    if world.object_entered.is_connected(_entered):
        world.object_entered.disconnect(_entered)
    if world.world_ready.is_connected(spawn):
        world.world_ready.disconnect(spawn)
    spawned_identity = identity
    restored.emit(spawned_id)
