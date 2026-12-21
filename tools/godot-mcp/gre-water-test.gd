extends Node

var game:=GammaR4World.new()
var scene:=GammaWorld3D.new()
var observer:=Node3D.new()
var player:=GammaR4Object.new()
var changes:=[]

func _ready():
    run.call_deferred()

func run():
    game.filesystem=OS.get_cmdline_user_args()[0]
    game.take_input=false
    game.motion_policy=1
    game.scene_body_limit=0
    scene.position=Vector3(50,5,-20)
    observer.name="Observer"
    observer.position=Vector3(256.24,20.01,-550.824)
    scene.add_child(observer)
    scene.observer_path=NodePath("Observer")
    player.name="Player"
    player.object_id=0
    game.add_child(player)
    game.water_state_changed.connect(func(id):changes.append(id))
    scene.add_child(game)
    add_child(scene)
    var ok:=await exercise()
    print("WATER ",ok," standalone ",not OS.has_feature("editor"))
    game.shutdown()
    scene.queue_free()
    await get_tree().process_frame
    get_tree().quit(0 if ok else 3)

func exercise() -> bool:
    var until:=Time.get_ticks_msec()+65000
    while Time.get_ticks_msec()<until and not game.get_motion(0):await get_tree().physics_frame
    if not game.get_motion(0):return false
    if not game.configure_motion(0,1,6.0,4,7):return false
    var actor:=game.adopt_character(0)
    if not actor or game.water_material()!=-1:return false
    var start:=game.to_global(Vector3(-141,-7.22,-398))
    var sample:=game.water_column(start)
    print("COLUMN ",sample)
    if not sample.has("bed") or sample.surface.y-sample.bed.y<.12:return false
    var target:Vector3=sample.surface+Vector3.UP*.55
    observer.global_position=target
    for i in 240:
        await get_tree().physics_frame
        if game.get_static_collision().gamma_collision_ready(target):break
    if not game.get_static_collision().gamma_collision_ready(target):return false
    var local:=game.to_local(target)
    var result:=game.invoke_lua("db.actor:set_actor_position(vector():set(%f,%f,%f)) return true"%[local.x,local.y,-local.z])
    await get_tree().physics_frame
    print("ENTRY ",actor.global_position," target ",target," ",result)
    if actor.global_position.distance_to(target)>.1:return false
    for i in 55:
        await get_tree().physics_frame
        if i%30==0:print("DEPTH ",player.immersion_depth()," pos ",actor.global_position," ground ",actor.is_on_floor()," events ",changes)
    if player.water_state()!=1 or changes!=[1] or not actor.is_on_floor():return false
    if player.water_material()!=sample.material or player.immersion_depth()<.12:return false
    if not await buoyancy(sample):return false
    # Flood the existing bank with an authored Jolt volume. The box must
    # never act as a floor, and releasing it must expose the level water.
    var area:=GammaWater3D.new()
    var bounds:=CollisionShape3D.new()
    var box:=BoxShape3D.new()
    box.size=Vector3(8,4,8)
    bounds.shape=box
    area.add_child(bounds)
    area.material_index=23
    scene.add_child(area)
    area.global_position=sample.surface-Vector3.UP*.4-Vector3.RIGHT*4.8
    area.rotation.y=.2
    for i in 58:
        if not player.drive_character(Vector3.LEFT*2.6):return false
        await get_tree().physics_frame
    for i in 100:await get_tree().physics_frame
    if actor.global_position.x>target.x-1.0:return false
    var col:=game.water_column(actor.global_position)
    var error:=actor.global_position.distance_to(game.alife_record(0).position)
    print("FLOAT ",actor.global_position," depth ",player.immersion_depth()," ",col," A-Life error ",error," events ",changes)
    if not col.has("base") or player.water_material()!=23 or error>.02:return false
    if player.water_state()!=2 or actor.is_on_floor() or changes!=[1,2]:return false
    if absf(player.immersion_depth()-1.37)>.04 or absf(actor.velocity.y)>.05:return false
    if game.invoke_lua("return gre_swimming() and 'yes' or 'no'").get("text")!="yes":return false
    var before:=actor.global_position
    var key:=InputEventKey.new()
    key.physical_keycode=KEY_W
    key.pressed=true
    game.take_input=true
    game._focused=true
    game.capture_mouse=false
    game._input(key)
    for i in 30:await get_tree().physics_frame
    game.set_player_input(false,false)
    var travel:=actor.global_position.distance_to(before)
    print("XR SWIM ",travel," velocity ",actor.velocity)
    if travel<.15 or travel>1.2:return false
    var expected:=player.immersion_depth()
    var graph:=Node.new()
    graph.set_script(load("res://swim-test.torch"))
    game.add_child(graph)
    graph.queue_free()
    print("SWIM GRAPH ",expected," -> ",game.swim_speed)
    if absf(game.swim_speed-expected)>.001 or game.set_swim_speed(NAN):return false
    game.swim_speed=NAN
    for i in 45:
        if not player.drive_character(Vector3.RIGHT*4.0):return false
        await get_tree().physics_frame
    print("LIMIT ",actor.velocity)
    if absf(actor.velocity.x-expected)>.02 or player.water_state()!=2:return false
    for i in 150:
        if not player.drive_character(Vector3.RIGHT*2.0):return false
        await get_tree().physics_frame
        if player.water_state()==1 and actor.is_on_floor():break
    area.queue_free()
    for i in 6:await get_tree().physics_frame
    print("RETURN ",actor.global_position," events ",changes," floor ",actor.is_on_floor())
    if not actor.is_on_floor() or player.water_state()!=1 or player.water_material()!=sample.material:return false
    if changes.count(2)!=1 or changes.count(1)!=2:return false
    if game.invoke_lua("return gre_swimming() and 'yes' or 'no'").get("text")!="no":return false
    for i in 205:
        if not player.drive_character(Vector3.RIGHT*3.0):return false
        await get_tree().physics_frame
        if player.water_state()==0 and actor.is_on_floor():break
    print("SHORE ",actor.global_position," floor ",actor.is_on_floor()," events ",changes)
    return player.water_state()==0 and actor.is_on_floor() and player.water_material()==-1 and changes.back()==0

func buoyancy(sample:Dictionary) -> bool:
    var id:=-1
    var part:Dictionary
    var volume:=0.0
    var density:=0.0
    for key in game.objects:
        var info:=game.inspect_body(key)
        if not info.get("native_prop",false):continue
        if info.shapes.size()!=1:continue
        part=info.shapes[0]
        if part.shape!="cylinder" or part.size.y<.12 or part.size.length()>2:continue
        volume=PI*.25*part.size.x*part.size.y*part.size.z
        density=info.mass/volume
        if density<3 or density>1000:continue
        id=key
        break
    if id<0:
        print("NO WATER PROP ",game.objects.size())
        return false
    var body:=game.adopt_body(id,128,0)
    if not body or game.configure_buoyancy(NAN,.7,.25) or not game.configure_buoyancy(1,.7,.25):return false
    body.global_transform=Transform3D(Basis.IDENTITY,sample.surface)*part.transform.affine_inverse()
    body.linear_velocity=Vector3.ZERO
    body.angular_velocity=Vector3.ZERO
    body.sleeping=false
    for i in 5:await get_tree().physics_frame
    var wet:=game.body_immersion(id)
    print("PROP ",id," volume ",volume," density ",density," wet ",wet," v ",body.linear_velocity)
    if wet.get("material",-1)!=sample.material or body.linear_velocity.y>=0:return false
    if wet.fraction<.45 or wet.fraction>.95 or absf(wet.volume_m3/volume-wet.fraction)>.01:return false
    var graph:=Node.new()
    graph.set_script(load("res://buoyancy-test.torch"))
    game.add_child(graph)
    graph.queue_free()
    if game.fluid_density!=3000 or not is_equal_approx(game.fluid_linear_drag,.7) or game.fluid_angular_drag!=.25:return false
    body.linear_velocity=Vector3.ZERO
    body.sleeping=true
    for i in 6:await get_tree().physics_frame
    print("FLOAT PROP ",game.body_immersion(id)," v ",body.linear_velocity)
    if body.sleeping or body.linear_velocity.y<=0:return false
    var pool:=GammaWater3D.new()
    var bounds:=CollisionShape3D.new()
    var box:=BoxShape3D.new()
    box.size=Vector3(6,5,6)
    bounds.shape=box
    pool.add_child(bounds)
    pool.material_index=17
    scene.add_child(pool)
    pool.global_position=sample.surface+Vector3(-5,4,0)
    body.global_transform=Transform3D(Basis.IDENTITY,pool.global_position)*part.transform.affine_inverse()
    body.linear_velocity=Vector3.ZERO
    body.angular_velocity=Vector3.ZERO
    for i in 10:await get_tree().physics_frame
    wet=game.body_immersion(id)
    print("POOL ",wet," v ",body.linear_velocity)
    if wet.get("material",-1)!=17 or wet.fraction<.99 or body.linear_velocity.y<=0:return false
    pool.enabled=false
    body.sleeping=true
    for i in 5:await get_tree().physics_frame
    pool.queue_free()
    if not game.body_immersion(id).is_empty() or body.sleeping or body.linear_velocity.y>=0:return false
    if not game.release_body(id) or not game.body_immersion(id).is_empty():return false
    return game.configure_buoyancy(1000,.7,.25)
