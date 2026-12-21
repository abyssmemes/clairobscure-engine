@tool
extends EditorPlugin

func _enter_tree():
    check.call_deferred()

func check():
    for i in 16:await get_tree().process_frame
    EditorInterface.open_scene_from_path("res://main.tscn")
    for i in 10:await get_tree().process_frame
    var root:=EditorInterface.get_edited_scene_root()
    var action:Button
    for button in EditorInterface.get_base_control().find_children("*","Button",true,false):
        if button.text=="Игровой мир R4":
            action=button
            break
    if not action or not root:
        push_error("Missing editor action or root")
        get_tree().quit(1)
        return
    action.pressed.emit()
    var history:=get_undo_redo()
    var undo:=history.get_history_undo_redo(history.get_object_history_id(root))
    if not undo.undo() or root.get_child_count()!=0 or not undo.redo():
        push_error("R4 undo/redo failed")
        get_tree().quit(2)
        return
    action.pressed.emit()
    var game:=root.get_node("GammaWorld/Game")
    var sun:=game.get_node("Sun") as DirectionalLight3D
    var prop:=MeshInstance3D.new()
    prop.name="Prop"
    prop.mesh=BoxMesh.new()
    var surface:=StandardMaterial3D.new()
    surface.albedo_color=Color(1.0,0.01,0.01)
    prop.material_override=surface
    game.get_node("Objects").add_child(prop)
    prop.owner=root
    game.set("take_input",false)
    game.set("capture_mouse",false)
    game.set("post_mode",1)
    game.get_node("Geometry").set("target_level",&"zaton")
    history.create_action("Light and object",UndoRedo.MERGE_DISABLE,root)
    history.add_do_property(prop,"position",Vector3(255.50,21.47,-548.65))
    history.add_do_property(sun,"light_color",Color(1,.4,.25))
    history.add_do_property(sun,"light_energy",2.0)
    history.add_undo_property(prop,"position",prop.position)
    history.add_undo_property(sun,"light_color",sun.light_color)
    history.add_undo_property(sun,"light_energy",sun.light_energy)
    history.commit_action()
    if not undo.undo() or not prop.position.is_zero_approx() or sun.light_color!=Color.WHITE or not undo.redo():
        get_tree().quit(3)
        return
    var factory:=preload("res://addons/gamma_core/blueprint_factory.gd")
    if not factory.create(game,"Gamma Sun","res://sun.torch",history):
        get_tree().quit(5)
        return
    EditorInterface.save_scene_as("res://main.tscn",false)
    var packed:=ResourceLoader.load("res://main.tscn","",ResourceLoader.CACHE_MODE_IGNORE) as PackedScene
    var restored:=packed.instantiate()
    var instance:=restored.get_node("GammaWorld/Game")
    var geometry:=instance.get_node("Geometry")
    var ok:bool=restored.get_child_count()==1 and instance.get("sun_source")==instance.get_node("Sun") and geometry.get("game_world")==instance and geometry.get("source")==instance.get_node("Objects")
    ok=ok and instance.get_node("Objects/Prop").position==prop.position and instance.get_node("Sun").light_color.is_equal_approx(sun.light_color)
    restored.free()
    if ok:print("AUTHOR saved")
    else:push_error(FileAccess.get_file_as_string("res://main.tscn"))
    if ok and OS.has_environment("GRE_AUTHOR_F5"):
        EditorInterface.play_main_scene()
        var start:=Time.get_ticks_msec()
        while Time.get_ticks_msec()-start<60000:
            await get_tree().process_frame
            if Time.get_ticks_msec()-start>1000 and not EditorInterface.is_playing_scene():break
        if EditorInterface.is_playing_scene():EditorInterface.stop_playing_scene()
        ok=FileAccess.file_exists(OS.get_environment("GRE_AUTHOR_F5"))
        if ok:
            var result:=FileAccess.get_file_as_string(OS.get_environment("GRE_AUTHOR_F5"))
            print("AUTHOR F5 ",result)
            ok=result.begins_with("passed true ") and result.ends_with("d3d12")
    get_tree().quit(0 if ok else 4)
