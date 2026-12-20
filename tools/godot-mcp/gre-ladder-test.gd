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
    player.object_id=0
    game.add_child(player)
    game.ladder_changed.connect(func(id):changes.append(id))
    scene.add_child(game)
    add_child(scene)
    var ok:=await exercise()
    print("LADDER ",ok," standalone ",not OS.has_feature("editor"))
    game.shutdown()
    scene.queue_free()
    await get_tree().process_frame
    get_tree().quit(0 if ok else 3)

func exercise() -> bool:
    var until:=Time.get_ticks_msec()+65000
    while Time.get_ticks_msec()<until and not game.get_motion(0):await get_tree().physics_frame
    if not game.get_motion(0):return false
    var origin:=game.get_motion(0).global_position
    var candidates:=[]
    var first:=1
    while first<65535:
        var info:=game.next_ladder(first)
        if info.is_empty():break
        if info.id<first:return false
        first=info.id+1
        candidates.append(info)
    print("LADDERS ",candidates.size()," origin ",origin)
    for frame in candidates:
        if game.to_local(frame.bottom).distance_to(Vector3(101.7424,-1.3388,-183.431))<.1:
            return await climb(frame)
    return false

func climb(frame:Dictionary) -> bool:
    if not game.configure_motion(0,1,6.0,4,7):return false
    var actor:=game.adopt_character(0)
    print("SELECTED ",frame," actor ",actor)
    if not actor:return false
    var target:Vector3=frame.bottom+Vector3.UP*.65+frame.normal*.48
    game.collision_changed.connect(func(cell,count):print("CELL ",cell," faces ",count))
    game.collision_unavailable.connect(func():print("WINDOW OVERFLOW"))
    observer.global_position=target
    for i in 240:
        await get_tree().physics_frame
        if game.get_static_collision().gamma_collision_ready(target):break
    if not game.get_static_collision().gamma_collision_ready(target):
        print("CFORM UNAVAILABLE ",observer.global_position," actual ",scene.get_observer().global_position," cell ",game.get_static_collision()._live_cell)
        return false
    var local:=game.to_local(target)
    var result:=game.invoke_lua("db.actor:set_actor_position(vector():set(%f,%f,%f)) return true"%[local.x,local.y,-local.z])
    await get_tree().physics_frame
    print("LADDER START ",frame," target ",target," at ",actor.global_position," ",result)
    if actor.global_position.distance_to(target)>.1:return false
    if game.drive_ladder(0,1.0) or game.drive_ladder(frame.id,NAN):return false
    game.ladder_speed=0
    if game.drive_ladder(frame.id,1.0):return false
    game.ladder_speed=1.8
    # Leave 32 cm of clearance above the real standing capsule.
    var obstacle:=StaticBody3D.new()
    var box:=BoxShape3D.new()
    box.size=Vector3(1.0,.1,1.0)
    var shape:=CollisionShape3D.new()
    shape.shape=box
    obstacle.add_child(shape)
    scene.add_child(obstacle)
    obstacle.global_position=target+Vector3.UP*2.2
    for i in 20:
        if not player.drive_ladder(frame.id,1.0):return false
        await get_tree().physics_frame
    var limited:=actor.global_position.y-target.y
    print("CLEARANCE ",limited," ladder ",player.active_ladder()," events ",changes)
    if limited<.25 or limited>.35 or player.active_ladder()!=frame.id:return false
    obstacle.queue_free()
    await get_tree().process_frame
    for i in 42:
        if not game.drive_ladder(frame.id,1.0):return false
        await get_tree().physics_frame
        if i%10==0:print("UP ",game.active_ladder()," ",actor.global_position," ",actor.velocity)
    var high:=actor.global_position
    var error:=high.distance_to(game.alife_record(0).position)
    print("ASCENT ",high.y-target.y," pose error ",error," events ",changes)
    if game.active_ladder()!=frame.id or high.y-target.y<1.4 or error>.02 or changes!=[frame.id]:return false
    if game.invoke_lua("return gre_ladder_frame(-1)").get("text","")!=str(frame.id):return false
    for i in 12:await get_tree().physics_frame
    if actor.global_position.distance_to(high)>.05:return false
    game.ladder_speed=1.2
    game.ladder_speed=NAN
    for i in 20:
        if not game.drive_ladder(frame.id,-1.0):return false
        await get_tree().physics_frame
    print("DOWN ",actor.global_position," ",game.active_ladder())
    if absf(high.y-actor.global_position.y-.4)>.02 or game.active_ladder()!=frame.id:return false
    if not game.drive_ladder(frame.id,0,true):return false
    await get_tree().physics_frame
    print("RELEASE ",actor.velocity," id ",game.active_ladder())
    if game.active_ladder()!=0 or actor.velocity.dot(frame.normal)<1.0 or changes!=[frame.id,0]:return false
    var reset:=game.invoke_lua("db.actor:set_actor_position(vector():set(%f,%f,%f)) return true"%[local.x,local.y,-local.z])
    await get_tree().physics_frame
    if reset.get("text")!="true" or actor.global_position.distance_to(target)>.1:return false
    game.ladder_speed=1.8
    for i in 100:
        if not player.drive_ladder(frame.id,1.0):return false
        await get_tree().physics_frame
        if i>0 and not player.active_ladder():break
    print("EXIT ",actor.global_position," top ",frame.top," events ",changes)
    if changes!=[frame.id,0,frame.id,0] or actor.global_position.y<frame.top.y:return false
    for i in 40:
        if not player.drive_character(-frame.normal*1.7):return false
        await get_tree().physics_frame
    print("LANDING ",actor.global_position," floor ",actor.is_on_floor()," events ",changes)
    return actor.is_on_floor() and actor.global_position.y>frame.top.y-.25 and player.active_ladder()==0
