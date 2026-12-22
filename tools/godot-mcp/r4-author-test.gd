@tool
extends EditorPlugin

func _enter_tree():
    check.call_deferred()

func check_sdk_level(editor:EditorPlugin,root:Node,directory:String) -> bool:
    if not editor.add_sdk_level(directory) or root.get_child_count()!=1:return false
    var history:=get_undo_redo()
    var undo:=history.get_history_undo_redo(history.get_object_history_id(root))
    if not undo.undo() or root.get_child_count() or not undo.redo():return false
    if not editor.add_sdk_level(directory) or root.get_child_count()!=1:return false
    var preview:RefCounted=editor.get("level_preview")
    var start:=Time.get_ticks_msec()
    while preview._instances.is_empty() and Time.get_ticks_msec()-start<30000:
        await get_tree().process_frame
    var count:=0
    for mat in preview._materials.values():
        if mat.albedo_texture:count+=1
    print("AUTHOR SDK batches ",preview._instances.size()," textures ",count," collision ",preview._collision_ready)
    if not preview._loose or not preview._collision_ready or count==0:return false
    if not preview._database.path("textures/../secret.dds").is_empty():return false
    if not preview._database.read_file(preview._database.prefix+"level.geom",64).is_empty():return false
    var draw:Button=editor.get("level_button")
    draw.button_pressed=false
    if not preview._instances.is_empty() or preview._database:return false
    EditorInterface.save_scene_as("res://main.tscn",false)
    var scene:=ResourceLoader.load("res://main.tscn","PackedScene",ResourceLoader.CACHE_MODE_IGNORE) as PackedScene
    var saved:=scene.instantiate()
    var valid:bool=saved.get_child_count()==1 and saved.get_child(0).get("level_directory")==directory and saved.get_child(0).get("level_collision")
    saved.free()
    if valid:print("AUTHOR SDK saved")
    if valid:return await check_f5()
    return false

func check():
    for i in 16:await get_tree().process_frame
    while EditorInterface.get_resource_filesystem().is_scanning():await get_tree().process_frame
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
    if OS.has_environment("GRE_SDK_LEVEL"):
        var editor:=action.pressed.get_connections()[0].callable.get_object() as EditorPlugin
        var ok:bool=await check_sdk_level(editor,root,OS.get_environment("GRE_SDK_LEVEL"))
        get_tree().quit(0 if ok else 21)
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
    game.set("preview_level",&"zaton")
    var plugin:=action.pressed.get_connections()[0].callable.get_object() as EditorPlugin
    var toggle:Button=plugin.get("level_button")
    var preview:RefCounted=plugin.get("level_preview")
    toggle.button_pressed=true
    var start_preview:=Time.get_ticks_msec()
    print("AUTHOR mounted ",toggle.button_pressed," camera ",EditorInterface.get_editor_viewport_3d(0).get_camera_3d())
    while toggle.button_pressed and preview._instances.is_empty() and Time.get_ticks_msec()-start_preview<45000:
        await get_tree().process_frame
    var surfaces:int=preview._instances.size()
    var textured:=0
    for mat in preview._materials.values():
        if mat.albedo_texture:textured+=1
    print("AUTHOR preview ",surfaces," textured ",textured," center ",preview._center)
    if surfaces>0:
        var view:=EditorInterface.get_editor_viewport_3d(0)
        var first:Vector3=preview._center
        # Frame the level spawn through the actual editor camera, then restore the project origin.
        game.position=view.get_camera_3d().global_position-Vector3(256,36,-550)
        start_preview=Time.get_ticks_msec()
        while Time.get_ticks_msec()-start_preview<18000:
            await get_tree().process_frame
            if preview._center!=first and not preview._worker.is_started() and preview._pending.is_empty():break
        var at:Vector3=preview._center
        print("AUTHOR moved preview ",preview._instances.size()," center ",at)
        if preview._instances.is_empty() or at.distance_to(Vector3(256,36,-550))>0.1 or preview._worker.is_started():
            get_tree().quit(8)
            return
        var selection:=EditorInterface.get_selection()
        selection.clear()
        selection.add_node(prop)
        var above:=Vector3(255.5,35.0,-548.65)
        prop.position=above
        await get_tree().process_frame
        var ground:Button=plugin.get("ground_button")
        ground.pressed.emit()
        var placed:=prop.position
        print("AUTHOR CFORM ",above," -> ",placed)
        if placed.y>=above.y or not is_equal_approx(placed.x,above.x) or not is_equal_approx(placed.z,above.z) or not undo.undo() or not prop.position.is_equal_approx(above) or not undo.redo() or not prop.position.is_equal_approx(placed) or not undo.undo():
            get_tree().quit(10)
            return
        selection.clear()
        prop.position=Vector3.ZERO
        if OS.has_environment("GRE_LEVEL_CAPTURE"):
            # A hidden editor does not swap frames. Request this viewport explicitly.
            var previous:=view.render_target_update_mode
            for i in 3:
                view.render_target_update_mode=SubViewport.UPDATE_ONCE
                RenderingServer.force_draw(false)
                await get_tree().process_frame
            view.render_target_update_mode=previous
            var frame:=view.get_texture().get_image()
            if not frame or frame.save_png(OS.get_environment("GRE_LEVEL_CAPTURE"))!=OK:
                get_tree().quit(9)
                return
        # The editor selects the actual visual, not a collision face or material group.
        var ray:=Vector3(0,-1,0)
        if not preview.select_visual(game.to_global(at),ray,history):
            push_error("Could not select level surface")
            get_tree().quit(11)
            return
        var drawn:=game.get_node("Surface") as GammaR4Visual3D
        if not drawn or not undo.undo() or game.has_node("Surface") or not undo.redo() or drawn.owner!=root:
            get_tree().quit(12)
            return
        start_preview=Time.get_ticks_msec()
        while not preview._split.has(drawn.visual_id) and Time.get_ticks_msec()-start_preview<20000:
            await get_tree().process_frame
        if not preview._split.has(drawn.visual_id) or not preview.select_visual(game.to_global(at),ray,history) or game.has_node("Surface2"):
            get_tree().quit(13)
            return
        drawn.position.y-=0.15
        print("AUTHOR visual ",drawn.visual_id," pivot ",drawn.source_pivot," pose ",drawn.position)
        # Sample a different Zaton material, check Undo/Redo and wait for the new GPU batch.
        var source_texture:Material=preview._current[preview._instances.find(preview._split[drawn.visual_id].rid)].surface_get_material(0)
        for j in 64:
            var angle:=j*TAU/64.0
            var dir:=Vector3(cos(angle),-0.32,sin(angle))
            if preview.select_visual(game.to_global(at),dir,history,drawn) and drawn.material_stamp:break
        var changed:=drawn.material_stamp
        if changed==0 or not undo.undo() or drawn.material_stamp or not undo.redo() or drawn.material_stamp!=changed:
            push_error("Could not sample and restore surface material")
            get_tree().quit(15)
            return
        start_preview=Time.get_ticks_msec()
        while Time.get_ticks_msec()-start_preview<18000:
            await get_tree().process_frame
            if not preview._worker.is_started() and preview._pending.is_empty() and preview._separate[drawn.visual_id][1]==changed:break
        if not preview._split.has(drawn.visual_id):
            get_tree().quit(16)
            return
        var replacement:Material=preview._current[preview._instances.find(preview._split[drawn.visual_id].rid)].surface_get_material(0)
        print("AUTHOR texture ",source_texture.resource_name," -> ",replacement.resource_name)
        if source_texture==replacement or replacement.resource_name==source_texture.resource_name:
            get_tree().quit(17)
            return
        var stale:Dictionary={drawn.visual_id:[drawn.source_stamp^2,changed,true]}
        for row in preview._reader.visual_window(at,112.0,stale):
            if row.visual!=-1:
                get_tree().quit(14)
                return
        game.position=Vector3.ZERO
    toggle.button_pressed=false
    if surfaces<1 or textured<1 or not preview._instances.is_empty() or preview._worker.is_started():
        get_tree().quit(7)
        return
    game.get_node("Geometry").set("target_level",&"zaton")
    var platform:=MeshInstance3D.new()
    platform.name="Platform"
    platform.mesh=BoxMesh.new()
    platform.position=Vector3(256.24,27.0,-550.82)
    game.get_node("Objects").add_child(platform)
    platform.owner=root
    game.set("static_layer",8)
    game.set("shared_level","zaton")
    var collision:Array[MeshInstance3D]=[platform]
    var empty:Array[MeshInstance3D]=[]
    history.create_action("Static mesh collision",UndoRedo.MERGE_DISABLE,game)
    history.add_do_property(game,"shared_meshes",collision)
    history.add_undo_property(game,"shared_meshes",empty)
    history.commit_action()
    if not undo.undo() or not game.get("shared_meshes").is_empty() or not undo.redo():
        get_tree().quit(19)
        return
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
    if not factory.create(game.get_node("Surface"),"Gamma Surface","res://surface.torch",history):
        get_tree().quit(18)
        return
    EditorInterface.save_scene_as("res://main.tscn",false)
    var packed:=ResourceLoader.load("res://main.tscn","",ResourceLoader.CACHE_MODE_IGNORE) as PackedScene
    var restored:=packed.instantiate()
    var instance:=restored.get_node("GammaWorld/Game")
    var geometry:=instance.get_node("Geometry")
    var ok:bool=restored.get_child_count()==1 and instance.get("sun_source")==instance.get_node("Sun") and geometry.get("game_world")==instance and geometry.get("source")==instance.get_node("Objects")
    ok=ok and instance.get_node("Objects/Prop").position==prop.position and instance.get_node("Sun").light_color.is_equal_approx(sun.light_color)
    ok=ok and instance.get("shared_meshes")==[instance.get_node("Objects/Platform")]
    var saved:=instance.get_node("Surface") as GammaR4Visual3D
    ok=ok and saved and saved.edit()==game.get_node("Surface").edit() and saved.source_stamp>0
    restored.free()
    if ok:print("AUTHOR saved")
    else:push_error(FileAccess.get_file_as_string("res://main.tscn"))
    if ok:ok=await check_f5()
    get_tree().quit(0 if ok else 4)

func check_f5() -> bool:
    var ok:=true
    if OS.has_environment("GRE_AUTHOR_F5"):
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
    return ok
