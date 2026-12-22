@tool
extends EditorPlugin

const Model = preload("res://addons/gamma_core/environment.gd")
const Component = preload("res://addons/gamma_core/environment_node.gd")
var player_export := preload("res://addons/gamma_core/player_export.gd").new()
var inspector := preload("res://addons/gamma_core/inspector.gd").new()
var gizmo := preload("res://addons/gamma_core/patrol_gizmo.gd").new()
var add := Button.new()
var r4_button := Button.new()
var level_button := Button.new()
var ground_button := Button.new()
var pick_button := Button.new()
var sample_button := Button.new()
var reset_material := Button.new()
var level_preview:=preload("res://addons/gamma_core/level_preview.gd").new()
var baker := preload("res://addons/gamma_core/terrain_baker.gd").new()
var shading: RefCounted
var sdk := false
var interval := 0.0
var caption := ""
var launcher := ""
const OPEN_SDK := "Добавить уровень X-Ray SDK…"
const NEW_PROJECT := "Новый проект Gamma Ray…"
const OPEN_PROJECT := "Открыть проект Gamma Ray…"

func _enter_tree():
    add_export_plugin(player_export)
    if ClassDB.class_has_method(&"GammaXRayLevel",&"open_visuals"):
        add_tool_menu_item(OPEN_SDK,choose_sdk_level)
    sdk = not ProjectSettings.get_setting("gamma_ray/editor/custom_viewport",false)
    if not ProjectSettings.has_setting(Model.PROJECT):
        ProjectSettings.set_setting(Model.PROJECT,"")
    ProjectSettings.set_initial_value(Model.PROJECT,"")
    ProjectSettings.add_property_info({"name":Model.PROJECT,"type":TYPE_STRING,"hint":PROPERTY_HINT_FILE,"hint_string":"*.tres"})
    if not ProjectSettings.get_setting("gamma_ray/editor/custom_viewport",false):
        shading = preload("res://addons/gamma_core/viewport.gd").new()
        shading.setup()
        add_control_to_container(CONTAINER_SPATIAL_EDITOR_MENU,shading.menu)
        add_control_to_container(CONTAINER_SPATIAL_EDITOR_MENU,shading.camera_menu)
    inspector.history = get_undo_redo()
    inspector.bake_requested.connect(select_terrain)
    inspector.export_requested.connect(export_patrol)
    add_node_3d_gizmo_plugin(gizmo)
    add_inspector_plugin(inspector)
    add.text = "Окружение"
    add.flat = true
    add.icon = EditorInterface.get_editor_theme().get_icon("WorldEnvironment","EditorIcons")
    add.pressed.connect(add_environment)
    add_control_to_container(CONTAINER_SPATIAL_EDITOR_MENU,add)
    r4_button.text="Игровой мир R4"
    r4_button.flat=true
    r4_button.pressed.connect(add_r4_world)
    r4_button.visible=ClassDB.class_exists(&"GammaR4Runtime") and ClassDB.class_exists(&"GammaWorld3D")
    add_control_to_container(CONTAINER_SPATIAL_EDITOR_MENU,r4_button)
    level_button.text="Локация R4"
    level_button.flat=true
    level_button.toggle_mode=true
    level_button.toggled.connect(show_r4_level)
    level_button.visible=ClassDB.class_has_method(&"GammaXRayLevel",&"open_visuals")
    add_control_to_container(CONTAINER_SPATIAL_EDITOR_MENU,level_button)
    pick_button.text="Выбрать поверхность"
    pick_button.toggle_mode=true
    pick_button.flat=true
    pick_button.hide()
    add_control_to_container(CONTAINER_SPATIAL_EDITOR_MENU,pick_button)
    sample_button.text="Взять материал"
    sample_button.toggle_mode=true
    sample_button.flat=true
    sample_button.hide()
    sample_button.toggled.connect(func(on:bool):
        if on:pick_button.button_pressed=false)
    pick_button.toggled.connect(func(on:bool):
        if on:sample_button.button_pressed=false)
    add_control_to_container(CONTAINER_SPATIAL_EDITOR_MENU,sample_button)
    reset_material.text="Исходный материал"
    reset_material.flat=true
    reset_material.hide()
    reset_material.pressed.connect(func():
        var target:=_selected_surface()
        if target:level_preview.apply_material(target,0,get_undo_redo()))
    add_control_to_container(CONTAINER_SPATIAL_EDITOR_MENU,reset_material)
    set_input_event_forwarding_always_enabled()
    ground_button.text="На поверхность"
    ground_button.flat=true
    ground_button.hide()
    ground_button.pressed.connect(place_on_ground)
    add_control_to_container(CONTAINER_SPATIAL_EDITOR_MENU,ground_button)
    if sdk and DisplayServer.get_name()!="headless":
        DisplayServer.set_native_icon(ProjectSettings.globalize_path("res://branding/gamma-ray.ico"))
    if DisplayServer.get_name()!="headless":
        var exe := OS.get_executable_path().get_base_dir().path_join("../Gamma Ray Editor.exe").simplify_path()
        if FileAccess.file_exists(exe):
            launcher = exe
            add_tool_menu_item(NEW_PROJECT,choose_project.bind(true))
            add_tool_menu_item(OPEN_PROJECT,choose_project.bind(false))
    set_process(true)

func _exit_tree():
    if ClassDB.class_has_method(&"GammaXRayLevel",&"open_visuals"):
        remove_tool_menu_item(OPEN_SDK)
    remove_export_plugin(player_export)
    set_process(false)
    if not launcher.is_empty():
        remove_tool_menu_item(NEW_PROJECT)
        remove_tool_menu_item(OPEN_PROJECT)
    baker.close()
    if shading:
        shading.stop()
        remove_control_from_container(CONTAINER_SPATIAL_EDITOR_MENU,shading.menu)
        remove_control_from_container(CONTAINER_SPATIAL_EDITOR_MENU,shading.camera_menu)
        shading.camera_menu.queue_free()
        shading.menu.queue_free()
    remove_control_from_container(CONTAINER_SPATIAL_EDITOR_MENU,add)
    add.queue_free()
    remove_control_from_container(CONTAINER_SPATIAL_EDITOR_MENU,r4_button)
    r4_button.queue_free()
    level_preview.close()
    remove_control_from_container(CONTAINER_SPATIAL_EDITOR_MENU,level_button)
    level_button.queue_free()
    remove_control_from_container(CONTAINER_SPATIAL_EDITOR_MENU,ground_button)
    ground_button.queue_free()
    remove_control_from_container(CONTAINER_SPATIAL_EDITOR_MENU,pick_button)
    pick_button.queue_free()
    for button in [sample_button,reset_material]:
        remove_control_from_container(CONTAINER_SPATIAL_EDITOR_MENU,button)
        button.queue_free()
    remove_node_3d_gizmo_plugin(gizmo)
    remove_inspector_plugin(inspector)

func _process(delta: float):
    if shading and DisplayServer.get_name()!="headless":
        shading.tick(EditorInterface.get_edited_scene_root(),shading.menu.get_parent().is_visible_in_tree())
    if level_button.button_pressed:
        var view:=EditorInterface.get_editor_viewport_3d(0)
        if not level_preview.tick(EditorInterface.get_edited_scene_root(),view.get_camera_3d() if view else null):
            level_button.button_pressed=false
    if baker.worker.is_started() and not baker.worker.is_alive():
        finish_bake()
    interval -= delta
    if interval>0:
        return
    interval = 0.3
    var root := EditorInterface.get_edited_scene_root()
    add.disabled = not root is Node3D
    r4_button.disabled=add.disabled
    level_button.disabled=add.disabled
    pick_button.visible=level_button.button_pressed and level_preview._opened and not level_preview._loose
    var surface:=_selected_surface() if pick_button.visible else null
    sample_button.visible=surface!=null
    if not surface:sample_button.button_pressed=false
    reset_material.visible=surface!=null and surface.material_stamp!=0
    ground_button.visible=level_button.button_pressed and level_preview._collision_ready
    if sdk and DisplayServer.get_name()!="headless":
        var name_text := "Gamma Ray Editor"
        if root:
            name_text += "   /   "+(root.name if root.scene_file_path.is_empty() else root.scene_file_path.get_file())
            if EditorInterface.get_unsaved_scenes().has(root.scene_file_path):
                name_text += " *"
        if caption!=name_text:
            DisplayServer.window_set_title(name_text)
            caption = name_text

func choose_project(create: bool):
    var dialog := EditorFileDialog.new()
    dialog.access = EditorFileDialog.ACCESS_FILESYSTEM
    dialog.file_mode = EditorFileDialog.FILE_MODE_OPEN_DIR if create else EditorFileDialog.FILE_MODE_OPEN_FILE
    dialog.title = "Выберите пустую папку проекта" if create else "Открыть проект Gamma Ray"
    if not create:
        dialog.add_filter("project.godot","Gamma Ray Engine")
    add_child(dialog)
    dialog.current_dir = launcher.get_base_dir().path_join("Projects")
    var choose := func(path: String):
        OS.create_process(launcher,PackedStringArray(["--new" if create else "--project",path]))
        dialog.queue_free()
    dialog.dir_selected.connect(choose)
    dialog.file_selected.connect(choose)
    dialog.canceled.connect(dialog.queue_free)
    dialog.popup_file_dialog()

func export_patrol():
    var root := EditorInterface.get_edited_scene_root() as Node3D
    if not root:
        return
    var frame := root.get_node_or_null("Survey") as Node3D
    var result := preload("res://addons/gamma_core/patrol_blueprint.gd").compile(root,frame if frame else root)
    if not result.ok:
        baker.log_message(result.error)
        return
    var dialog := EditorFileDialog.new()
    dialog.file_mode = EditorFileDialog.FILE_MODE_SAVE_FILE
    dialog.access = EditorFileDialog.ACCESS_FILESYSTEM
    dialog.add_filter("*.grbp","Gamma Ray Engine")
    dialog.current_file = "patrol.grbp"
    dialog.title = "Сохранить правила патруля"
    add_child(dialog)
    dialog.file_selected.connect(func(path: String):
        var tmp := path+"."+str(OS.get_process_id())+".tmp"
        var file := FileAccess.open(tmp,FileAccess.WRITE)
        if file:
            file.store_string(result.code)
            file.flush()
            var error := file.get_error()
            file.close()
            if error!=OK or DirAccess.rename_absolute(tmp,path)!=OK:
                DirAccess.remove_absolute(tmp)
                baker.log_message("Failed to publish GRBP1")
        else:
            baker.log_message("Failed to open GRBP1")
        dialog.queue_free())
    dialog.canceled.connect(dialog.queue_free)
    dialog.popup_file_dialog()

func select_terrain(world: Node3D):
    if baker.worker.is_started():
        return
    if not world.terrain_source or not world.terrain_source.is_class("Terrain3D"):
        baker.log_message("Assign a Terrain3D node to Terrain Source")
        return
    var dialog := EditorFileDialog.new()
    dialog.file_mode = EditorFileDialog.FILE_MODE_SAVE_FILE
    dialog.access = EditorFileDialog.ACCESS_FILESYSTEM
    dialog.add_filter("*.grh","Gamma Ray Engine")
    dialog.current_file = "terrain.grh"
    dialog.title = "Сохранить рельеф"
    add_child(dialog)
    dialog.file_selected.connect(func(path: String):
        if is_instance_valid(world) and world.is_inside_tree():
            var error := baker.begin(world,world.terrain_source,path)
            if error!=OK:
                baker.log_message(error_string(error))
        dialog.queue_free())
    dialog.canceled.connect(dialog.queue_free)
    dialog.popup_file_dialog()

func finish_bake():
    var result = baker.worker.wait_to_finish()
    baker.log_message(JSON.stringify(result))
    var world := baker.target
    baker.target = null
    if not result is Dictionary or result.has("error") or not is_instance_valid(world) or not world.is_inside_tree():
        return
    if world.terrain!=baker.path or world.generated_geometry!=result.instances.path:
        var history := get_undo_redo()
        history.create_action("Gamma Ray · рельеф",UndoRedo.MERGE_DISABLE,world)
        history.add_do_property(world,"terrain",baker.path)
        history.add_undo_property(world,"terrain",world.terrain)
        history.add_do_property(world,"generated_geometry",result.instances.path)
        history.add_undo_property(world,"generated_geometry",world.generated_geometry)
        history.commit_action()

func add_environment():
    var root := EditorInterface.get_edited_scene_root()
    if not root is Node3D:
        return
    var node := Model.component(root)
    if not node:
        node = Component.new()
        node.name = "GammaEnvironment"
        var history := get_undo_redo()
        history.create_action("Добавить окружение Gamma Ray",UndoRedo.MERGE_DISABLE,root)
        history.add_do_method(root,"add_child",node,true)
        history.add_do_property(node,"owner",root)
        history.add_do_reference(node)
        history.add_undo_method(root,"remove_child",node)
        history.commit_action()
    var selection := EditorInterface.get_selection()
    selection.clear()
    selection.add_node(node)
    EditorInterface.inspect_object(node)

func _world_in(branch:Node,script:Script) -> Node:
    if branch.get_script()==script:return branch
    for child in branch.get_children():
        var found:=_world_in(child,script)
        if found:return found
    return null

func _add_owned(history:EditorUndoRedoManager,root:Node,parent:Node,node:Node):
    history.add_do_method(parent,"add_child",node,true)
    history.add_do_property(node,"owner",root)
    history.add_do_reference(node)

func add_r4_world():
    var root:=EditorInterface.get_edited_scene_root()
    if not root is Node3D or not ClassDB.class_exists(&"GammaR4Runtime"):return
    var script:=load("res://addons/gamma_core/r4_world.gd") as Script
    var world:=_world_in(root,script)
    if not world:
        var parent:Node=root
        var history:=get_undo_redo()
        var light:=DirectionalLight3D.new()
        light.name="Sun"
        var objects:=Node3D.new()
        objects.name="Objects"
        var geometry:=Node3D.new()
        geometry.name="Geometry"
        geometry.set_script(load("res://addons/gamma_core/r4_geometry.gd"))
        world=Node3D.new()
        world.name="Game"
        world.set_script(script)
        history.create_action("Добавить игровой мир R4",UndoRedo.MERGE_DISABLE,root)
        if not root.is_class("GammaWorld3D"):
            parent=ClassDB.instantiate(&"GammaWorld3D")
            parent.name="GammaWorld"
            _add_owned(history,root,root,parent)
        _add_owned(history,root,parent,world)
        _add_owned(history,root,world,objects)
        _add_owned(history,root,world,light)
        _add_owned(history,root,world,geometry)
        if Model.initialize():
            var dawn:=Model.defaults(0)
            light.rotation_degrees=Vector3(-dawn.Elevation,dawn.Azimuth,0)
            history.add_do_property(world,"weather",Model.make_profile(dawn))
            history.add_do_property(world,"scene_sun_direction",true)
        history.add_do_property(world,"sun_source",light)
        history.add_do_property(geometry,"source",objects)
        history.add_do_property(geometry,"game_world",world)
        # Detach the whole subtree. On redo its children must still have their owners restored.
        history.add_undo_method(world,"remove_child",geometry)
        history.add_undo_method(world,"remove_child",light)
        history.add_undo_method(world,"remove_child",objects)
        history.add_undo_method(parent,"remove_child",world)
        if parent!=root:history.add_undo_method(root,"remove_child",parent)
        history.commit_action()
    var selection:=EditorInterface.get_selection()
    selection.clear()
    selection.add_node(world)
    EditorInterface.inspect_object(world)

func choose_sdk_level():
    if not EditorInterface.get_edited_scene_root() is Node3D:return
    var dialog:=EditorFileDialog.new()
    dialog.access=EditorFileDialog.ACCESS_FILESYSTEM
    dialog.file_mode=EditorFileDialog.FILE_MODE_OPEN_FILE
    dialog.title=OPEN_SDK.trim_suffix("…")
    dialog.add_filter("level.geom","X-Ray SDK")
    dialog.file_selected.connect(func(path:String):
        add_sdk_level(path.get_base_dir())
        dialog.queue_free())
    dialog.canceled.connect(dialog.queue_free)
    add_child(dialog)
    dialog.popup_centered_ratio(0.65)

func add_sdk_level(directory:String) -> bool:
    var root:=EditorInterface.get_edited_scene_root()
    if not root is Node3D:return false
    directory=directory.replace("\\","/").simplify_path().trim_suffix("/")
    if not directory.get_file().is_valid_ascii_identifier():return false
    for file in ["level","level.geom","level.cform"]:
        if not FileAccess.file_exists(directory.path_join(file)):return false
    # Standalone R4 geometry owns its pass. Do not start a second pass over an xrGame world.
    var script:=load("res://addons/gamma_core/r4_geometry.gd") as Script
    if _world_in(root,load("res://addons/gamma_core/r4_world.gd")):return false
    var geometry:=_world_in(root,script)
    if geometry:
        if geometry.get("level_directory")!=directory:return false
    else:
        var data:=directory.get_base_dir().get_base_dir()
        var textures:=data.path_join("textures")
        var inputs:=data.get_base_dir().path_join("source/gamedata/textures")
        if DirAccess.dir_exists_absolute(inputs):textures=inputs
        geometry=Node3D.new()
        geometry.name=directory.get_file()
        geometry.set_script(script)
        geometry.set("level_directory",directory)
        geometry.set("texture_directory",textures)
        geometry.set("level_collision",true)
        var history:=get_undo_redo()
        history.create_action("Добавить уровень X-Ray SDK",UndoRedo.MERGE_DISABLE,root)
        _add_owned(history,root,root,geometry)
        history.add_undo_method(root,"remove_child",geometry)
        history.commit_action()
    EditorInterface.get_selection().clear()
    EditorInterface.get_selection().add_node(geometry)
    EditorInterface.inspect_object(geometry)
    level_button.button_pressed=false
    level_button.button_pressed=true
    return level_button.button_pressed

func show_r4_level(enabled:bool):
    if not enabled:
        pick_button.button_pressed=false
        sample_button.button_pressed=false
        level_preview.close()
        return
    var root:=EditorInterface.get_edited_scene_root()
    var world:=_world_in(root,load("res://addons/gamma_core/r4_world.gd")) if root else null
    if root and not world:world=_world_in(root,load("res://addons/gamma_core/r4_geometry.gd"))
    if not world or not level_preview.open(world):
        level_button.button_pressed=false
        push_warning("R4 preview requires a mounted game world or a compiled SDK level")

func place_on_ground():
    level_preview.snap_to_ground(EditorInterface.get_selection().get_top_selected_nodes(),get_undo_redo())

func _selected_surface() -> GammaR4Visual3D:
    var nodes:=EditorInterface.get_selection().get_selected_nodes()
    if nodes.size()==1 and nodes[0] is GammaR4Visual3D and nodes[0].level_name==level_preview._level:
        return nodes[0]
    return null

func _forward_3d_gui_input(camera:Camera3D,event:InputEvent) -> int:
    if not level_button.button_pressed or not (pick_button.button_pressed or sample_button.button_pressed):return AFTER_GUI_INPUT_PASS
    if event is InputEventKey and event.keycode==KEY_ESCAPE:
        pick_button.button_pressed=false
        sample_button.button_pressed=false
        return AFTER_GUI_INPUT_STOP
    if event is InputEventMouseButton and event.pressed and event.button_index==MOUSE_BUTTON_LEFT and not event.alt_pressed:
        var target:=_selected_surface() if sample_button.button_pressed else null
        if sample_button.button_pressed and not target:return AFTER_GUI_INPUT_STOP
        if level_preview.select_visual(camera.project_ray_origin(event.position),camera.project_ray_normal(event.position),get_undo_redo(),target):
            pick_button.button_pressed=false
            sample_button.button_pressed=false
        return AFTER_GUI_INPUT_STOP
    return AFTER_GUI_INPUT_PASS
