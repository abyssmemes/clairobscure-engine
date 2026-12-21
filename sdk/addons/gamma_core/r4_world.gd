extends Node3D
class_name GammaR4World

## GRE owns the lifetime of the playable world inside the native process.
## Start in the project's menu before creating a level, player or A-Life simulator.
@export var start_in_menu:=false
signal pause_changed(paused:bool)
var _boot_menu_pending:=false
var _owns_pause:=false
signal menu_entered
signal new_game_starting
signal runtime_closed
var _in_menu:=false
var _leaving:=false
## Use only trusted local projects. Lua runs in the live xrGame VM.
signal world_ready
## Fired on initial entry and after a checkpoint has rebound the scene's A-Life keys.
signal level_activated(level_name: String)
## Revision of the editor meshes present in the most recent R4 output. Zero restores GRE rendering.
signal geometry_presented(revision:int)
var _geometry_revision:=0
signal loading_started
signal loading_progress(fraction:float)
signal loading_finished
## Optional GRE canvas controls. Leave empty for a world without a loading overlay.
@export var loading_screen:Control
@export var loading_bar:Range
var _loading:=false
var _load_cycle:=0
var _load_fraction:=-1.0
signal simulation_advanced(tick: int, frame: int, time_ms: int)
signal script_event(topic: String, payload: String)
## Fired only on explicit readback. The image contains the world before the GRE canvas.
signal world_frame_captured(image: Image)
signal screenshot_saved(path: String, error: int)
@export_enum("PNG", "JPEG") var screenshot_format := 0
var _capture_pending := false
var _screenshot_pending := false
var last_step: Dictionary = {}
signal resident_changed(id: int, record: Dictionary)
signal resident_removed(id: int)
## The original server identity has left the registry, even if its slot was reused.
signal resident_retired(identity:int,last_id:int)
var _watched: Dictionary={}
signal collision_changed(cell: Vector3i, faces: int)
signal collision_unavailable
@export_enum("In GammaWorld3D", "Always", "Off") var static_collision := 0
@export_flags_3d_physics var static_layer := 1
## Build rigid props from model collision shapes without an X-Ray shell. Set before starting the session.
@export var direct_prop_spawn := true
## Outside this budget direct props retain their last pose and velocity until reactivated.
@export_range(0,256,1) var scene_body_limit := 24
@export_range(1.0,12.0,0.5,"suffix:m") var scene_body_radius := 8.0
@export_flags_3d_physics var scene_body_layer := 2
@export_flags_3d_physics var scene_body_mask := 2
## Allow the player to pull nearby props in the local Jolt space.
@export var player_grab_enabled:=true
@export_range(0.5,4.0,0.05,"suffix:m") var grab_reach:=2.5
@export_range(0.3,3.0,0.05,"suffix:m") var grab_hold_distance:=1.25
@export_range(1.0,250.0,1.0,"suffix:kg") var grab_mass_limit:=40.0
## Maximum mass of the connected, unsupported parts at the selected bone.
@export_range(1.0,500.0,1.0,"suffix:kg") var grab_rig_mass_limit:=120.0
@export_range(10.0,3000.0,10.0,"suffix:N") var grab_force_limit:=750.0
signal body_grabbed(id:int, prop:RigidBody3D)
signal body_dropped(id:int)
var _held:RigidBody3D
var _held_id:=-1
var _held_bone:=-1
var _held_mass:=0.0
var _held_group:=PackedInt32Array()
var _grip_created:=false
var _grip_attached:=false
## Transfer only while the local collision window covers the actor or skeleton.
@export_enum("Manual", "Player", "Characters", "Characters and rigs") var motion_policy := 3
## Initial step limit for each newly adopted character. Zero disables assisted stepping.
@export_range(0.0,0.6,0.01,"suffix:m") var character_step_height:=0.32
## Override the player's requested stance. Standing requires overhead clearance.
@export_enum("Input:-1","Stand:0","Crouch:1","Low crouch:2") var player_stance_override:int=-1
signal player_stance_changed(stance:int)
signal ladder_changed(id:int)
var _last_ladder:=0
## Dry, wading or swimming. Emitted only when the player's state changes.
signal water_state_changed(state:int)
enum WaterState { DRY, WADING, SWIMMING }
var _last_water_state:=WaterState.DRY
## Maximum horizontal player speed in deep water.
@export_range(0.1,10.0,0.1,"suffix:m/s") var swim_speed:=2.2:
    set(value):
        if not is_finite(value):return
        swim_speed=clampf(value,0.1,10.0)
        set_meta(&"gamma_swim_speed",swim_speed)
## A contact with a mapped floor changed or was lost (-1).
signal floor_material_changed(id:int, material:int)
var _last_stance:=-1
var _sent_stance:=-1
## Walking NPCs use the level graph until nearby Jolt slots become available.
@export var direct_npc_spawn := true
## Player climbing speed. Zero releases the ladder on the next physical step.
@export_range(0.0,6.0,0.05,"suffix:m/s") var ladder_speed:=1.8:
    set(value):
        if not is_finite(value):return
        ladder_speed=clampf(value,0.0,6.0)
        set_meta(&"gamma_ladder_speed",ladder_speed)
## Collision layers queried for GammaWater3D volumes.
@export_flags_3d_physics var water_mask:int=1<<30:
    set(value):
        water_mask=value&0xffffffff
        set_meta(&"gamma_water_mask",water_mask)
## Fluid density in kg per cubic metre. Zero disables buoyancy on rigid bodies.
@export_range(0,5000,1,"suffix:kg/m³") var fluid_density:=1000.0:
    set(value):
        if not is_finite(value):return
        fluid_density=clampf(value,0.0,5000.0)
        _update_buoyancy()
@export_range(0,10,0.01) var fluid_linear_drag:=0.7:
    set(value):
        if not is_finite(value):return
        fluid_linear_drag=clampf(value,0.0,10.0)
        _update_buoyancy()
@export_range(0,10,0.01) var fluid_angular_drag:=0.25:
    set(value):
        if not is_finite(value):return
        fluid_angular_drag=clampf(value,0.0,10.0)
        _update_buoyancy()
@export_range(1,64,1) var motion_limit := 12
@export_range(1.0,12.0,0.5,"suffix:m") var motion_radius := 10.0
@export_flags_3d_physics var motion_layer := 4
@export_flags_3d_physics var motion_mask := 6
signal motion_entered(id:int, body:Node3D)
signal motion_left(id:int)
## The old capsule has stopped colliding before this rig enters the scene.
signal ragdoll_entered(id:int, rig:Node3D)
signal rig_impulsed(id:int, bone_id:int, impulse:Vector3)
## Momentum delivered by xrGame hits on a physical bone this tick.
signal rig_hit(id:int, bone_id:int, impulse:Vector3, torque:Vector3, hits:int)
signal relocation_resolved(id:int, destination:Vector3, accepted:bool)
signal character_impact(id:int, speed:float, power:float, point:Vector3, normal:Vector3)
signal rig_fractured(id:int, joint_index:int, force:float, torque:float)
var _managed_motion: Dictionary={}
var _pending_ragdolls: Dictionary={}
var _jolt_space := false
var _motion_ids: Array=[]
var _motion_index:=0
var _local_bodies: Dictionary={}
var _candidates: Array=[]
var _cursor:=0
## Freeze the static shapes under this node into the matching X-Ray level at startup.
@export var shared_static_root: Node3D
@export var shared_level := ""
## Bake static meshes into the level collision at startup, streamed through CFORM to Jolt.
## Leave meshes with an existing physics body out of this list.
@export var shared_meshes:Array[MeshInstance3D]=[]
var _collision: GammaXRayCollision
var _world_root: GammaWorld3D
signal world_restored(slot: int)
signal resume_failed(slot: int, reason: String)
var _resume_owner: Node
var _restart_file:=""
var _resuming := false
var _restored_slot := -1
var _active_level := ""
var _markers := {}
var _squads: Array[WeakRef] = []
var _air: Node
var _inventory_writes := {}
signal object_entered(id: int, section: String)
signal object_left(id: int)
signal persistent_entered(identity: int, slot: int)
signal persistent_left(identity: int, slot: int)
signal reply(token: int, result: Dictionary)
signal alife_resolved(token: int, id: int, section: String, position: Vector3, online: bool, graph: int, cell: int, parent: int)
signal alife_failed(token: int, id: int, status: int)
signal stopped
var _lookups := {}

const Horizon = preload("res://addons/gamma_core/horizon_world.gd")
const Model = preload("res://addons/gamma_core/environment.gd")
const Profile = preload("res://addons/gamma_core/environment_preset.gd")
@export var scene_camera: Camera3D
@export_global_file("*.ltx") var filesystem := ""
## Archive level displayed by the editor's 3D view. Play mode follows xrGame's active level.
@export var preview_level:StringName
## Auto runs simulation without a render device on headless hosts.
## Set before entering the scene tree. The mode lasts for the whole session.
enum OutputMode { AUTO, SIMULATION_ONLY, RENDER }
@export var output_mode: OutputMode = OutputMode.AUTO:
    set(value):
        if not runtime: output_mode=value
@export var take_input := true
@export var capture_mouse := true
@export_range(1,30,1,"suffix:Hz") var object_updates := 10
@export_group("Lighting")
@export var weather: Profile
## Multiply the weather sun by this scene light's visibility, energy and colour.
@export var sun_source: DirectionalLight3D
## Read the sun's rotation for fixed weather. Day cycles retain their own orbit.
@export var scene_sun_direction:=false
@export_range(0,4,0.01) var sunlight := 1.0
@export_range(0,4,0.01) var fog_density := 1.0
@export_color_no_alpha var sun_tint := Color.WHITE
@export_color_no_alpha var ambient_tint := Color.WHITE
@export_color_no_alpha var fog_tint := Color.WHITE
@export_group("Horizon")
@export_enum("Environment", "Override", "Off") var post_mode := 0
@export_range(0,3) var post_quality := 2
@export var color_grading := true
@export var bloom := true
@export var contact_shading := true
@export var temporal_filter := true
@export_range(0,100,1,"suffix:%") var aim_edge_blur := 65
@export var hdr_lighting := true
@export var wet_reflections := true
@export var direct12_compute := false
## Use the game camera on the GRE graphics queue by default with D3D12.
## Disable explicitly to retain the original R4 scene and interface passes.
## Render with Frame12. The host driver chooses shared textures or CPU readback.
@export var native_level:bool=true
## Internal 3D resolution relative to each axis. Canvas controls stay at the viewport resolution.
@export_range(50,100,1,"suffix:%") var render_scale_percent:=100
@export var display_hdr := false
signal display_output(hdr_active: bool, max_linear: float)
var _hdr_window: Window
var _hdr_previous := false
var _last_peak := -1
## Ground plants from level.details in metres. Zero disables drawing.
@export_range(0,56,1,"suffix:m") var ground_cover_distance:=36
var _last_cover:=-1
@export var native_transparency := true
@export var native_characters := true
@export var native_hands := true
@export_range(10,400,1,"suffix:m") var character_distance := 120
@export var trace_characters := true
signal native_skins(world_parts: int, first_person_parts: int, palette_bones: int, ray_triangles: int)
@export_range(60,1500,1,"suffix:m") var native_distance := 550
@export_enum("256","512","1024","2048") var native_texture_size := 1
signal native_frame(frames: int, opaque: int, transparent: int, triangles: int, textures: int, delivered: int, error: int)
@export var ray_shadows := false
@export var ray_reflections := false
@export var ray_bounce := false
@export var ray_fog := false
@export var reflection_probe := true
@export var water_reflections := true
signal water_reflections_active(enabled: bool)
@export var second_bounce := false
@export_range(0,95,1,"suffix:%") var light_history := 72
signal light_transport(probe: bool, two_bounces: bool, accumulated: bool, hdr_bloom: bool)
signal light_passes(probe_draws: int, resolves: int)
signal lighting_path(hdr: bool, reflections: bool, dx12: bool, shadows: bool, mirrors: bool, bounce: bool, fog: bool)
signal lighting_report(active_flags: int, triangles: int, rebuilds: int, dispatches: int, fallback: int)
@export_enum("Off", "Auto", "Manual") var lens_mode := 1
@export_enum("Gameplay", "Inspection", "Cinematic") var focus_style := 0
signal lens_state(weapon_mask: bool, aiming: float, movement: float)
var _subject: WeakRef
var _subject_offset := Vector3.ZERO
var _subject_smoothing := 0.12
@export_range(0.22,500,0.01,"suffix:m") var focus_distance := 2.0
@export_range(1,24,1,"suffix:px") var aperture_radius := 16
signal horizon_applied(revision: int, active_mask: int, size: Vector2i)
signal horizon_state(requested: int, applied: int, active_mask: int, frames: int, size: Vector2i, status: int, accumulated: int)
signal horizon_failed(reason: String)
signal atmosphere_state(cloud_dome: bool, cloud_shadows: bool, multiple_scattering: bool)
var _post_sent := PackedInt32Array()
var _post_waiting := 0
var _post_check := false
var _post_start := 0
var _post_poll := 0
@export_group("Lua")
@export_file("*.lua","*.script") var on_start := ""
@export_multiline var startup_lua := ""
signal startup_finished(result: Dictionary)
var _startup_token := 0
var _placements: Array[WeakRef] = []
var _placement_cursor := 0
var _placement_replies := {}

func _queue_placement(marker: Marker3D):
    _placements.append(weakref(marker))

# Leave command slots for gameplay, scripts and server queries. Retry only
# requests which were never accepted by the native command queue.
func _submit_placements():
    if current.is_empty():
        return
    for i in 4:
        if _placement_cursor == _placements.size():
            _placements.clear()
            _placement_cursor = 0
            return
        if _placement_replies.size()>=8:
            return
        var ref := _placements[_placement_cursor]
        var marker = ref.get_ref()
        if is_instance_valid(marker) and marker.is_inside_tree() and marker.world==self:
            var token: int = execute_lua(marker._command)
            if not token:
                return
            _placement_replies[token] = ref
            marker._submitted(token)
        _placement_cursor += 1

var runtime: RefCounted
var texture: Texture2D
var current := {}
var _eye := Vector3.ZERO
var _forward := Vector3.ZERO
var objects := {}
var _screen: TextureRect
var _surface: MeshInstance3D
var _last_profile := PackedByteArray()
var _shadow_setting := -1
var _weather_tick := 0.0
var _elapsed := 0.0
var _keys := PackedByteArray()
var _buttons := 0
var _motion := Vector2.ZERO
var _wheel := 0
var _captured := false
var _prior_mouse := Input.MOUSE_MODE_VISIBLE
var _focused := true
const SCANS = {
    KEY_ESCAPE:1,KEY_1:2,KEY_2:3,KEY_3:4,KEY_4:5,KEY_5:6,KEY_6:7,KEY_7:8,KEY_8:9,KEY_9:10,KEY_0:11,
    KEY_BACKSPACE:14,KEY_TAB:15,KEY_Q:16,KEY_W:17,KEY_E:18,KEY_R:19,KEY_T:20,KEY_Y:21,KEY_U:22,
    KEY_I:23,KEY_O:24,KEY_P:25,KEY_ENTER:28,KEY_CTRL:29,KEY_A:30,KEY_S:31,KEY_D:32,KEY_F:33,
    KEY_G:34,KEY_H:35,KEY_J:36,KEY_K:37,KEY_L:38,KEY_SHIFT:42,KEY_Z:44,KEY_X:45,KEY_C:46,
    KEY_V:47,KEY_B:48,KEY_N:49,KEY_M:50,KEY_ALT:56,KEY_SPACE:57,KEY_CAPSLOCK:58,
    KEY_F1:59,KEY_F2:60,KEY_F3:61,KEY_F4:62,KEY_F5:63,KEY_F6:64,KEY_F7:65,KEY_F8:66,KEY_F9:67,
    KEY_F10:68,KEY_F11:87,KEY_F12:88,KEY_UP:200,KEY_LEFT:203,KEY_RIGHT:205,KEY_DOWN:208
}

func _append_static(vertices:PackedVector3Array,transform_to_level:Transform3D,triangles:PackedVector3Array) -> bool:
    if vertices.is_empty() or vertices.size()%3 or not transform_to_level.is_finite():return false
    # Reflect Z for X-Ray and preserve winding through mirrored mesh instances.
    var mirror:=transform_to_level.basis.determinant()<0
    var before:=triangles.size()
    for i in range(0,vertices.size(),3):
        var a:=transform_to_level*vertices[i]
        var b:=transform_to_level*vertices[i+(2 if mirror else 1)]
        var c:=transform_to_level*vertices[i+(1 if mirror else 2)]
        if (b-a).cross(c-a).length_squared()<1.e-12:continue
        if triangles.size()>=65536*3:return false
        triangles.append(a)
        triangles.append(b)
        triangles.append(c)
    return triangles.size()>before

func _mesh_eligible(item:MeshInstance3D) -> bool:
    if not is_instance_valid(item) or not item.mesh or not is_ancestor_of(item):return false
    if not item.skeleton.is_empty() and item.get_node_or_null(item.skeleton) is Skeleton3D:return false
    var branch:Node=item
    while branch!=self:
        if branch is CollisionObject3D:return false
        branch=branch.get_parent()
    return item.find_children("*","CollisionObject3D",true,false).is_empty()

## Called by a child graph before the world's immutable static collision is built.
func register_static_mesh(item:MeshInstance3D,level:String) -> bool:
    if runtime or is_node_ready() or Engine.is_editor_hint() or not _mesh_eligible(item) or shared_meshes.has(item):return false
    if not level.is_valid_ascii_identifier() or level.length()>63 or (not shared_level.is_empty() and shared_level!=level):return false
    shared_level=level
    shared_meshes.append(item)
    return true

func _append_meshes(triangles:PackedVector3Array) -> bool:
    var seen:={}
    for item in shared_meshes:
        if not _mesh_eligible(item) or not item.is_inside_tree() or seen.has(item):return false
        seen[item]=true
        if not _append_static(item.mesh.get_faces(),global_transform.affine_inverse()*item.global_transform,triangles):return false
    return true

func _gather_shared(node: Node, triangles: PackedVector3Array) -> bool:
    if node is CollisionShape3D and node.get_parent() is StaticBody3D and not node.disabled:
        var transform_to_level: Transform3D = global_transform.affine_inverse()*node.global_transform
        var vertices: PackedVector3Array
        if node.shape is BoxShape3D:
            var mesh := BoxMesh.new()
            mesh.size=node.shape.size
            vertices=mesh.get_faces()
        elif node.shape is ConcavePolygonShape3D:
            vertices=node.shape.get_faces()
        else:
            return false
        if not _append_static(vertices,transform_to_level,triangles):return false
    for child in node.get_children():
        if not _gather_shared(child,triangles):
            return false
    return true

## A display RGB ramp after lighting. Clear it to restore camera effects.
@export var color_gradient:Gradient:
    set(value):
        if value==color_gradient:return
        if color_gradient and color_gradient.changed.is_connected(_gradient_changed):
            color_gradient.changed.disconnect(_gradient_changed)
        color_gradient=value
        if value:value.changed.connect(_gradient_changed)
        _gradient_changed()
@export_range(0.0,1.0,.01) var gradient_strength:=1.0:
    set(value):
        if not is_finite(value):return
        gradient_strength=clampf(value,0.0,1.0)
        _gradient_changed()
var _gradient_dirty:=false

func _gradient_changed():
    _gradient_dirty=true

func set_gradient_strength(strength:float) -> bool:
    if not is_finite(strength) or strength<0 or strength>1:return false
    if strength>0 and (not color_gradient or not color_gradient.get_point_count()):return false
    gradient_strength=strength
    return true

func set_color_grade(ramp:Gradient,strength:float) -> bool:
    if not is_finite(strength) or strength<0 or strength>1:return false
    if strength>0 and (not ramp or not ramp.get_point_count()):return false
    color_gradient=ramp
    gradient_strength=strength
    return true

func _ready():
    _world_root=GammaWorld3D.find_world(self)
    _keys.resize(256)
    set_process(false)
    if filesystem.is_empty():
        var local := OS.get_executable_path().get_base_dir().path_join("GammaXR/local.txt")
        if FileAccess.file_exists(local):
            filesystem = FileAccess.get_file_as_string(local).strip_edges()
    if not ClassDB.class_exists("GammaR4Runtime") or not FileAccess.file_exists(filesystem):
        push_error("Missing GRE R4 runtime or X-Ray filesystem configuration")
        return
    runtime = ClassDB.instantiate("GammaR4Runtime")
    var path := ProjectSettings.globalize_path(filesystem)
    var error: int
    if shared_static_root or not shared_meshes.is_empty():
        var triangles:=PackedVector3Array()
        if shared_level.is_empty() or (shared_static_root and (not shared_static_root.is_inside_tree() or not _gather_shared(shared_static_root,triangles) or triangles.is_empty())):
            push_error("Invalid shared level or static geometry")
            runtime=null
            return
        var owned:=triangles.size()
        if not _append_meshes(triangles):
            push_error("Invalid, duplicated or already simulated static mesh")
            runtime=null
            return
        error=runtime.start_shared(path,shared_level,triangles,(triangles.size()-owned)/3)
    else:
        error=runtime.start(path)
    if error:
        runtime = null
        push_error("R4 startup failed (%d)" % error)
        return
    var logic_only := output_mode==OutputMode.SIMULATION_ONLY or (output_mode==OutputMode.AUTO and DisplayServer.get_name()=="headless")
    var visual_edits:Array=[]
    for child in get_children():
        if child is GammaR4Visual3D:
            visual_edits.append(child.edit())
    if not visual_edits.is_empty() and not runtime.set_visual_edits(visual_edits):
        shutdown()
        push_error("Invalid or duplicate R4 visual edit")
        return
    if not runtime.set_simulation_only(logic_only):
        shutdown()
        push_error("Could not configure R4 output before starting the world")
        return
    var static_enabled := static_collision==1 or (static_collision==0 and is_instance_valid(_world_root))
    _jolt_space = ProjectSettings.get_setting("physics/3d/physics_engine")=="Jolt Physics"
    runtime.set_prop_spawn_jolt(direct_prop_spawn and static_enabled and scene_body_layer!=0 and static_layer!=0 and _jolt_space)
    # Manual controls acquisition, not whether xrGame creates a second body.
    runtime.set_player_spawn_jolt(static_enabled and _jolt_space)
    _last_cover=-1
    _gradient_dirty=true
    if not is_simulation_only():runtime.set_depth(is_instance_valid(scene_camera))
    _apply_weather()
    if not logic_only:
        var layer := CanvasLayer.new()
        layer.layer = -1
        add_child(layer,false,Node.INTERNAL_MODE_BACK)
        _screen = TextureRect.new()
        _screen.mouse_filter = Control.MOUSE_FILTER_IGNORE
        _screen.expand_mode = TextureRect.EXPAND_IGNORE_SIZE
        _screen.stretch_mode = TextureRect.STRETCH_KEEP_ASPECT_CENTERED
        layer.add_child(_screen)
        _screen.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
    _prior_mouse = Input.mouse_mode
    if start_in_menu or _resuming:
        _boot_menu_pending=true
        return
    set_process(true)
    _begin_loading()

func _begin_loading():
    _loading=true
    _load_fraction=-1.0
    if is_instance_valid(loading_screen):loading_screen.show()
    loading_started.emit()
    if runtime:_set_progress(0.0)

func _set_progress(value:float):
    if value<=_load_fraction:return
    _load_fraction=value
    if is_instance_valid(loading_bar):
        loading_bar.set_value_no_signal(lerpf(loading_bar.min_value,loading_bar.max_value,value))
    loading_progress.emit(value)

func _update_loading():
    var cycle:int=last_step.load_cycle
    if cycle!=_load_cycle:
        _load_cycle=cycle
        if not _loading:_begin_loading()
    if not _loading or not runtime:return
    if last_step.loading or not last_step.ready:
        if last_step.load_total>0:
            _set_progress(clampf(float(last_step.load_stage)/last_step.load_total,0.0,.99))
        return
    _set_progress(1.0)
    if not runtime:return
    _loading=false
    if is_instance_valid(loading_screen):loading_screen.hide()
    loading_finished.emit()

func is_loading() -> bool:
    return _loading

func load_fraction() -> float:
    return maxf(0.0,_load_fraction)

func _release():
    _keys.fill(0)
    _buttons = 0
    _motion = Vector2.ZERO
    _wheel = 0
    if _captured:
        Input.mouse_mode = _prior_mouse
        _captured = false
    if runtime:
        runtime.send_input(_keys,0,Vector2i.ZERO,0)

func _notification(what: int):
    if what==NOTIFICATION_APPLICATION_FOCUS_OUT:
        _focused = false
        _release()
    elif what==NOTIFICATION_APPLICATION_FOCUS_IN:
        _focused = true

func _input(event: InputEvent):
    if not runtime or _owns_pause or _boot_menu_pending or _in_menu or _leaving or not take_input or not _focused or _resuming:
        return
    if event is InputEventKey and not event.echo:
        var scan: int = SCANS.get(event.physical_keycode,0)
        if scan:
            _keys[scan] = int(event.pressed)
    elif event is InputEventMouseMotion:
        _motion += event.screen_relative
    elif event is InputEventMouseButton:
        if event.button_index>=1 and event.button_index<=3:
            var bit: int = 1<<(event.button_index-1)
            _buttons = _buttons|bit if event.pressed else _buttons&~bit
        elif event.pressed:
            if event.button_index==MOUSE_BUTTON_WHEEL_UP:
                _wheel += 120
            if event.button_index==MOUSE_BUTTON_WHEEL_DOWN:
                _wheel -= 120

## Queue trusted story code with the current server slot resolved at execution.
## gre_key is a 16-digit hex string. gre_id is valid only for this call.
func execute_for_resident(identity:int, code:String) -> int:
    if code.strip_edges().is_empty() or resolve_id(identity)<0 or _loading or has_meta(&"gre_save_owner"):return 0
    var prefix:="local gre_key='%016x';local gre_id=assert(level.gamma_slot(gre_key),'Resident retired')\n"%identity
    return execute_lua(prefix+code)

func execute_lua(code: String) -> int:
    return 0 if _resuming else _service_lua(code)

# Only checkpoint binding and scene initialization run while resuming.
func _service_lua(code:String) -> int:
    return runtime.execute_lua(code) if runtime and not _owns_pause and not _leaving and not _boot_menu_pending and not _in_menu and not _shutting_down else 0

func query_alife(id: int) -> int:
    var token: int = runtime.query_alife(id) if runtime and not _resuming and not _leaving else 0
    if token:
        _lookups[token] = id
    return token

## These methods expose named pins to Orchestrator and other scene scripting languages.
func set_sun_and_fog(sun_factor: float, fog_factor: float) -> void:
    if is_finite(sun_factor) and is_finite(fog_factor):
        sunlight = clampf(sun_factor,0,4)
        fog_density = clampf(fog_factor,0,4)

## Pass null to return to the weather and world settings alone.
func bind_sun(light: DirectionalLight3D) -> bool:
    if light != null and (not is_instance_valid(light) or not light.is_inside_tree() or not is_inside_tree() or light.get_world_3d()!=get_world_3d()):
        return false
    sun_source=light
    return true

func _has_scene_sun() -> bool:
    return is_instance_valid(sun_source) and sun_source.is_inside_tree() and sun_source.get_world_3d()==get_world_3d()

func _apply_scene_lighting():
    var power:=sunlight
    var tint:=sun_tint
    if _has_scene_sun():
        power=clampf(power*sun_source.light_energy,0.0,4.0) if sun_source.is_visible_in_tree() else 0.0
        tint*=sun_source.light_color.srgb_to_linear()
    runtime.set_lighting(power,fog_density)
    runtime.set_tint(tint,ambient_tint,fog_tint)

func set_weather_value(parameter: String, value: int) -> bool:
    if not Model.initialize() or not Model.fields.has(parameter):
        return false
    var settings := Model.profile_values(weather).duplicate() if weather else Model.defaults()
    settings[parameter] = value
    if not Model.validate(settings).is_empty():
        return false
    weather = Model.make_profile(settings)
    return true

func change_weather(profile: Profile) -> void:
    weather = profile
    _weather_tick = 1.0

## Stable A-Life identity. Zero means no server record (for example a local effect).
func persistent_id(slot: int) -> int:
    if not runtime or slot < 0 or slot >= 65535:return 0
    return runtime.persistent_id(slot)

## Current server slot, including offline residents. A removed identity returns -1.
func resolve_id(identity: int) -> int:
    if not runtime or identity <= 0:return -1
    return runtime.resolve_id(identity)

## Keys used by GammaWorld3D.track_entity. Local effects have no durable identity.
func registry_key(slot: int, role: StringName) -> StringName:
    if not is_instance_valid(_world_root) or not runtime or slot<0 or slot>=65535:return &""
    if role not in [&"xr",&"alife",&"motion",&"physics"]:return &""
    var identity:=persistent_id(slot)
    var suffix:=str(identity) if identity>0 else "local/%d"%slot
    return StringName("%s/%s/%s"%[_world_root.get_path_to(self),role,suffix])

func read_persistent(identity: int) -> GammaGameEntity:
    var slot := resolve_id(identity)
    return read_entity(slot) if slot >= 0 else null

func inspect_alife(id: int) -> void:
    if not query_alife(id):
        alife_failed.emit(0,id,-1)

## Internal map name, empty while there is no playable level.
func active_level_name() -> String:
    return "" if _leaving or _resuming or _shutting_down else _active_level

func _refresh():
    var snapshot: Dictionary = runtime.snapshot(true)
    if snapshot.is_empty() or snapshot.population==0 or current.get("frame",0)==snapshot.frame:
        return
    var initial := current.is_empty()
    current = snapshot
    if initial and is_instance_valid(_air) and not _air.rooms.is_empty():
        _air.apply_layout()
    if initial and _resuming:
        if is_instance_valid(_resume_owner):
            _resume_owner._resume()
        else:
            _end_resume(-1,"Resume node was removed")
        return
    if _resuming:
        return
    var next := {}
    for i in snapshot.ids.size():
        var id: int = snapshot.ids[i]
        next[id] = {"identity":snapshot.identities[i],"section":snapshot.sections[i],"position":snapshot.positions[i]}
    var old := objects
    objects = next
    for id in old:
        if not next.has(id) or next[id].identity!=old[id].identity or next[id].section!=old[id].section:
            if old[id].identity>0:persistent_left.emit(old[id].identity,id)
            object_left.emit(id)
    for id in next:
        if not old.has(id) or old[id].identity!=next[id].identity or old[id].section!=next[id].section:
            if next[id].identity>0:persistent_entered.emit(next[id].identity,id)
            object_entered.emit(id,next[id].section)
    if initial or _restored_slot>=0:
        _active_level = invoke_lua("return level.name()").get("text","")
        if _active_level.is_empty():
            push_error("R4 did not report the active level")
        else:
            level_activated.emit(_active_level)
        if not runtime or _leaving:return
    if _restored_slot>=0:
        var slot := _restored_slot
        _restored_slot = -1
        world_restored.emit(slot)
    elif initial:
        if not on_start.is_empty() or not startup_lua.is_empty():
            var source := FileAccess.get_file_as_string(on_start) if not on_start.is_empty() else startup_lua
            _startup_token = execute_lua(source)
            if not _startup_token:
                push_error("Unable to queue the R4 startup script")
        world_ready.emit()

func _apply_weather():
    var profile := PackedByteArray()
    if weather:
        if not Model.initialize():
            return
        var values := Model.profile_values(weather)
        if not Model.validate(values).is_empty():
            return
        if scene_sun_direction and values.DayMinutes==0 and _has_scene_sun():
            var axis:=(global_basis.inverse()*sun_source.global_basis.z).normalized()
            values=values.duplicate()
            values.Azimuth=roundi(rad_to_deg(atan2(axis.x,axis.z)))
            values.Elevation=clampi(roundi(rad_to_deg(asin(clampf(axis.y,-1,1)))),2,88)
        profile = Model.bytes(values,"weather")
    var shadow_setting := 1
    if weather and weather.parameters.has("Shadows"):
        shadow_setting = int(weather.parameters.Shadows!=0)
    if not current.is_empty() and shadow_setting!=_shadow_setting and execute_lua("return gre_r4_lights(%s)"%str(shadow_setting==1)):
        _shadow_setting = shadow_setting
    if profile!=_last_profile and runtime.set_weather(profile):
        _last_profile = profile

func is_compositing_frame() -> bool:
    return is_instance_valid(_surface) and not _surface.is_queued_for_deletion()

func configure_display_hdr(request_hdr: bool) -> void:
    display_hdr = request_hdr

func _restore_output():
    if is_instance_valid(_hdr_window):
        _hdr_window.hdr_output_requested = _hdr_previous
    _hdr_window = null

func _display_peak() -> int:
    if not is_inside_tree() or Engine.is_editor_hint() or DisplayServer.get_name()=="headless":
        return 0
    var window := get_window()
    if _hdr_window!=window:
        _restore_output()
    if not display_hdr or not native_level or not window or RenderingServer.get_current_rendering_driver_name()!="d3d12":
        _restore_output()
        return 0
    if not _hdr_window:
        _hdr_window = window
        _hdr_previous = window.hdr_output_requested
        window.hdr_output_requested = true
    var id := window.get_window_id()
    if id<0 or not DisplayServer.window_is_hdr_output_enabled(id):
        return 0
    if get_viewport()!=window and not get_viewport().use_hdr_2d:
        return 0
    var peak := floori(16.0*DisplayServer.window_get_output_max_linear_value(id))
    return mini(peak,511) if peak>16 else 0

## Request one CPU copy of the next presented world image, preserving linear HDR values.
func is_simulation_only() -> bool:
    return runtime!=null and runtime.is_simulation_only()

func request_world_frame() -> bool:
    if is_simulation_only():return false
    if not runtime or not runtime.active() or _in_menu or _leaving or _resuming or _loading or _capture_pending:
        return false
    _capture_pending = true
    return true

## Save to a generated filename in user://screenshots. Share readback with a graph request.
func request_screenshot() -> bool:
    if _screenshot_pending or (not _capture_pending and not request_world_frame()):
        return false
    _screenshot_pending = true
    return true

func _deliver_world_frame(frame: Dictionary):
    var save := _screenshot_pending
    _capture_pending = false
    _screenshot_pending = false
    var image: Image
    if frame.has("color"):
        # Dummy rendering has no backing texture. Use the exact completed slot
        # (including its format) rather than reading a second copy from the GPU.
        var format := Image.FORMAT_RGBAH if frame.get("rgba16f",false) else Image.FORMAT_RGBA8
        image = Image.create_from_data(frame.size.x,frame.size.y,false,format,frame.color)
    elif texture:
        image = texture.get_image()
    var path := ""
    var result := ERR_UNAVAILABLE
    if save and image and not image.is_empty():
        var folder := "user://screenshots"
        result = DirAccess.make_dir_recursive_absolute(folder)
        if result == OK:
            var stamp := Time.get_datetime_string_from_system().replace(":","-")
            var ext := "jpg" if screenshot_format == 1 else "png"
            path = folder.path_join("%s-%d-%d.%s" % [stamp,OS.get_process_id(),Time.get_ticks_usec(),ext])
            var output := image.duplicate() as Image
            if output.get_format() in [Image.FORMAT_RGBH, Image.FORMAT_RGBAH]:
                output.linear_to_srgb()
            output.convert(Image.FORMAT_RGB8)
            result = output.save_jpg(path,0.95) if screenshot_format == 1 else output.save_png(path)
    world_frame_captured.emit(image)
    if save:
        screenshot_saved.emit(path,result)

func _present(frame: Dictionary):
    var revision:int=frame.get("scene_revision",0)
    if revision!=_geometry_revision:
        _geometry_revision=revision
        geometry_presented.emit(revision)
        if not runtime:return
    _eye = frame.position
    _forward = frame.forward
    var composite: bool = is_instance_valid(scene_camera) and (frame.has("depth") or frame.has("gpu_depth")) and not current.is_empty() and frame.lens>0.01
    if composite and frame.forward.length_squared()>0.1 and frame.up.cross(frame.forward).length_squared()>0.01:
        var size: Vector2i = frame.size
        var screen_size := get_viewport().get_visible_rect().size
        var aspect := screen_size.aspect()
        var crop := minf(1.0,float(size.x)/size.y/maxf(aspect,0.001))
        scene_camera.keep_aspect = Camera3D.KEEP_HEIGHT
        scene_camera.projection = Camera3D.PROJECTION_PERSPECTIVE
        scene_camera.fov = clampf(rad_to_deg(2.0*atan(crop/frame.lens)),1,179)
        scene_camera.look_at_from_position(to_global(frame.position),to_global(frame.position+frame.forward),global_basis*frame.up)
        if not scene_camera.current:
            scene_camera.make_current()
        frame.linear_depth = true
        _surface = Horizon.present_layers(self,_surface,frame)
        texture = _surface.get_meta(&"gamma_color")
        _screen.hide()
        return
    if is_instance_valid(_surface):
        _surface.queue_free()
        _surface = null
        texture = null
    _screen.show()
    var format := Image.FORMAT_RGBAH if frame.get("rgba16f",false) else Image.FORMAT_RGBA8
    if frame.has("gpu_color"):
        texture=frame.gpu_color
        _screen.texture=texture
        texture.set_meta(&"gamma_format",format)
        return
    var img := Image.create_from_data(frame.size.x,frame.size.y,false,format,frame.color)
    if not texture or texture is Texture2DRD:
        texture = ImageTexture.create_from_image(img)
        _screen.texture = texture
    elif texture.get_size()!=Vector2(frame.size) or texture.get_meta(&"gamma_format",Image.FORMAT_RGBA8)!=format:
        texture.set_image(img)
    else:
        texture.update(img)
    texture.set_meta(&"gamma_format",format)

func _process(delta: float):
    if _owns_pause or _in_menu or _leaving:return
    if not runtime or not runtime.active():
        shutdown()
        return
    if not current.is_empty() and not _resuming:
        if _subject:
            _follow_subject(delta)
        _update_post()
        if not runtime:return
    _weather_tick += delta
    if _weather_tick>=0.25:
        _weather_tick = 0
        _apply_weather()
    if not is_simulation_only():runtime.set_depth(is_instance_valid(scene_camera))
    _apply_scene_lighting()
    if take_input and _focused and not _resuming:
        if capture_mouse and not _captured and DisplayServer.get_name()!="headless":
            Input.mouse_mode = Input.MOUSE_MODE_CAPTURED
            _captured = true
        if not capture_mouse and _captured:
            _release()
        var d := Vector2i(_motion)
        _motion -= Vector2(d)
        runtime.send_input(_keys,_buttons,d,_wheel)
        _wheel = 0
    else:
        _release()
    var frame: Dictionary = {} if is_simulation_only() else runtime.capture()
    # Drain warm-up surfaces without displaying the rotating precache camera.
    if not frame.is_empty() and not _resuming and not _loading:
        _present(frame)
        if runtime and _capture_pending:
            _deliver_world_frame(frame)
        if not runtime:return
    for i in 32:
        var result: Dictionary = runtime.poll()
        if result.is_empty():
            break
        if _placement_replies.has(result.token):
            var marker = _placement_replies[result.token].get_ref()
            _placement_replies.erase(result.token)
            if is_instance_valid(marker):
                marker._reply(result.token,result)
            if not runtime:
                return
        if _startup_token==result.token:
            _startup_token = 0
            startup_finished.emit(result)
            if not runtime:
                return
        if _lookups.has(result.token):
            var requested: int = _lookups[result.token]
            _lookups.erase(result.token)
            if result.status==0:
                alife_resolved.emit(result.token,result.id,result.text,result.position,result.online,result.graph,result.node,result.parent)
            else:
                alife_failed.emit(result.token,requested,result.status)
            if not runtime:
                return
        # The world owns the lock even if the requesting graph was removed.
        _inventory_writes.erase(result.token)
        reply.emit(result.token,result)
        if not runtime:
            return
    if not _resuming:
        _submit_placements()
    _elapsed += delta
    if _elapsed>=1.0/object_updates:
        _elapsed = 0
        _refresh()

func _drop_collision():
    if is_instance_valid(_collision):
        remove_child(_collision)
        _collision.queue_free()
    _collision=null

func get_static_collision() -> GammaXRayCollision:
    return _collision

func configure_static_collision(mode: int, layer: int) -> bool:
    if mode<0 or mode>2 or layer<0 or layer>0xffffffff:
        return false
    static_collision=mode
    static_layer=layer
    return true

## Server IDs are sparse. Continue at last.id + 1 until a short page.
func alife_page(first: int, limit: int = 64) -> Array:
    if not runtime or _resuming:
        return []
    var rows: Array = runtime.alife_page(first,limit)
    for row in rows:
        row.identity=persistent_id(row.id)
        row.position=to_global(row.position)
    return rows

func watch_alife(id: int, enabled: bool = true) -> bool:
    if id<0 or id>=65535:return false
    if not enabled:
        for key in _watched.keys():
            if _watched[key].slot==id:_watched.erase(key)
        return true
    return watch_resident(persistent_id(id))

## Bind once to an A-Life key. Online/offline changes do not end this watch.
func watch_resident(identity:int, enabled:bool=true) -> bool:
    if identity<=0:return false
    if not enabled:
        _watched.erase(identity)
        return true
    if _watched.has(identity):return true
    if _watched.size()>=64 or not runtime or _leaving or _shutting_down:return false
    var slot:=resolve_id(identity)
    if slot<0:return false
    _watched[identity]={"slot":slot,"record":{}}
    return true

func _update_watches():
    for key in _watched.keys():
        if not runtime or _resuming or _leaving:return
        if not _watched.has(key):continue
        var watch:Dictionary=_watched[key]
        var slot:=resolve_id(key)
        if slot<0:
            _watched.erase(key)
            resident_retired.emit(key,watch.slot)
            if not runtime or _resuming or _leaving:return
            resident_removed.emit(watch.slot)
            continue
        var next:=alife_record(slot)
        if next.is_empty() or next.identity!=key or next==watch.record:continue
        watch.slot=slot
        watch.record=next
        resident_changed.emit(slot,next.duplicate())

func alife_record(id: int) -> Dictionary:
    var page := alife_page(id,1)
    return page[0] if page.size() and page[0].id==id else {}

## Call on the main thread between steps. The asynchronous execute_lua
## queue is still available for scripts that must run inside CLevel::OnFrame.
func invoke_lua(source: String) -> Dictionary:
    return runtime.invoke_lua(source) if runtime and not _resuming else {}

## Eligible movable shells are integrated by the scene's PhysicsServer3D.
## Releasing the body hands the current pose and velocities back to xrGame.
## Live xrGame components, including inventory children absent from the visual list.
## Positions are level local. Use alife_record for offline objects.
func read_entity(id: int, first: int=0) -> GammaGameEntity:
    if not runtime or _resuming or id<0 or id>=65535 or first<0 or first>=65535:
        return null
    return runtime.read_entity(id,first)

## Move a character or an articulated shell into the physics space of this world.
func inspect_motion(id: int, rig: bool=false) -> Dictionary:
    if not runtime or _resuming:return {}
    var state: Dictionary=runtime.inspect_motion(id,rig)
    if not state.is_empty():
        state.position=to_global(state.position)
        if state.has("velocity"):state.velocity=global_basis*state.velocity
        if rig and not global_transform.is_equal_approx(Transform3D.IDENTITY):
            var poses:Array=state.bone_poses
            var linear:PackedVector3Array=state.bone_linear_velocities
            var angular:PackedVector3Array=state.bone_angular_velocities
            var transform_world:=global_transform
            for i in poses.size():
                poses[i]=transform_world*poses[i]
                linear[i]=transform_world.basis*linear[i]
                angular[i]=transform_world.basis*angular[i]
            state.bone_linear_velocities=linear
            state.bone_angular_velocities=angular
    return state

## Direct player reservation, including pauses while the static window moves.
## Check this after a published step, before attempting manual acquisition.
func is_player_motion_pending() -> bool:
    if not runtime or _resuming or get_motion(0):return false
    return bool(runtime.inspect_motion(0,false).get("pending_jolt",false))

func get_motion(id: int) -> Node3D:
    return runtime.get_motion(id) if runtime else null

func adopt_character(id: int, layer: int=4, mask: int=7) -> CharacterBody3D:
    return _adopt_motion(id,false,layer,mask) as CharacterBody3D

func adopt_rig(id: int, layer: int=4, mask: int=7) -> Node3D:
    return _adopt_motion(id,true,layer,mask)

func _adopt_motion(id: int, rig: bool, layer: int, mask: int, eye:=Vector3.ZERO, radius:=0.0, held:=-1) -> Node3D:
    if not runtime or _resuming or layer<0 or layer>0xffffffff or mask<0 or mask>0xffffffff:
        return null
    var bounds:=_collision.motion_bounds() if radius>0 else AABB()
    var body: Node3D=runtime.adopt_motion(id,self,rig,layer,mask,to_local(eye),radius,bounds,held)
    if body and not rig and not set_step_height(id,character_step_height):
        runtime.release_motion(id)
        return null
    if body and id==0 and not rig:
        _sent_stance=-1
        _last_stance=-1
        _sync_stance()
    if body:body.set_meta(&"persistent_id",persistent_id(id))
    if body and is_instance_valid(_world_root):
        var key:=registry_key(id,&"motion")
        if not _world_root.track_entity(key,body):
            runtime.release_motion(id)
            return null
    return body

## World-space root motion for an online walking NPC outside the capsule budget.
## A step cannot cross a disconnected surface or move more than 75 cm.
func navigation_step(id:int, displacement:Vector3) -> bool:
    if not runtime or _resuming or id<=0 or id>=65535 or not displacement.is_finite():return false
    var local:=global_basis.inverse()*displacement
    if not local.is_finite() or absf(local.y)>.001 or local.length_squared()>.5625:return false
    var result:=invoke_lua("return gre_navigation_step(%d,%.8f,%.8f)"%[id,local.x,local.z])
    return result.get("status",-1)==0 and result.get("text","")=="true"

## Aim a grounded mutant's Jolt capsule at a world position. Contacts can interrupt the arc.
func monster_leap(id:int, destination:Vector3, seconds:float) -> bool:
    if not runtime or _resuming or id<=0 or id>=65535 or not destination.is_finite():return false
    if not is_finite(seconds) or seconds<.1 or seconds>3.0:return false
    var body:=get_motion(id) as CharacterBody3D
    if not body or body.is_queued_for_deletion() or body.global_position.distance_squared_to(destination)>900.0:return false
    if _managed_motion.has(id) and (not is_instance_valid(_collision) or not _covers_body(destination,3.0)):return false
    var local:=to_local(destination)
    if not local.is_finite():return false
    var result:=invoke_lua("return gre_monster_leap(%d,%.8f,%.8f,%.8f,%.8f)"%[id,local.x,local.y,local.z,seconds])
    return result.get("status",-1)==0 and result.get("text","")=="true"

func _lamp(id:int,command:int) -> int:
    if not runtime or _resuming or id<=0 or id>=65535:return -1
    var result:=invoke_lua("return gre_lamp(%d,%d)"%[id,command])
    var answer:String=result.get("text","")
    return answer.to_int() if result.get("status",-1)==0 and answer in ["0","1"] else -1

## 1 when the light is active, 0 when off, -1 for missing or unrelated objects.
func lamp_state(id:int) -> int:
    return _lamp(id,-1)

func set_lamp_enabled(id:int,enabled:bool) -> bool:
    return _lamp(id,int(enabled))==int(enabled)

func _poltergeist_form(id:int,command:int) -> int:
    if not runtime or _resuming or id<=0 or id>=65535:return -1
    var result:=invoke_lua("return gre_poltergeist_form(%d,%d)"%[id,command])
    var answer:String=result.get("text","")
    return answer.to_int() if result.get("status",-1)==0 and answer.is_valid_int() else -1

## 0 is airborne, 1 is solid and -1 means the owner is unavailable.
func poltergeist_form(id:int) -> int:
    return _poltergeist_form(id,-1)

func manifest_poltergeist(id:int,solid:bool) -> bool:
    return _poltergeist_form(id,int(solid))==int(solid)

func _psy_phantoms(id:int,command:int,value:int=0) -> int:
    if not runtime or _resuming or id<=0 or id>=65535:return -1
    var result:=invoke_lua("return gre_psy_phantoms(%d,%d,%d)"%[id,command,value])
    var answer:String=result.get("text","")
    return answer.to_int() if result.get("status",-1)==0 and answer.is_valid_int() else -1

## -1 restores autonomous behavior, 0 dismisses all, a positive target
## respects the section limit, available AI vertices and respawn delay.
func set_psy_phantoms(id:int,count:int) -> bool:
    return count>=-1 and count<=255 and _psy_phantoms(id,3,count)==1

## Requested size, -1 for AI control, -2 for an unavailable owner.
func psy_phantom_target(id:int) -> int:
    return _psy_phantoms(id,4)-1

func psy_phantom_limit(id:int) -> int:
    return _psy_phantoms(id,0)

func psy_phantom_count(id:int) -> int:
    return _psy_phantoms(id,1)

## The order can change after a death. Returned IDs are live network slots.
func psy_phantom_id(id:int,index:int) -> int:
    return _psy_phantoms(id,2,index) if index>=0 and index<255 else -1

func monster_leaping(id:int) -> bool:
    if not runtime or _resuming or id<=0 or id>=65535:return false
    var result:=invoke_lua("return gre_monster_leaping(%d)"%id)
    return result.get("status",-1)==0 and result.get("text","")=="true"

## Joint indices follow inspect_motion(id, true).joints, not bone IDs.
func rig_joint(id:int, index:int) -> Joint3D:
    if index<0 or index>=32:return null
    var holder:=get_motion(id)
    if not holder or holder.is_queued_for_deletion():return null
    var joint:=holder.get_node_or_null("Joint_%d"%index) as Joint3D
    return joint if joint and not joint.is_queued_for_deletion() else null

## Force in newtons, torque in newton-metres. Zero disables that channel.
## Live and parked native props share the same persistent joint indices.
func set_joint_break_limits(id:int,index:int,force:float,torque:float) -> bool:
    if not runtime or _resuming or index<0 or index>=32 or id<=0 or id>=65535:return false
    if not is_finite(force) or not is_finite(torque) or force<0 or torque<0:return false
    return runtime.set_joint_break_limits(id,index,force,torque)

func is_joint_broken(id:int,index:int) -> bool:
    if index<0 or index>=32 or not runtime or _resuming:return false
    return index in inspect_motion(id,true).get("broken_joints",PackedInt32Array())

## Live constraint frames, in scene coordinates. Hinge angles follow the
## Godot motor sign. An empty dictionary indicates an inactive constraint.
func joint_state(id:int, index:int) -> Dictionary:
    var joint:=rig_joint(id,index)
    if not joint or not joint.is_inside_tree() or not joint.has_meta(&"gamma_frame_a"):return {}
    var first:=joint.get_node_or_null(joint.node_a) as RigidBody3D
    if not first or first.is_queued_for_deletion():return {}
    var local_a:Transform3D=joint.get_meta(&"gamma_frame_a")
    var a:=first.global_transform*local_a
    var b:=joint.global_transform
    var child:=-1
    if joint.has_meta(&"gamma_frame_b"):
        var second:=joint.get_node_or_null(joint.node_b) as RigidBody3D
        if not second or second.is_queued_for_deletion():return {}
        var local_b:Transform3D=joint.get_meta(&"gamma_frame_b")
        b=second.global_transform*local_b
        child=int(second.get_meta(&"bone_id"))
    var reaction:=GammaR4Runtime.joint_load(joint)
    var result:={"bone_a":int(first.get_meta(&"bone_id")),"bone_b":child,
        "anchor_a":a.origin,"anchor_b":b.origin,"force":reaction.x,"torque":reaction.y}
    result.merge(GammaR4Runtime.joint_drive_state(joint))
    if joint is HingeJoint3D:
        var axis:=a.basis.z.normalized()
        var x:=b.basis.x.slide(axis).normalized()
        if x.is_zero_approx():return {}
        result.axis=axis
        result.angle=x.signed_angle_to(a.basis.x,axis)
        result.lower=joint.get_param(HingeJoint3D.PARAM_LIMIT_LOWER)
        result.upper=joint.get_param(HingeJoint3D.PARAM_LIMIT_UPPER)
    elif joint.get_meta(&"gamma_guide",false)==true:
        result.axis=a.basis.x.normalized()
        result.travel=(b.origin-a.origin).dot(result.axis)
        result.twist=b.basis.y.signed_angle_to(a.basis.y,result.axis)
        result.twist_lower=joint.get_param_x(Generic6DOFJoint3D.PARAM_ANGULAR_LOWER_LIMIT)
        result.twist_upper=joint.get_param_x(Generic6DOFJoint3D.PARAM_ANGULAR_UPPER_LIMIT)
    return result

func has_native_assembly(id:int) -> bool:
    var row:=read_entity(id)
    return row!=null and row.has_native_rig() and not row.is_living()

# Only native prop assemblies keep drive settings without local Jolt bodies.
# An absent joint on a live holder must not update the wrong component.
func _parked_joint(id:int, index:int, arguments:String) -> bool:
    if id<=0 or id>=65535 or index<0 or index>=32 or get_motion(id):return false
    var result:=invoke_lua("return gre_parked_joint(%d,%d,%s)"%[id,index,arguments])
    return result.get("status",-1)==0 and result.get("text","")=="true"

## Limits in radians about the guide's travel axis. Zero on both sides locks rotation.
func set_guide_twist(id:int,index:int,lower:float,upper:float) -> bool:
    if not runtime or _resuming or not is_finite(lower) or not is_finite(upper):return false
    if lower < -PI or lower>0 or upper<0 or upper>PI:return false
    var joint:=rig_joint(id,index) as Generic6DOFJoint3D
    if not joint:return _parked_joint(id,index,"%.10f,%.10f"%[lower,upper])
    if not joint.get_meta(&"gamma_guide",false) or not has_native_assembly(id):return false
    var lo:=joint.get_param_x(Generic6DOFJoint3D.PARAM_LINEAR_LOWER_LIMIT)
    var hi:=joint.get_param_x(Generic6DOFJoint3D.PARAM_LINEAR_UPPER_LIMIT)
    if not GammaR4Runtime.configure_guide(joint,lo,hi,lower,upper):return false
    _wake_drive(joint)
    return true

func _wake_drive(joint:Joint3D):
    for path in [joint.node_a,joint.node_b]:
        if path.is_empty():continue
        var body:=joint.get_node_or_null(path) as RigidBody3D
        if body and not body.freeze:body.sleeping=false

## Speed in m/s for a guide or rad/s for a rotary actuator. Zero effort releases the motor.
func drive_joint(id:int, index:int, axis:int, speed:float, effort:float) -> bool:
    if not runtime or _resuming or axis<0 or axis>2 or not is_finite(speed) or not is_finite(effort) or effort<0:return false
    var joint:=rig_joint(id,index)
    if not joint:return _parked_joint(id,index,"%d,%.10f,%.10f"%[axis,speed,effort])
    var guide:bool=joint is Generic6DOFJoint3D and joint.get_meta(&"gamma_guide",false)==true
    if guide and axis not in [0,1]:return false
    if not GammaR4Runtime.set_joint_drive(joint,0 if guide else axis,speed,effort,guide and axis==0):return false
    if effort>0:_wake_drive(joint)
    return true

## Pass -1 for the physical root or an OGF bone ID for a specific body.
func rig_bone(id:int, bone_id:int=-1) -> RigidBody3D:
    var holder:=get_motion(id)
    if not holder or holder.is_queued_for_deletion() or bone_id< -1:return null
    if bone_id>=0:return holder.get_node_or_null("Bone_%d"%bone_id) as RigidBody3D
    # A detached piece must never inherit the default root's identity.
    if not holder.has_meta(&"root_bone"):return null
    return holder.get_node_or_null("Bone_%d"%int(holder.get_meta(&"root_bone"))) as RigidBody3D

## World-space impulse in N·s. The solver distributes it through connected joints.
func apply_rig_impulse(id:int, impulse:Vector3, bone_id:int=-1) -> bool:
    if not runtime or _resuming or not impulse.is_finite() or impulse.length_squared()>1.0e10:return false
    var body:=rig_bone(id,bone_id)
    if not body or body.freeze or body.is_queued_for_deletion() or not body.is_inside_tree():return false
    body.apply_central_impulse(impulse)
    rig_impulsed.emit(id,int(body.get_meta(&"bone_id")),impulse)
    return true

## Override horizontal intent for one tick. Without an override the GRE body follows xrGame input.
func drive_character(id: int, velocity: Vector3, jump: bool=false, jump_speed: float=5.0) -> bool:
    if not runtime or _resuming or not velocity.is_finite():return false
    velocity.y=0
    return runtime.drive_character(id,velocity,jump,jump_speed)

func _update_buoyancy():
    set_meta(&"gamma_buoyancy",Vector3(fluid_density,fluid_linear_drag,fluid_angular_drag))

func configure_buoyancy(density:float,linear_drag:float,angular_drag:float) -> bool:
    if not Vector3(density,linear_drag,angular_drag).is_finite():return false
    if density<0 or density>5000 or linear_drag<0 or linear_drag>10 or angular_drag<0 or angular_drag>10:return false
    fluid_density=density
    fluid_linear_drag=linear_drag
    fluid_angular_drag=angular_drag
    return true

## Active Jolt prop or indexed rig bone. Dry or unavailable bodies return {}.
func body_immersion(id:int,bone_id:int=-1) -> Dictionary:
    if not runtime or _resuming or id<0 or id>=65535 or bone_id< -1:return {}
    var body:=get_body(id) if bone_id<0 else rig_bone(id,bone_id)
    if not body or not body.has_meta(&"gamma_displacement"):return {}
    var state:Vector3=body.get_meta(&"gamma_displacement")
    return {"fraction":state.x,"volume_m3":state.y,"material":int(state.z)}

func _sync_water():
    var body:=get_motion(0) as CharacterBody3D
    if body and not _resuming:
        var column:Dictionary=runtime.water_column(self,body.global_position,water_mask,true)
        if not column.is_empty():
            set_meta(&"gamma_liquid_column",Vector2(to_local(column.surface).y,column.material))
            return
    if has_meta(&"gamma_liquid_column"):remove_meta(&"gamma_liquid_column")

## Query at a world-space point during a physics tick. A volume's base is
## a boundary, while an X-Ray bed is an actual CFORM hit below the point.
func water_column(point:Vector3) -> Dictionary:
    if not runtime or _resuming or not point.is_finite():return {}
    return runtime.water_column(self,point,water_mask,false)

func set_swim_speed(speed:float) -> bool:
    if not is_finite(speed) or speed<0.1 or speed>10.0:return false
    swim_speed=speed
    return true

func _water_sample() -> Vector3:
    var body:=get_motion(0) if not _resuming else null
    return body.get_meta(&"gamma_water",Vector3.ZERO) if body else Vector3.ZERO

func water_state() -> WaterState:
    var sample:=_water_sample()
    if sample.x<=0.0:return WaterState.DRY
    return WaterState.SWIMMING if sample.z>0.0 else WaterState.WADING

## Vertical distance from the player capsule's feet to the surface in metres.
func immersion_depth() -> float:
    return _water_sample().x

func water_material() -> int:
    var sample:=_water_sample()
    return int(sample.y) if sample.x>0.0 else -1

## First online X-Ray ladder at or after first_id. Dimensions are in metres.
## Iterate with the returned id + 1. Coordinates and directions are world-space.
func next_ladder(first_id:int=1) -> Dictionary:
    if not runtime or _resuming or first_id<1 or first_id>=65535:return {}
    var data:=invoke_lua("return table.concat({gre_ladder_frame(%d)},',')"%first_id)
    var values:=str(data.get("text","")).split_floats(",")
    if values.size()!=13:return {}
    var center:=to_global(Vector3(values[1],values[2],values[3]))
    var axis:=global_basis*Vector3(values[4],values[5],values[6])
    var normal:=global_basis*Vector3(values[7],values[8],values[9])
    return {"id":int(values[0]),"bottom":center-axis*values[10],"top":center+axis*values[10],
        "normal":normal,"width":values[11]*2.0,"depth":values[12]}

## Zero when the player is not climbing.
func active_ladder() -> int:
    var actor:=get_motion(0) if not _resuming else null
    return int(actor.get_meta(&"gamma_ladder_id",0)) if actor else 0

## One step of climbing intent. The capsule must reach the front face first.
func drive_ladder(id:int,direction:float,jump:bool=false) -> bool:
    if not is_finite(direction) or absf(direction)>1.0 or ladder_speed<=0:return false
    var frame:=next_ladder(id)
    if frame.is_empty() or frame.id!=id:return false
    var body:=get_motion(0) as CharacterBody3D
    if not body:return false
    var nearest:=Geometry3D.get_closest_point_to_segment(body.global_position,frame.bottom,frame.top)
    if body.global_position.distance_squared_to(nearest)>2.25:return false
    return drive_character(0,-frame.normal*direction*1.2,jump)

## Preview the current capsule path in a physics tick. Empty if unavailable.
## The result has "position" in world coordinates and a "clear" flag.
func sweep_character(id:int, destination:Vector3) -> Dictionary:
    if not runtime or _resuming or not destination.is_finite():return {}
    if _managed_motion.has(id) and (not is_instance_valid(_collision) or not _covers_body(destination,3.0)):return {}
    return runtime.sweep_character(id,destination)

## Apply a world-space impulse in newton-seconds on the next Jolt tick.
func apply_character_impulse(id:int, impulse:Vector3) -> bool:
    return runtime!=null and not _resuming and runtime.apply_character_impulse(id,impulse)

## Toggle the gravity contribution for one managed character. Momentum is preserved.
func set_character_gravity(id:int, enabled:bool) -> bool:
    return runtime!=null and not _resuming and id>=0 and id<65535 and runtime.set_character_gravity(id,enabled)

## Returns 1 when gravity is enabled, 0 when disabled, -1 without a managed character.
func character_gravity(id:int) -> int:
    return runtime.character_gravity(id) if runtime and not _resuming and id>=0 and id<65535 else -1

## Set a fallback for a GRE physics body without mapped faces. -1 clears the override.
func set_step_material(index:int, surface:PhysicsBody3D) -> bool:
    if index< -1 or index>0x3fff or not is_instance_valid(surface) or surface.is_queued_for_deletion():return false
    if index<0:
        if surface.has_meta(&"gamma_step_material"):surface.remove_meta(&"gamma_step_material")
    else:
        surface.set_meta(&"gamma_step_material",index)
    return true

## Raw character exposure per second before equipment and resistances, in the
## order radiation (including contact), telepathy, burn and chemical burn.
func character_exposure(id:int) -> Vector4:
    if id<0 or id>=65535 or _resuming:return Vector4.ZERO
    var body:=get_motion(id) as CharacterBody3D
    if not body or _resuming or body.is_queued_for_deletion():return Vector4.ZERO
    var rates:Vector4=body.get_meta(&"gamma_area_rates",Vector4.ZERO)
    rates.x+=float(body.get_meta(&"gamma_material_radiation",0.0))
    return rates

func player_exposure() -> Vector4:
    return character_exposure(0)

## Runtime material index of the current Jolt support, or -1 without a mapped surface.
func floor_material(id:int) -> int:
    return runtime.floor_material(id) if runtime and not _resuming and id>=0 and id<65535 else -1

func player_stance() -> int:
    return runtime.player_stance() if runtime and not _resuming else -1

## Hold a posture until the next command. Pass -1 to restore input control.
func set_player_stance(stance:int) -> bool:
    if stance < -1 or stance>2 or not runtime or _resuming:return false
    if not runtime.set_player_stance(stance):return false
    player_stance_override=stance
    _sent_stance=stance
    return true

func _sync_stance():
    if _sent_stance!=player_stance_override and player_stance()>=0:
        set_player_stance(player_stance_override)

## Queue a change in world coordinates for a GRE-controlled capsule.
## Await relocation_resolved for the overlap test and the actual result.
func request_relocation(id:int, destination:Vector3) -> bool:
    if not runtime or _resuming or not destination.is_finite():return false
    if _managed_motion.has(id) and (not is_instance_valid(_collision) or not _covers_body(destination,3.0)):return false
    return runtime.request_relocation(id,destination)

func request_relocation_to(id:int, marker:Node3D) -> bool:
    if not is_instance_valid(marker) or not marker.is_inside_tree() or marker.is_queued_for_deletion():return false
    return marker.get_world_3d()==get_world_3d() and request_relocation(id,marker.global_position)

func set_step_height(id:int, meters:float) -> bool:
    return runtime!=null and not _resuming and runtime.set_step_height(id,meters)

func set_impact_damage(id:int, scale:float) -> bool:
    return runtime!=null and not _resuming and runtime.set_impact_damage(id,scale)

func release_motion(id: int) -> bool:
    if not runtime or _resuming:return false
    var node:=get_motion(id)
    var ok:bool=runtime.release_motion(id)
    _untrack_retired(node,"motion",id)
    return ok

func inspect_body(id: int) -> Dictionary:
    if not runtime or _resuming:return {}
    var info: Dictionary=runtime.inspect_body(id)
    if not info.is_empty():
        info.transform=global_transform*info.transform
        info.linear_velocity=global_basis*info.linear_velocity
        info.angular_velocity=global_basis*info.angular_velocity
    return info

## Request a nearby prop or free rig. Contact is checked on the next physics tick.
func grab_body(id:int) -> bool:
    if not runtime or _resuming or not player_grab_enabled or id<=0 or id>=65535 or runtime.player_grip()!=-1:return false
    return runtime.set_player_grip(id)

## Select a visual OGF bone. Welded children resolve to their physical parent.
func grab_rig(id:int,bone_id:int=-1) -> bool:
    if not runtime or _resuming or not player_grab_enabled or id<=0 or id>=65535 or runtime.player_grip()!=-1:return false
    if bone_id< -1 or bone_id>=65535:return false
    var data:=read_entity(id)
    return data!=null and data.has_native_rig() and runtime.set_player_grip(id,bone_id)

## Physical bone IDs in one connected piece, even when parked. Mass is in kg.
func rig_component(id:int,bone_id:int) -> Dictionary:
    if id<=0 or id>=65535 or bone_id<0 or bone_id>=65535:return {}
    return _component(inspect_motion(id,true),bone_id)

static func _component(info:Dictionary,bone_id:int) -> Dictionary:
    if info.is_empty():return {}
    var slot:int=info.bones.find(bone_id)
    if slot<0:return {}
    var root:int=info.component_roots[slot]
    var bones:=PackedInt32Array()
    for i in info.bones.size():
        if info.component_roots[i]==root:bones.append(info.bones[i])
    return {"root_bone":root,"bones":bones,"mass":info.component_masses[slot],"anchored":info.anchored_bones.has(bone_id),"resident":info.resident_bones.has(bone_id)}

func held_mass() -> float:
    if held_body()<0:return 0.0
    return _held_mass if _held_bone>=0 else _held.mass

func held_bone() -> int:
    return _held_bone if held_body()>=0 else -1

func held_body() -> int:
    return _held_id if _grip_attached and is_instance_valid(_held) and not _held.is_queued_for_deletion() else -1

# The native checkpoint owns pose and velocity. Keep only the relationship
# here. A reused network slot must never inherit the previous player's grip.
func _capture_grip() -> Dictionary:
    var id:=held_body()
    if id<0 or not runtime or runtime.player_grip()!=id:return {}
    var identity:=persistent_id(id)
    var actor:=persistent_id(0)
    var owner_body:=get_motion(id) if _held_bone>=0 else get_body(id)
    if identity<=0 or actor<=0 or not owner_body or owner_body.get_meta(&"persistent_id",0)!=identity:return {}
    if _held!=(rig_bone(id,_held_bone) if _held_bone>=0 else owner_body):return {}
    var manual:=not _managed_motion.has(id) if _held_bone>=0 else not _grip_created and not _local_bodies.has(id)
    return {"actor":actor,"target":identity,"bone":_held_bone,"manual":manual}

func _can_restore_grip(saved:Dictionary) -> bool:
    if not player_grab_enabled or not motion_layer or not static_layer:return false
    if static_collision!=1 and (static_collision!=0 or not is_instance_valid(_world_root)):return false
    if saved.bone<0:return scene_body_layer!=0
    return saved.manual or (motion_policy==3 and motion_limit>=2)

# Run at the physics boundary once the restored collision window is ready.
# Bind before the proximity scan can spend the remaining motion slots.
func _restore_grip(saved:Dictionary,delta:float) -> bool:
    if persistent_id(0)!=saved.actor or not _can_restore_grip(saved):return false
    var id:=resolve_id(saved.target)
    if id<=0 or persistent_id(id)!=saved.target:return false
    var data:=read_entity(id)
    if not data or data.parent_id()!=-1 or data.has_native_rig()!=(saved.bone>=0):return false
    if not get_motion(0):
        if motion_policy==0:
            if not adopt_character(0,motion_layer,motion_mask|static_layer):return false
        elif not _manage_motion(0,false):return false
    if not runtime or persistent_id(id)!=saved.target:return false
    if saved.bone>=0:
        if saved.manual and not adopt_rig(id,motion_layer,motion_mask|static_layer):return false
        if not grab_rig(id,saved.bone):return false
    else:
        if saved.manual and not adopt_body(id,scene_body_layer,scene_body_mask|static_layer):return false
        if not grab_body(id):return false
    _sync_grip(delta)
    return runtime!=null and held_body()==id and held_bone()==saved.bone and persistent_id(id)==saved.target

func drop_body() -> bool:
    if not runtime or _resuming or (runtime.player_grip()<0 and _held_id<0):return false
    runtime.set_player_grip(-1)
    _end_grip()
    return true

func _end_grip():
    var id:=_held_id
    var notify:=_grip_attached
    _grip_attached=false
    var owned:=_grip_created and is_instance_valid(_held) and get_body(id)==_held
    _held=null
    _held_id=-1
    _held_bone=-1
    _held_mass=0.0
    _held_group.clear()
    _grip_created=false
    if owned:release_body(id)
    if notify:body_dropped.emit(id)

func _start_rig_grip(id:int,eye:Vector3,direction:Vector3) -> bool:
    var info:=inspect_motion(id,true)
    if not info.get("native_ragdoll",false) and not info.get("native_prop",false):return false
    var requested:int=runtime.player_grip_bone()
    var pick:=-1
    var best:=INF
    # Explicit picks use the physical parent of the OGF hit. With no bone
    # specified, prefer the part nearest the player's forward ray.
    for i in info.bones.size():
        var bone:int=info.bones[i]
        if requested>=0 and requested!=bone:continue
        if info.anchored_bones.has(bone) or info.component_masses[i]>grab_rig_mass_limit:continue
        var at:Vector3=info.bone_poses[i].origin
        var offset:=at-eye
        if offset.length()>grab_reach or not _covers_body(at,.5):continue
        var along:=offset.dot(direction)
        var score:=(offset-direction*maxf(0,along)).length_squared()+offset.length_squared()*.01
        if score<best:
            pick=bone
            best=score
    if pick<0:return false
    var holder:=get_motion(id)
    if not holder:
        if motion_policy!=3 or _managed_motion.size()>=motion_limit or not motion_layer or not static_layer:return false
        if info.broken_joints.is_empty() and not _covers_body(info.position,3.0):return false
        if not _manage_motion(id,true,eye,pick):return false
        # Admission emits signals. A graph may have dropped the item or
        # closed the world. Never bind a replacement to this request.
        if not runtime or _resuming or runtime.player_grip()!=id:return false
        holder=get_motion(id)
    if not holder or holder.is_queued_for_deletion():return false
    if _managed_motion.has(id) and not rig_bone(id,pick):
        if runtime.stream_fragments(id,to_local(eye),motion_radius,_collision.motion_bounds(),pick)!=1:return false
    var part:=rig_bone(id,pick)
    if not part or part.freeze or part.is_queued_for_deletion():return false
    _held=part
    _held_id=id
    _held_bone=pick
    var group:=_component(info,pick)
    _held_mass=group.mass
    _held_group=group.bones
    _grip_created=false
    return true

func _start_grip(id:int,eye:Vector3,direction:Vector3) -> bool:
    var existing:=get_body(id)
    if not existing:
        var entity:=read_entity(id)
        if entity and entity.has_native_rig():return _start_rig_grip(id,eye,direction)
    var point:Vector3
    var mass:float
    if existing:
        point=existing.global_position
        mass=existing.mass
    else:
        if not scene_body_layer or not static_layer:return false
        var info:=inspect_body(id)
        if info.is_empty():return false
        point=info.transform.origin
        mass=info.mass
        if not _covers_body(point,info.size.length()*.5+info.center.length()+.5):return false
    if mass>grab_mass_limit or eye.distance_to(point)>grab_reach:return false
    var prop:=existing if existing else adopt_body(id,scene_body_layer,scene_body_mask|static_layer)
    if not prop:return false
    if prop.freeze:
        if not existing:release_body(id)
        return false
    _held=prop
    _held_id=id
    _grip_created=not existing
    return true

func _sync_grip(delta:float):
    var wanted:int=runtime.player_grip()
    if _held_id>=0 and wanted!=_held_id:
        _end_grip()
        if not runtime or _resuming:return
        wanted=runtime.player_grip()
    if wanted<0:return
    var player:=get_motion(0) as CharacterBody3D
    var eye:=eye_position()
    var direction:=look_direction()
    if not is_finite(grab_rig_mass_limit) or not is_finite(grab_reach) or not is_finite(grab_force_limit) or not is_finite(grab_hold_distance) or not is_finite(grab_mass_limit) or grab_force_limit<=0 or grab_hold_distance<=0:
        drop_body()
        return
    if not player_grab_enabled or not player or not eye.is_finite() or direction.is_zero_approx() or eye.distance_to(player.global_position)>2.6:
        drop_body()
        return
    var fresh:=_held_id<0
    if fresh and not _start_grip(wanted,eye,direction):
        if runtime and not _resuming and runtime.player_grip()==wanted:drop_body()
        return
    var rig:=_held_bone>=0
    var current:=rig_bone(wanted,_held_bone) if rig else get_body(wanted)
    if not is_instance_valid(_held) or _held.is_queued_for_deletion() or current!=_held or _held.freeze or (_held_mass>grab_rig_mass_limit if rig else _held.mass>grab_mass_limit):
        drop_body()
        return
    var center:=_held.to_global(_held.center_of_mass)
    if center.distance_to(eye)>grab_reach+.5 or not _covers_body(center,.5):
        drop_body()
        return
    var exclude:Array[RID]=[player.get_rid(),_held.get_rid()]
    if rig:
        for sibling in _held.get_parent().get_children(true):
            # Detached siblings can now obstruct the line of sight.
            if sibling is RigidBody3D and sibling!=_held and _held_group.has(sibling.get_meta(&"bone_id",-1)):
                exclude.append(sibling.get_rid())
    var ray:=PhysicsRayQueryParameters3D.create(eye,center,static_layer|scene_body_mask|motion_layer,exclude)
    if not get_world_3d().direct_space_state.intersect_ray(ray).is_empty():
        drop_body()
        return
    # Implicit spring, bounded force. Keep collision response and angular motion in Jolt.
    var offset:=eye+direction*minf(grab_hold_distance,grab_reach)-center
    var rate:=minf(14.0,.45/maxf(.001,delta))
    var acceleration:=(offset*rate*rate+(player.velocity-_held.linear_velocity)*(2.0*rate))/pow(1.0+delta*rate,2)
    _held.sleeping=false
    # A light wrist must be able to pull a heavier torso. Share a bounded
    # fraction of the load without applying the full rig mass at one joint.
    var effective_mass:=minf(_held_mass,_held.mass*2.0) if rig else _held.mass
    _held.apply_central_force((acceleration*effective_mass).limit_length(grab_force_limit))
    if fresh:
        _grip_attached=true
        body_grabbed.emit(wanted,_held)

## True even while a streamed prop is outside the local physics window.
func has_native_prop(id: int) -> bool:
    var entity:=read_entity(id)
    return entity!=null and entity.has_native_prop()

func get_body(id: int) -> RigidBody3D:
    return runtime.get_body(id) if runtime else null

func adopt_body(id: int, layer: int=1, mask: int=1) -> RigidBody3D:
    if not runtime or _resuming or layer<0 or layer>0xffffffff or mask<0 or mask>0xffffffff:
        return null
    var node: RigidBody3D=runtime.adopt_body(id,self,layer,mask)
    if node:node.set_meta(&"persistent_id",persistent_id(id))
    if node and is_instance_valid(_world_root):
        var key:=registry_key(id,&"physics")
        if not _world_root.track_entity(key,node):
            runtime.release_body(id)
            return null
    return node

func release_body(id: int) -> bool:
    if not runtime:return false
    var node:=get_body(id)
    var ok:bool=runtime.release_body(id)
    _untrack_retired(node,"physics",id)
    return ok

# Native owners queue deletion. Release the registry key now so a new body
# can claim the same entity in this tick without waiting for tree_exiting.
func _untrack_retired(node:Node3D,group:String,id:int):
    if is_instance_valid(node) and node.is_queued_for_deletion() and is_instance_valid(_world_root):
        # identify() intentionally excludes queued nodes. Use the original
        # owner's identity even if the network slot has been recycled.
        var identity:int=node.get_meta(&"persistent_id",0)
        var suffix:=str(identity) if identity>0 else "local/%d"%id
        var key:=StringName("%s/%s/%s"%[_world_root.get_path_to(self),group,suffix])
        _world_root.release_entity(key,node)

func physics_body(id: int, impulse: Vector3 = Vector3.ZERO) -> Dictionary:
    if not runtime or _resuming or not impulse.is_finite():
        return {}
    var body:=get_body(id)
    if body:
        if impulse.length_squared()>10000.0*10000.0:return {}
        # The backend may still be installing shapes on the adoption tick.
        # Apply the central impulse from the authoritative mass even then.
        if not impulse.is_zero_approx():
            body.sleeping=false
            body.linear_velocity+=impulse/body.mass
        return {"mass":body.mass,"velocity":body.linear_velocity,"scene_body":true}
    var axes := global_basis.orthonormalized()
    var state: Dictionary=runtime.physics_body(id,axes.transposed()*impulse)
    if not state.is_empty():
        state.velocity=axes*state.velocity
    return state

func _physics_process(delta: float):
    if _boot_menu_pending:
        _boot_menu_pending=false
        if not runtime or not runtime._boot_menu():
            shutdown()
            resume_failed.emit(-1,"Could not initialise the world menu")
            return
        _in_menu=true
        if is_instance_valid(loading_screen):loading_screen.hide()
        if _resuming:
            var owner_node:=_resume_owner
            _resuming=false
            _resume_owner=null
            if is_instance_valid(owner_node) and owner_node.load_world(owner_node.resume_slot):return
            resume_failed.emit(-1,"Checkpoint unavailable")
        if runtime and _in_menu:menu_entered.emit()
        return
    if _in_menu or _owns_pause:return
    if _leaving:
        var checkpoint:=_restart_file
        _restart_file=""
        _finish_level(true,not checkpoint.is_empty())
        if not checkpoint.is_empty() and _resuming and is_instance_valid(_resume_owner):
            if not runtime or not _in_menu or not runtime._start_checkpoint(checkpoint) or not _open_world(false):
                if is_instance_valid(_resume_owner):_resume_owner._finish("Checkpoint restart refused")
        return
    if runtime and delta>0:
        if _gradient_dirty and not _resuming:
            var weight:=gradient_strength if color_gradient and color_gradient.get_point_count() else 0.0
            if runtime.set_color_gradient(color_gradient,weight):_gradient_dirty=false
        if _last_cover!=ground_cover_distance and runtime.set_ground_cover_distance(ground_cover_distance):
            _last_cover=ground_cover_distance
        _sync_stance()
        _sync_spawn_window()
        _sync_water()
        last_step=runtime.step(delta)
        if last_step.has("observer_position"):
            _eye=last_step.observer_position
            _forward=last_step.observer_forward
        if not runtime.active():
            shutdown()
            return
        # Take the paired snapshot before any gameplay signal or another
        # fixed step can advance the graph beyond the saved A-Life state.
        if last_step.has("saved_checkpoint") and has_meta(&"gre_save_owner"):
            var writer:=instance_from_id(get_meta(&"gre_save_owner"))
            if is_instance_valid(writer):
                writer._capture_step(last_step.saved_checkpoint,last_step.tick,last_step.frame)
            if not runtime:return
        if not last_step.is_empty():
            # R4 registers its controls while loading, before xrGame publishes
            # a Lua service. Prime the renderer at the first safe fiber yield.
            if is_simulation_only() or not last_step.render_ready:
                _post_sent.clear()
                _post_waiting=0
            elif _post_sent.is_empty():
                _update_post(true)
                if not runtime:return
            _update_loading()
            if not runtime:return
        if not last_step.is_empty() and last_step.ready and not _resuming:
            var water:=water_state()
            if water!=_last_water_state:
                _last_water_state=water
                water_state_changed.emit(water)
                if not runtime or _resuming:return
            var ladder:=active_ladder()
            if ladder!=_last_ladder:
                _last_ladder=ladder
                ladder_changed.emit(ladder)
                if not runtime or _resuming:return
            var stance:=player_stance()
            if stance!=_last_stance:
                _last_stance=stance
                if stance>=0:player_stance_changed.emit(stance)
                if not runtime or _resuming:return
            for event in runtime.take_motion_events():
                if event.has("floor_material"):
                    floor_material_changed.emit(event.id,event.floor_material)
                elif event.has("destination"):
                    relocation_resolved.emit(event.id,event.destination,event.accepted)
                elif event.has("bone_id"):
                    rig_hit.emit(event.id,event.bone_id,event.impulse,event.torque,event.hits)
                elif event.has("joint"):
                    if _held_id==event.id and _held_bone>=0:
                        var piece:=rig_component(_held_id,_held_bone)
                        if piece.is_empty() or piece.anchored:
                            drop_body()
                            if not runtime or _resuming:return
                        else:
                            _held_mass=piece.mass
                            _held_group=piece.bones
                    rig_fractured.emit(event.id,event.joint,event.force,event.torque)
                else:
                    character_impact.emit(event.id,event.speed,event.power,event.point,event.normal)
                if not runtime or _resuming:return
            simulation_advanced.emit(last_step.tick,last_step.frame,last_step.time_ms)
            _update_watches()
            for i in 128:
                if not runtime or _resuming:
                    break
                var message: Dictionary=runtime.pop_event()
                if message.is_empty():
                    break
                if message.name=="gre.frame.screenshot":
                    request_screenshot()
                else:
                    script_event.emit(message.name,message.data)
    var enabled := static_collision==1 or (static_collision==0 and is_instance_valid(_world_root))
    var binding_grip:bool=_resuming and is_instance_valid(_resume_owner) and _resume_owner._waiting_for_grip()
    if binding_grip and not enabled:
        _resume_owner._finish("Static collisions disabled during grip restore")
        return
    if not enabled or not runtime or current.is_empty() or (_resuming and not binding_grip):
        if not _resuming:
            if _held_id>=0 or (runtime and runtime.player_grip()>=0):drop_body()
            release_local_motion()
            release_local_bodies()
        _drop_collision()
        return
    if not is_instance_valid(_collision):
        _collision=GammaXRayCollision.new()
        if not _collision.attach_runtime(runtime):
            _collision.free()
            _collision=null
            return
        _collision.name="StaticGeometry"
        _collision.collision_layer=static_layer
        _collision.live_window_changed.connect(func(cell,faces):collision_changed.emit(cell,faces))
        _collision.read_failed.connect(func():collision_unavailable.emit())
        add_child(_collision,false,Node.INTERNAL_MODE_BACK)
        if is_instance_valid(_world_root):
            _world_root.track_entity(StringName("%s/cform"%_world_root.get_path_to(self)),_collision)
    _collision.collision_layer=static_layer
    var focus := _world_root.get_observer() if is_instance_valid(_world_root) else null
    var eye:=focus.global_position if focus else to_global(_eye)
    if binding_grip:
        # The observer can still be at the old level's location.
        var at:=eye_position()
        if at.is_finite():
            _collision.sync_runtime(at)
            if runtime and is_instance_valid(_resume_owner) and is_instance_valid(_collision) and _collision.gamma_collision_ready(at) and _covers_body(at,grab_reach+3.0):
                _resume_owner._finish("",delta)
        return
    _collision.sync_runtime(eye)
    if motion_policy or not _managed_motion.is_empty() or not _pending_ragdolls.is_empty():
        _update_motion(eye)
    # Give an explicit grab priority over the rotating proximity scan.
    if runtime and not _resuming:_sync_grip(delta)
    if runtime and not _resuming and (scene_body_limit or not _local_bodies.is_empty()):
        _update_local_bodies(eye,delta)

func configure_motion(policy:int, limit:int, radius:float, layer:int, mask:int) -> bool:
    if policy<0 or policy>3 or limit<1 or limit>64 or not is_finite(radius) or radius<1 or radius>12:
        return false
    if layer<=0 or layer>0xffffffff or mask<0 or mask>0xffffffff:return false
    motion_policy=policy
    motion_limit=limit
    motion_radius=radius
    motion_layer=layer
    motion_mask=mask
    if not policy:release_local_motion()
    return true

func _return_motion(id:int):
    var body:Node3D=get_motion(id)
    var previous:Dictionary=_managed_motion[id]
    _managed_motion.erase(id)
    if body and previous.instance==body.get_instance_id():
        release_motion(id)
    elif is_instance_id_valid(previous.instance):
        # The native sync may retire a body before this world sees the death.
        # Free the key before track_entity sees the replacement in this tick.
        _untrack_retired(instance_from_id(previous.instance) as Node3D,"motion",id)
    motion_left.emit(id)

func release_local_motion():
    for id in _managed_motion.keys():
        if _managed_motion.has(id):_return_motion(id)
    _motion_ids.clear()
    _motion_index=0
    _pending_ragdolls.clear()

func _sync_spawn_window():
    var enabled := static_collision==1 or (static_collision==0 and is_instance_valid(_world_root))
    if not (_jolt_space and direct_npc_spawn):
        runtime.set_spawn_window(Vector3.ZERO,0.0,0,false)
        return
    # Keep graph navigation available for newly spawned walkers even when
    # automatic Jolt admission is paused. No capsule or rig slots are offered.
    if not enabled or motion_policy<2 or not motion_layer or not static_layer or _resuming:
        runtime.set_spawn_window(Vector3.ZERO,motion_radius,0,false)
        return
    # Keep the player's place even before the first collision window arrives.
    var slots := maxi(0,motion_limit-_managed_motion.size()-int(not _managed_motion.has(0)))
    var observer := _world_root.get_observer() if is_instance_valid(_world_root) else null
    var focus := to_local(observer.global_position) if observer else _eye
    var ready := is_instance_valid(_collision) and _collision.gamma_collision_ready(to_global(focus))
    if not ready and is_instance_valid(_collision):
        slots=0
    runtime.set_spawn_window(focus,motion_radius,slots,ready,motion_policy==3)

func _near_motion(id:int,eye:Vector3,reserved:bool=false) -> bool:
    if get_motion(id) or get_body(id):return false
    if not reserved and not objects.has(id):return false
    var data:GammaGameEntity
    var point:Vector3
    if reserved:
        # The periodic scene snapshot can lag behind this tick's server spawn.
        data=read_entity(id)
        if not data or not data.is_living() or not data.alive():return false
        point=to_global(data.position())
    else:
        point=to_global(objects[id].position)
    var reach:float=current.fracture_reach.get(id,-1.0) if motion_policy==3 and not reserved else -1.0
    if point.distance_to(eye)>motion_radius+maxf(reach,0.0):return false
    if reach<0 and not _covers_body(point,3.0):return false
    if not data:data=read_entity(id)
    if reach>=0 and (not data or not data.has_native_rig() or persistent_id(id)!=objects[id].identity):return false
    if not data or data.parent_id()!=-1:return false
    var rig:=not (data.is_living() and data.alive())
    if rig and (motion_policy!=3 or not (data.has_native_rig() or data.has_shell())):return false
    return _manage_motion(id,rig,eye)

func _manage_motion(id:int,rig:bool,eye:=Vector3.ZERO,held:=-1) -> bool:
    var mask:=motion_mask|static_layer
    var body:=_adopt_motion(id,rig,motion_layer,mask,eye,motion_radius if rig else 0.0,held)
    if not body:return false
    # A rig holder is at the world origin. Remember its first physical bone
    # before graph callbacks can attach helpers or change the child order.
    var anchor:Node3D=body.get_child(0,true) as RigidBody3D if rig and body.get_child_count(true)>0 else body
    if rig and not anchor is RigidBody3D:
        release_motion(id)
        return false
    _managed_motion[id]={"instance":body.get_instance_id(),"rig":rig,"anchor":anchor,"layer":motion_layer,"mask":mask}
    motion_entered.emit(id,body)
    if rig and runtime and is_instance_valid(body) and get_motion(id)==body:
        var data:=read_entity(id)
        if data and data.is_living() and not data.alive():
            ragdoll_entered.emit(id,body)
    return true

func _claim_ragdoll(eye:Vector3) -> bool:
    # A shell may appear several ticks after death. Retry only recent losses,
    # rechecking ID, type and distance before allocating any Jolt nodes.
    for id in _pending_ragdolls.keys():
        var data:=read_entity(id)
        if not data or not data.is_living() or data.alive() or data.parent_id()!=-1 or get_motion(id) or get_body(id):
            _pending_ragdolls.erase(id)
            continue
        var p:=to_global(data.position())
        if p.distance_to(eye)>motion_radius+2.0 or not _covers_body(p,3.0):
            _pending_ragdolls.erase(id)
            continue
        if (data.has_native_rig() or data.has_shell()) and _manage_motion(id,true,eye):
            _pending_ragdolls.erase(id)
            return true
    return false

func _update_motion(eye:Vector3):
    var enabled:=motion_policy>0 and motion_layer!=0 and static_layer!=0
    # Age every candidate even when the collision window or budget is full.
    for id in _pending_ragdolls.keys():
        _pending_ragdolls[id]-=1
        if _pending_ragdolls[id]<=0:_pending_ragdolls.erase(id)
    for id in _managed_motion.keys():
        if not _managed_motion.has(id):continue
        var body:=get_motion(id)
        var old:Dictionary=_managed_motion[id]
        var keep:bool=enabled and body!=null and body.get_instance_id()==old.instance
        keep=keep and (id==0 or motion_policy>=2) and (not old.rig or motion_policy==3)
        keep=keep and old.layer==motion_layer and old.mask==(motion_mask|static_layer)
        var islands:=-1
        if keep and old.rig and body.has_meta(&"native_prop"):
            islands=runtime.stream_fragments(id,to_local(eye),motion_radius,_collision.motion_bounds(),_held_bone if _held_id==id else -1)
            if islands==0:keep=false
        if keep and islands<0:
            keep=is_instance_valid(old.anchor) and not old.anchor.is_queued_for_deletion()
            if keep:
                var point:Vector3=old.anchor.global_position
                keep=_covers_body(point,3.0)
                # Do not retire a jumping character in midair when only the
                # radius or the budget shrinks. Retire on the first floor contact.
                if keep and id>0 and not old.rig and (point.distance_to(eye)>=motion_radius+2.0 or _managed_motion.size()>motion_limit):
                    if monster_leaping(id):continue
                keep=keep and point.distance_to(eye)<motion_radius+2.0
        if not keep or (id!=0 and _managed_motion.size()>motion_limit):
            if enabled and motion_policy==3 and not body and not old.rig:
                _pending_ragdolls[id]=30
            _return_motion(id)
            if not runtime or _resuming:return
    if not enabled or motion_policy!=3:_pending_ragdolls.clear()
    if not enabled or not is_instance_valid(_collision) or not _collision.gamma_collision_ready(eye):return
    if _managed_motion.size()<motion_limit:_near_motion(0,eye)
    if not runtime or _resuming:return
    if _managed_motion.size()<motion_limit and not _pending_ragdolls.is_empty() and _claim_ragdoll(eye):return
    if motion_policy<2 or _managed_motion.size()>=motion_limit:return
    # Give reservations priority over adoption of already simulated objects.
    for id in last_step.get("pending_characters",[]):
        if not runtime or _managed_motion.size()>=motion_limit:return
        if _near_motion(id,eye,true):return
    if _motion_index>=_motion_ids.size():
        _motion_ids=objects.keys()
        _motion_index=0
    for i in 32:
        if _motion_index>=_motion_ids.size():break
        var id:int=_motion_ids[_motion_index]
        _motion_index+=1
        if id!=0 and _near_motion(id,eye):break

func configure_scene_bodies(limit: int, radius: float, layer: int, mask: int) -> bool:
    if limit<0 or limit>256 or not is_finite(radius) or radius<1.0 or radius>12.0:
        return false
    if layer<1 or layer>0xffffffff or mask<0 or mask>0xffffffff:return false
    scene_body_limit=limit
    scene_body_radius=radius
    scene_body_layer=layer
    scene_body_mask=mask
    if limit==0:release_local_bodies()
    return true

func local_body_count() -> int:
    return _local_bodies.size()

func release_local_bodies():
    for id in _local_bodies.keys():
        if get_body(id)==_local_bodies[id].node:release_body(id)
    _local_bodies.clear()
    _candidates.clear()
    _cursor=0

func _covers_body(point: Vector3, radius: float) -> bool:
    var margin:=Vector3.ONE*radius
    return _collision.covers_point(point-margin) and _collision.covers_point(point+margin)

func _update_local_bodies(eye: Vector3, delta: float):
    var limit:=clampi(scene_body_limit,0,256) if scene_body_layer and static_layer else 0
    var radius:=clampf(scene_body_radius,1.0,12.0)
    # Release with hysteresis and a velocity margin before the static window moves.
    for id in _local_bodies.keys():
        var body:=get_body(id)
        if not body or body!=_local_bodies[id].node:
            _local_bodies.erase(id)
            continue
        var margin:float=_local_bodies[id].margin+body.linear_velocity.length()*delta*2.0
        if _local_bodies.size()>limit or body.global_position.distance_to(eye)>radius+2.0 or not _covers_body(body.global_position,margin):
            release_body(id)
            _local_bodies.erase(id)
        else:
            body.collision_layer=scene_body_layer
            body.collision_mask=scene_body_mask|static_layer
    if _local_bodies.size()>=limit or not _collision.gamma_collision_ready(eye):return
    if _cursor>=_candidates.size():
        _candidates=objects.keys()
        _cursor=0
    var acquired:=0
    # Bound both inspection and shape creation per tick. Manual ownership is independent.
    for i in 32:
        if _cursor>=_candidates.size() or _local_bodies.size()>=limit or acquired>=2:break
        var id:int=_candidates[_cursor]
        _cursor+=1
        if not objects.has(id) or get_body(id) or to_global(objects[id].position).distance_to(eye)>radius:continue
        var info:=inspect_body(id)
        if info.is_empty():continue
        var margin:float=info.size.length()*0.5+info.center.length()+0.5
        if not _covers_body(info.transform.origin,margin+info.linear_velocity.length()*delta*2.0):continue
        var body:=adopt_body(id,scene_body_layer,scene_body_mask|static_layer)
        if body:
            _local_bodies[id]={"node":body,"margin":margin}
            acquired+=1

var _shutting_down := false

## Pause the same SceneTree that drives XR and Jolt. Menu input can run in Always mode.
func set_game_paused(value:bool) -> bool:
    if not is_inside_tree() or not runtime or _shutting_down or _leaving:return false
    if value:
        if _owns_pause:return true
        if _in_menu or _loading or _resuming or current.is_empty() or get_tree().paused:return false
        if has_meta(&"gre_save_owner") or not _inventory_writes.is_empty():return false
        _release()
        _owns_pause=true
        get_tree().paused=true
        pause_changed.emit(true)
    elif _owns_pause:
        _resume_tree()
    elif get_tree().paused:return false
    return true

func is_game_paused() -> bool:
    return _owns_pause

func _resume_tree():
    if not _owns_pause:return
    _owns_pause=false
    if is_inside_tree():get_tree().paused=false
    pause_changed.emit(false)

## The GRE scene stays alive. Show your menu on menu_entered.
func return_to_menu() -> bool:
    if not runtime or _in_menu or _leaving or _loading or _resuming or _shutting_down:return false
    if current.is_empty() or not last_step.get("ready",false) or has_meta(&"gre_save_owner") or not _inventory_writes.is_empty():return false
    _leaving=true
    _resume_tree()
    return true

func in_menu() -> bool:
    return _in_menu

## Start another campaign with the same content mount and graphics device.
func new_game() -> bool:
    if not runtime or not _in_menu or _shutting_down or not runtime._start_world():return false
    return _open_world(true)

func _start_checkpoint(owner_node:Node, checkpoint:String) -> bool:
    if not runtime or _shutting_down or _resuming or _leaving or _loading:return false
    if _in_menu:
        if not runtime._start_checkpoint(checkpoint):return false
    else:
        if current.is_empty() or not last_step.get("ready",false):return false
        # Request now, retire at the next physics boundary. Leave only the
        # level, keeping the core, asset mount and GPU queue in this process.
        _restart_file=checkpoint
        _leaving=true
    _resuming=true
    _resume_owner=owner_node
    return _leaving or _open_world(false)

func _open_world(fresh:bool) -> bool:
    _in_menu=false
    _elapsed=1.0
    _last_cover=-1
    _gradient_dirty=true
    _post_sent.clear()
    _last_profile.clear()
    _post_waiting=0
    _post_check=false
    _last_stance=-1
    _last_ladder=0
    _last_water_state=WaterState.DRY
    _sent_stance=-1
    _prior_mouse=Input.mouse_mode
    set_process(true)
    if fresh:
        if is_instance_valid(_world_root):_world_root.reset_regions()
        new_game_starting.emit()
    if not runtime:return false
    _apply_weather()
    _begin_loading()
    return true

func shutdown():
    _finish_level(false)

func _finish_level(keep_core:bool,restarting:bool=false):
    if _shutting_down:return
    _shutting_down = true
    _resume_tree()
    _boot_menu_pending=false
    _restart_file=""
    var was_menu:=_in_menu
    _leaving=false
    # Both transitions retire physics. A live handback here would create
    # an ODE actor for the last instant before net_Stop destroys the level.
    if runtime:runtime._begin_shutdown()
    _capture_pending = false
    _screenshot_pending = false
    _end_grip()
    _geometry_revision=0
    if _loading and is_instance_valid(loading_screen):loading_screen.hide()
    _loading=false
    _load_cycle=0
    _load_fraction=-1.0
    release_local_motion()
    release_local_bodies()
    # Loading a checkpoint directly keeps keyed watches. Re-emit the first
    # restored record even when its fields exactly match the previous one.
    if restarting:
        for watch in _watched.values():watch.record={}
    else:
        _watched.clear()
    last_step={}
    _drop_collision()
    _restore_output()
    set_process(false)
    if runtime:
        _release()
        if is_instance_valid(_surface):
            _surface.hide()
            _surface.queue_free()
            _surface = null
        if is_instance_valid(_screen):
            _screen.texture = null
        texture = null
        _in_menu=keep_core and runtime._leave_world()
        if not _in_menu:
            runtime.stop()
            runtime = null
            runtime_closed.emit()
        current = {}
        _active_level = ""
        _eye = Vector3.ZERO
        _forward = Vector3.ZERO
        objects = {}
        _lookups.clear()
        _inventory_writes.clear()
        _placement_replies.clear()
        _placements.clear()
        _placement_cursor = 0
        _startup_token=0
        _subject=null
        _motion_ids.clear()
        _motion_index=0
        _pending_ragdolls.clear()
        _candidates.clear()
        _cursor=0
        _restored_slot=-1
        if not was_menu:stopped.emit()
    _shutting_down = false
    if _in_menu and not restarting:menu_entered.emit()

func _exit_tree():
    shutdown()

# Coordinates exposed by these helpers are in GRE world space.
func has_active_object(id: int) -> bool:
    return objects.has(id)

func active_object_position(id: int) -> Vector3:
    return to_global(objects[id].position) if objects.has(id) else Vector3.INF

func active_object_section(id: int) -> String:
    return objects[id].section if objects.has(id) else ""

func nearby_objects(origin: Vector3, radius_m: float, section_filter: String) -> PackedInt32Array:
    var ids := PackedInt32Array()
    if not origin.is_finite() or not is_finite(radius_m) or radius_m<0:
        return ids
    for id in objects:
        var item: Dictionary = objects[id]
        if not section_filter.is_empty() and not item.section.matchn(section_filter):
            continue
        if origin.distance_squared_to(to_global(item.position))<=radius_m*radius_m:
            ids.append(id)
    return ids

func nearest_object(origin: Vector3, radius_m: float, section_filter: String) -> int:
    var best := -1
    var distance := INF
    for id in nearby_objects(origin,radius_m,section_filter):
        var d := origin.distance_squared_to(active_object_position(id))
        if d<distance or (d==distance and id<best):
            best = id
            distance = d
    return best

func set_player_input(active: bool, lock_pointer: bool) -> void:
    take_input = active
    capture_mouse = lock_pointer
    if runtime and not active:
        _release()

func set_light_colors(direct: Color, ambient: Color, fog: Color) -> void:
    sun_tint = direct
    ambient_tint = ambient
    fog_tint = fog

func eye_position() -> Vector3:
    return to_global(_eye) if not current.is_empty() else Vector3.INF

func look_direction() -> Vector3:
    return (global_basis*_forward).normalized() if not current.is_empty() else Vector3.ZERO

func is_looking_at(point: Vector3, max_distance: float, half_angle_degrees: float) -> bool:
    if current.is_empty() or not point.is_finite() or not is_finite(max_distance) or max_distance<=0 or half_angle_degrees<0 or half_angle_degrees>180:
        return false
    var delta := point-eye_position()
    var direction := look_direction()
    return direction!=Vector3.ZERO and delta.length_squared()<=max_distance*max_distance and direction.dot(delta.normalized())>=cos(deg_to_rad(half_angle_degrees))

func _register_resume(owner_node: Node) -> bool:
    if start_in_menu or not current.is_empty() or is_instance_valid(_resume_owner):
        return false
    _resume_owner = owner_node
    _resuming = true
    return true

func _end_resume(slot:int,reason:String,grip:Dictionary={},delta:float=0.0) -> String:
    if not _resuming:return reason
    _resuming = false
    _resume_owner = null
    if reason.is_empty() and not grip.is_empty() and not _restore_grip(grip,delta):
        reason="Cannot restore the saved grip"
    if not reason.is_empty():
        resume_failed.emit(slot,reason)
        if runtime:
            shutdown()
        return reason
    _restored_slot = slot
    _elapsed = 1.0
    return reason

func _marker_snapshot() -> Dictionary:
    var markers := {}
    for ref in _markers.values():
        var marker = ref.get_ref()
        if is_instance_valid(marker) and marker.is_inside_tree() and marker.world==self:
            # Streamed bindings travel with the region's compressed page.
            if not is_instance_valid(marker._region):
                markers[str(get_path_to(marker))] = [marker.section,marker.spawned_identity]
    return markers

func _restore_markers(saved: Dictionary):
    for ref in _markers.values():
        var marker = ref.get_ref()
        if is_instance_valid(marker) and marker.is_inside_tree() and marker.world==self:
            if is_instance_valid(marker._region):continue
            var state = saved.get(str(get_path_to(marker)),[])
            if state is Array and state.size()==2 and state[0]==marker.section and state[1] is int:
                marker._rebind(state[1] if state[1]>=4294967296 else 0)

func _squad_nodes() -> Dictionary:
    var nodes := {}
    for ref in _squads:
        var node = ref.get_ref()
        if is_instance_valid(node) and node.is_inside_tree() and node.world==self:
            nodes[str(get_path_to(node))] = node
    return nodes

## Settings are sent only when the effective configuration changes. Sending
## is separate from acknowledgement by the render thread.
func configure_horizon(quality: int, grade: bool, glow: bool, contacts: bool, temporal: bool) -> bool:
    if quality<0 or quality>3:
        return false
    post_mode = 1
    post_quality = quality
    color_grading = grade
    bloom = glow
    contact_shading = contacts
    temporal_filter = temporal
    return true

func configure_lens(mode: int, metres: float, pixels: int) -> bool:
    if mode<0 or mode>2 or not is_finite(metres) or metres<0.22 or metres>500 or pixels<1 or pixels>24:
        return false
    if post_mode==0 and weather and Model.initialize():
        var v := Model.profile_values(weather)
        if Model.validate(v).is_empty():
            configure_horizon(v.Effects,true,v.Bloom>0,v.Contacts!=0,v.TAA!=0)
    post_mode = 1
    _subject = null
    lens_mode = mode
    focus_distance = metres
    aperture_radius = pixels
    return true

func focus_on_point(point: Vector3, pixels: int) -> bool:
    if current.is_empty() or not point.is_finite() or look_direction().is_zero_approx():
        return false
    var distance := (point-eye_position()).dot(look_direction())/global_basis.z.length()
    return configure_lens(2,distance,pixels)

func set_focus_style(style: int) -> bool:
    if style<0 or style>2:
        return false
    focus_style = style
    return true

func track_focus(subject: Node3D, local_offset: Vector3, seconds: float, pixels: int) -> bool:
    if not is_instance_valid(subject) or not subject.is_inside_tree() or not local_offset.is_finite() or not is_finite(seconds) or seconds<0 or seconds>5:
        return false
    if not focus_on_point(subject.to_global(local_offset),pixels):
        return false
    _subject = weakref(subject)
    _subject_offset = local_offset
    _subject_smoothing = seconds
    return true

func _follow_subject(delta: float):
    var target := _subject.get_ref() as Node3D
    if not is_instance_valid(target) or not target.is_inside_tree() or not target.is_visible_in_tree():
        _subject = null
        lens_mode = 1
        return
    var z := (target.to_global(_subject_offset)-eye_position()).dot(look_direction())/global_basis.z.length()
    if not is_finite(z) or z<0.22 or z>500:
        _subject = null
        lens_mode = 1
        return
    # Interpolate dioptres to avoid large focus jumps near the camera.
    var weight := 1.0 if _subject_smoothing==0 else 1.0-exp(-delta/_subject_smoothing)
    focus_distance = 1.0/lerpf(1.0/maxf(0.22,focus_distance),1.0/z,weight)

func use_environment_post(enabled: bool) -> void:
    _subject = null
    post_mode = 0 if enabled else 2

## Fixed render scale for graphics presets and visual graphs.
func configure_render_scale(percent:int) -> bool:
    if percent<50 or percent>100:return false
    render_scale_percent=percent
    return true

func configure_aim_blur(percent: int) -> bool:
    if percent<0 or percent>100:
        return false
    aim_edge_blur = percent
    return true

func configure_native_frame(enabled: bool, transparency: bool, distance_m: int, texture_size: int) -> bool:
    if distance_m<60 or distance_m>1500 or texture_size<0 or texture_size>3:
        return false
    native_level = enabled
    native_transparency = transparency
    native_distance = distance_m
    native_texture_size = texture_size
    return true

func configure_native_characters(characters: bool, hands: bool, distance_m: int, ray_geometry: bool = true) -> bool:
    if distance_m<10 or distance_m>400:
        return false
    native_characters = characters
    native_hands = hands
    character_distance = distance_m
    trace_characters = ray_geometry
    return true

func set_water_reflections(enabled: bool) -> void:
    water_reflections = enabled

func configure_light_transport(probe: bool, two_bounces: bool, history_percent: int) -> bool:
    if history_percent<0 or history_percent>95:
        return false
    reflection_probe = probe
    second_bounce = two_bounces
    light_history = history_percent
    return true

func configure_render_path(hdr: bool, reflections: bool, dx12: bool, shadows: bool, mirrors: bool, bounce: bool, fog: bool) -> bool:
    if (not dx12 and (shadows or mirrors or bounce or fog)) or (mirrors and not reflections):
        return false
    if post_mode!=1:
        if weather and Model.initialize() and Model.validate(Model.profile_values(weather)).is_empty():
            var v := Model.profile_values(weather)
            configure_horizon(v.Effects,true,v.Bloom>0,v.Contacts!=0,v.TAA!=0)
            lens_mode = 1 if v.Autofocus else 0
        post_mode = 1
    hdr_lighting = hdr
    wet_reflections = reflections
    direct12_compute = dx12
    ray_shadows = shadows
    ray_reflections = mirrors
    ray_bounce = bounce
    ray_fog = fog
    return true

func request_horizon_state() -> bool:
    if not runtime or is_simulation_only() or current.is_empty():
        return false
    _post_check = true
    return true

func _post_key() -> PackedInt32Array:
    var mask := 0
    var quality := post_quality
    var cm := 0
    var atmosphere := 0
    if weather and Model.initialize():
        var v := Model.profile_values(weather)
        if Model.validate(v).is_empty():
            atmosphere = (0 if v.Clouds else 32) | (0 if v.MultipleScatter else 64)
            if post_mode==0:
                quality = int(v.Effects)
                mask = 1 | (2 if v.Bloom>0 else 0) | (4 if v.Autofocus else 0) | (8 if v.Contacts else 0) | (16 if v.TAA else 0)
                if v.Reflections>0:
                    mask |= 256
                if hdr_lighting:
                    mask |= 128
                if direct12_compute:
                    mask |= 512
                    if v.Shadows==2:
                        mask |= 1024 | (int(v.RayReflection!=0 and v.Reflections>0)<<11) | (int(v.RayGI!=0)<<12) | (int(v.RayFog!=0)<<13)
    if post_mode==1:
        mask = int(color_grading) | (int(bloom)<<1) | (int(lens_mode!=0)<<2) | (int(contact_shading)<<3) | (int(temporal_filter)<<4)
        mask |= (int(hdr_lighting)<<7) | (int(wet_reflections)<<8)
        if direct12_compute:
            mask |= 512 | (int(ray_shadows)<<10) | (int(ray_reflections and wet_reflections)<<11) | (int(ray_bounce)<<12) | (int(ray_fog)<<13)
        if lens_mode==2:
            cm = roundi(focus_distance*100)
    var output := aperture_radius
    var peak := _display_peak()
    if _last_peak!=peak:
        _last_peak = peak
        display_output.emit(peak>0,maxf(1.0,peak/16.0))
    # Turning off post effects must not change the world renderer, reset
    # streaming, or switch an HDR window back to SDR.
    if native_level:
        var scale:=clampi(render_scale_percent,50,100)
        if scale!=100:quality |= scale<<16
        output |= peak<<22
        quality |= (int(not native_characters)<<4) | (int(not native_hands)<<5) | (character_distance<<6) | (int(not trace_characters)<<15)
        mask |= 512
        if post_mode==0 and not weather:
            mask |= 1|2|128|256
        if post_mode==1:
            mask |= (int(ray_shadows)<<10) | (int(ray_reflections and wet_reflections)<<11) | (int(ray_bounce)<<12) | (int(ray_fog)<<13)
        output |= (int(native_transparency)<<8) | (native_texture_size<<9) | (native_distance<<11)
    if mask&512:
        if reflection_probe and (mask&(256|4096)):
            mask |= 16384
        if second_bounce and (mask&4096):
            mask |= 32768
        if water_reflections and (mask&256) and (native_level or (mask&(16384|2048))):
            mask |= 1<<30
        mask |= clampi(light_history,0,95)<<23
    if mask&4:
        mask |= aim_edge_blur<<16
    mask |= atmosphere
    if mask==0 or OS.get_cmdline_args().has("--gre-basic-r4") or OS.get_cmdline_user_args().has("--gre-basic-r4"):
        return PackedInt32Array([0,0,0,0])
    return PackedInt32Array([mask,quality | (focus_style<<2),cm,output])

func _update_post(prime:bool=false):
    if is_simulation_only():return
    if not last_step.get("render_ready",false):return
    var now:=Time.get_ticks_msec()
    if not prime and now<_post_poll and not _post_check:return
    _post_poll=now+(16 if _subject else 75)
    var key:=_post_key()
    if not runtime:return
    var changed:=key!=_post_sent
    if not changed and not _post_check and not _post_waiting:return
    var fields:PackedInt32Array=runtime.horizon_options(key if changed else PackedInt32Array())
    if fields.size()!=33:
        _post_waiting=0
        _post_check=false
        horizon_failed.emit("R4 rejected the render profile")
        return
    if changed:
        _post_sent=key
        _post_waiting=fields[0]
        _post_start=0 if prime else now
    if prime:return
    _post_check=false
    if _post_start==0:_post_start=now
    if _post_waiting and fields[1]!=_post_waiting and now-_post_start>6000:
        _post_waiting=0
        horizon_failed.emit("Horizon render acknowledgement timed out")
        return
    native_skins.emit(fields[29],fields[30],fields[31],fields[32])
    native_frame.emit(fields[22],fields[23],fields[24],fields[25],fields[26],fields[27],fields[28])
    var requested := fields[0]
    var applied := fields[1]
    var mask := fields[2]
    var size := Vector2i(fields[4],fields[5])
    var status := fields[6]
    if not changed and _post_waiting and status<0:
        _post_waiting = 0
        horizon_failed.emit("R4 post pass failed (%d)"%status)
    if _post_waiting and applied==_post_waiting:
        _post_waiting = 0
        horizon_applied.emit(applied,mask,size)
    var active := fields[12]
    var transport := fields[20]
    water_reflections_active.emit(bool(transport&4))
    light_transport.emit(bool(transport&1),bool(transport&2),fields[19]!=0,fields[21]!=0)
    light_passes.emit(fields[17],fields[18])
    lighting_report.emit(active,fields[13],fields[14],fields[15],fields[16])
    lighting_path.emit(bool(active&128),bool(active&256),bool(active&512),bool(active&1024),bool(active&2048),bool(active&4096),bool(active&8192))
    lens_state.emit(fields[9]!=0,fields[10]*.001,fields[11]*.001)
    var sky := fields[8]
    atmosphere_state.emit(bool(sky&1),bool(sky&2),bool(sky&4))
    horizon_state.emit(requested,applied,mask,fields[3],size,status,fields[7])

func configure_ground_cover(metres:int) -> bool:
    if metres<0 or metres>56:return false
    ground_cover_distance=metres
    return true

func ground_cover_draws() -> int:
    return last_step.get("cover_draws",0)

func ground_cover_instances() -> int:
    return last_step.get("cover_instances",0)
