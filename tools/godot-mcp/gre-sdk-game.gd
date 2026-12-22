extends Node3D

# Exercise the saved level node itself. No test-time reassignment of level paths.
func _ready():
    var level:=get_child(0) as GammaR4Geometry3D
    if not level or not level.level_collision or level.level_directory.is_empty():
        get_tree().quit(2)
        return
    var camera:=Camera3D.new()
    camera.far=1500
    add_child(camera)
    camera.current=true
    camera.look_at_from_position(Vector3(0,90,0),Vector3(0,0,-60))
    level.collision_target=camera
    for i in 600:
        await get_tree().physics_frame
        var body:=level.get_level_collision()
        if body and body.covers_point(camera.global_position) and level.is_active():break
    var surface:=level.get_level_collision()
    for i in 8:await RenderingServer.frame_post_draw
    var info:=level.frame_data()
    var ok:bool=surface and surface.covers_point(camera.global_position) and level.is_active() and info.get("level_meshes",0)>0 and info.get("level_textures",0)>0 and info.get("triangles",0)>0
    var metrics:=str("meshes ",info.get("level_meshes",0)," textures ",info.get("level_textures",0)," triangles ",info.get("triangles",0))
    level.stop()
    ok=ok and not level.is_active()
    if OS.has_environment("GRE_AUTHOR_F5"):
        var file:=FileAccess.open(OS.get_environment("GRE_AUTHOR_F5"),FileAccess.WRITE)
        file.store_string(str("passed ",ok," ",metrics," ",RenderingServer.get_current_rendering_driver_name()))
        file.close()
    if ok:print("AUTHOR played ",metrics)
    get_tree().quit(0 if ok else 3)
