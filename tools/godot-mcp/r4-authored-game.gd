extends Node3D

var configured:=false

func _enter_tree():
    var scene:GammaR4World=$GammaWorld/Game
    # Exercise both ownership paths in the same CFORM.
    var wall:=StaticBody3D.new()
    wall.collision_layer=32
    wall.position=Vector3(259.24,27,-550.82)
    var collider:=CollisionShape3D.new()
    collider.shape=BoxShape3D.new()
    wall.add_child(collider)
    scene.add_child(wall)
    scene.shared_static_root=wall
    var part:GammaR4Visual3D=$GammaWorld/Game/Surface
    part.ready.connect(func():
        var rules:=part.get_node("GammaSurfaceRules")
        var pose:=part.transform
        pose.origin.y+=0.05
        configured=rules.place_surface(pose,true) and part.transform==pose and not rules.place_surface(Transform3D(Basis.IDENTITY.scaled(Vector3(2,1,1)),Vector3.ZERO),false) and part.visible
    ,CONNECT_ONE_SHOT)

func capture() -> Image:
    for i in 16:await RenderingServer.frame_post_draw
    return get_viewport().get_texture().get_image()

func center(image:Image) -> Color:
    return image.get_pixel(image.get_width()>>1,image.get_height()>>1)

func _ready():
    var game:GammaR4World=$GammaWorld/Game
    var geometry:GammaR4Geometry3D=game.get_node("Geometry")
    var prop:MeshInstance3D=geometry.source.get_node("Prop")
    geometry.failed.connect(func(reason):push_error(reason);get_tree().quit(2))
    for i in 900:
        if geometry.is_active():break
        await get_tree().process_frame
    if not geometry.is_active() or prop.layers!=0 or game.active_level_name()!="zaton" or game.sun_source!=game.get_node("Sun"):
        get_tree().quit(3)
        return
    if not configured or game.get_node("Surface/GammaSurfaceRules").place_surface(Transform3D.IDENTITY,false):
        push_error("Surface graph did not respect world startup boundary")
        get_tree().quit(8)
        return
    var report:Dictionary=game.runtime.visual_edit_report()
    print("AUTHOR visual report ",report)
    if report.get("applied")!=1 or report.get("rejected")!=0 or game.runtime.set_visual_edits([]):
        get_tree().quit(7)
        return
    var initial:=center(await capture())
    var world:GammaWorld3D=$GammaWorld
    var origin:=game.to_global(Vector3(256.24,30,-550.82))
    var result:Dictionary=game.invoke_lua("local hit,dist=gre_trace(256.24,30,550.82,0,-5,0,true,false) return hit and dist or -1")
    var cdb:=float(result.get("text","-1"))
    await get_tree().physics_frame
    var hit:Dictionary=world.ray_query(origin,origin-Vector3.UP*5,8)
    var jolt:=origin.distance_to(hit.position) if not hit.is_empty() else -1.0
    print("AUTHOR static mesh X-Ray ",cdb," Jolt ",jolt," ",hit.get("key"))
    if absf(cdb-2.5)>0.002 or absf(jolt-cdb)>0.002 or hit.get("key")!=&"Game/cform":
        get_tree().quit(9)
        return
    var second:=origin+Vector3.RIGHT*3
    var body:Dictionary=world.ray_query(second,second-Vector3.UP*5,32)
    var duplicate:Dictionary=world.ray_query(second,second-Vector3.UP*5,8)
    if body.is_empty() or not duplicate.is_empty() or game.register_static_mesh(prop,"zaton"):
        push_error("StaticBody3D collision ownership mismatch")
        get_tree().quit(10)
        return
    prop.position.y+=5
    var lit:=await capture()
    var direct:Color=game.runtime.snapshot(false).sun
    var sun:=game.sun_source
    var rules:=game.get_node("GammaSunRules")
    var night:=DirectionalLight3D.new()
    game.add_child(night)
    night.hide()
    if not rules.select_sun(night) or game.sun_source!=night:
        get_tree().quit(5)
        return
    var dark:=await capture()
    var shadow:Color=game.runtime.snapshot(false).sun
    if not rules.select_sun(sun) or game.sun_source!=sun:
        get_tree().quit(6)
        return
    var restored:=await capture()
    var change:=0.0
    var noise:=0.0
    for y in range(0,lit.get_height(),8):
        for x in range(0,lit.get_width(),8):
            change+=absf(lit.get_pixel(x,y).r-dark.get_pixel(x,y).r)
            noise+=absf(lit.get_pixel(x,y).r-restored.get_pixel(x,y).r)
    var metrics:=str("CDB ",cdb," Jolt ",jolt," visuals ",report," direct ",direct," hidden ",shadow," center ",initial," moved ",center(lit)," sun ",change," drift ",noise)
    print("AUTHOR ",metrics)
    var ok:=initial.r>initial.g*1.5 and initial.r>initial.b*1.5 and center(lit)!=initial and change>noise*1.25 and direct.r>1.0 and shadow.r<0.001
    game.shutdown()
    ok=ok and prop.layers==1 and not geometry.is_active()
    if OS.has_environment("GRE_AUTHOR_F5"):
        var file:=FileAccess.open(OS.get_environment("GRE_AUTHOR_F5"),FileAccess.WRITE)
        file.store_string(str("passed ",ok," ",metrics," layers ",prop.layers," active ",geometry.is_active()," ",RenderingServer.get_current_rendering_driver_name()))
        file.close()
    if ok:print("AUTHOR played")
    get_tree().quit(0 if ok else 4)
