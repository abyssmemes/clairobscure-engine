extends SceneTree

var game: GammaR4World
var center := Vector3(256.24,20.01,-550.824)
var entries:Array[int]=[]

func _initialize():
    run.call_deferred()

func spawn_at(point:Vector3) -> GammaR4Spawn:
    var marker:=GammaR4Spawn.new()
    marker.auto_spawn=false
    marker.section="sim_default_stalker_1"
    marker.position=point
    game.add_child(marker)
    marker.spawn()
    return marker

func backend(id:int) -> String:
    if id<=0:return ""
    var result:=game.invoke_lua("local b,d=gre_character_backend(%d,true) return d and 'direct' or b"%id)
    return str(result.get("text",""))

func death_test() -> bool:
    if not game.configure_motion(3,12,6.0,4,8):return false
    var marker:=spawn_at(center+Vector3(1.8,0,0))
    for i in 180:
        await physics_frame
        if marker.spawned_id>0 and game.get_motion(marker.spawned_id):break
    var id:=marker.spawned_id
    var capsule:=game.get_motion(id) as CharacterBody3D
    if not capsule or backend(id)!="direct":return false
    return await preload("res://step-test.gd").check_death(game,id)

func exercise() -> bool:
    var until:=Time.get_ticks_msec()+60000
    while Time.get_ticks_msec()<until and not game.get_motion(0):
        await physics_frame
    if not game.get_motion(0) or game.current.is_empty():return false
    if OS.get_cmdline_user_args().has("mutants"):
        var sections:=OS.get_cmdline_user_args()[-1].split(",")
        return await preload("res://step-test.gd").check_mutants(game,center,sections)
    if OS.get_cmdline_user_args().has("death"):return await death_test()
    if not game.configure_motion(2,2,4.0,4,8):return false
    var a:=spawn_at(center+Vector3(1.8,0,0))
    var b:=spawn_at(center+Vector3(-.84,0,2.42))
    var direct:=-1
    var other:=-1
    for i in 240:
        await physics_frame
        if a.spawned_id<=0 or b.spawned_id<=0:continue
        if game.get_motion(a.spawned_id) and game.get_motion(b.spawned_id):return false
        var aa:=backend(a.spawned_id)
        var bb:=backend(b.spawned_id)
        if aa=="direct" and bb=="navigation":
            direct=a.spawned_id
            other=b.spawned_id
            break
        if bb=="direct" and aa=="navigation":
            direct=b.spawned_id
            other=a.spawned_id
            break
    print("NPC LIMIT ",a.spawned_id," ",backend(a.spawned_id)," ",b.spawned_id," ",backend(b.spawned_id))
    if direct<1 or not game.get_motion(0) or not entries.has(direct):return false
    if not await preload("res://step-test.gd").check_navigation(game,direct):return false
    if backend(other)!="navigation":return false
    if not game.configure_motion(2,3,5.0,4,8):return false
    for i in 180:
        await physics_frame
        if game.get_motion(direct) and game.get_motion(other):break
    print("NPC READOPT ",backend(direct)," ",backend(other))
    if backend(direct)!="direct" or backend(other)!="direct" or not game.get_motion(0):return false
    return await preload("res://step-test.gd").check_dormant_death(game,other)

func run():
    var world:=GammaWorld3D.new()
    world.position=Vector3(50,5,-20)
    var observer:=Node3D.new()
    observer.name="Observer"
    observer.position=center
    world.add_child(observer)
    world.observer_path=NodePath("Observer")
    game=GammaR4World.new()
    game.filesystem=OS.get_cmdline_user_args()[0]
    game.take_input=false
    game.static_layer=8
    game.motion_policy=1
    game.motion_entered.connect(func(id:int,_body:Node3D):entries.append(id))
    world.add_child(game)
    root.add_child(world)
    var ok:=await exercise()
    game.shutdown()
    world.queue_free()
    await process_frame
    var label:="NPC DEATH " if OS.get_cmdline_user_args().has("death") else "NPC BUDGET "
    print("MUTANTS " if OS.get_cmdline_user_args().has("mutants") else label,ok)
    quit(0 if ok else 3)
