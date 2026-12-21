extends Node

var game: GammaR4World
var center := Vector3(256.24,20.01,-550.824)
var entries:Array[int]=[]

func _ready():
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
        await get_tree().physics_frame
        if marker.spawned_id>0 and game.get_motion(marker.spawned_id):break
    var id:=marker.spawned_id
    var capsule:=game.get_motion(id) as CharacterBody3D
    if not capsule or backend(id)!="direct":return false
    return await preload("res://step-test.gd").check_death(game,id)

func exercise() -> bool:
    var until:=Time.get_ticks_msec()+60000
    if game.motion_policy==0:
        while Time.get_ticks_msec()<until:
            await get_tree().physics_frame
            var collision:=game.get_static_collision()
            if game.last_step.get("ready",false) and collision and collision.gamma_collision_ready(game.to_global(center)):break
        if not game.is_player_motion_pending() or not game.adopt_character(0,4,8):return false
        var status:=game.invoke_lua("local b,d=gre_character_backend(0,true) return d and b or 'unexpected'")
        if status.get("text","")!="jolt" or not game.release_motion(0) or not game.is_player_motion_pending():return false
        print("MANUAL PLAYER DIRECT ",game.persistent_id(0))
        if not game.configure_motion(1,3,5.0,4,8):return false
    while Time.get_ticks_msec()<until and not game.get_motion(0):
        await get_tree().physics_frame
    if not game.get_motion(0) or game.current.is_empty():return false
    if OS.get_cmdline_user_args().has("mutants"):
        var sections:=OS.get_cmdline_user_args()[-1].split(",")
        return await preload("res://step-test.gd").check_mutants(game,center,sections)
    if OS.get_cmdline_user_args().has("death"):return await death_test()
    # New walkers must stay on the level graph while only the player has physics.
    var a:=spawn_at(center+Vector3(1.8,0,0))
    if not await wait_navigation(a):return false
    if not game.configure_static_collision(2,8):return false
    for i in 4:await get_tree().physics_frame
    if game.get_motion(0) or not game.is_player_motion_pending():return false
    var b:=spawn_at(center+Vector3(-.84,0,2.42))
    if not await wait_navigation(b) or backend(a.spawned_id)!="navigation":return false
    print("NPC WITHOUT CFORM ",a.spawned_id," ",b.spawned_id)
    if not game.configure_motion(2,2,4.0,4,8) or not game.configure_static_collision(0,8):return false
    var direct:=-1
    var other:=-1
    for i in 240:
        await get_tree().physics_frame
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
        await get_tree().physics_frame
        if game.get_motion(direct) and game.get_motion(other):break
    print("NPC READOPT ",backend(direct)," ",backend(other))
    if backend(direct)!="direct" or backend(other)!="direct" or not game.get_motion(0):return false
    if not await check_recovery(direct,true):return false
    if not await suspend_walkers(direct,other):return false
    return await preload("res://step-test.gd").check_dormant_death(game,other,true)

func wait_navigation(marker:GammaR4Spawn) -> bool:
    for i in 180:
        await get_tree().physics_frame
        var kind:=backend(marker.spawned_id)
        if kind=="navigation":return not game.get_motion(marker.spawned_id)
        if kind!="" and kind!="nil":return false
    return false

func check_recovery(id:int,active:bool) -> bool:
    var key:=game.persistent_id(id)
    if key<=0 or backend(id)!=("direct" if active else "navigation"):return false
    # A wound destroys xrGame's movement controller. Heal within the same
    # step so an outgoing capsule can still hold the previous ownership token.
    var result:=game.invoke_lua("""local id=%d
local npc=level.object_by_id(id)
if not npc or not npc:alive() or npc:wounded() then return 'invalid' end
npc:wounded(true)
if not npc:wounded() or gre_character_backend(id) then return 'still-owned' end
npc:wounded(false)
if npc:wounded() then return 'still-wounded' end
return gre_character_backend(id) or 'missing'"""%id)
    print("NPC RECOVERY ",id," active ",active," after heal ",result.get("text",""))
    if result.get("text","")!="navigation":return false
    for i in 90:
        await get_tree().physics_frame
        var owner:=backend(id)
        if game.persistent_id(id)!=key or owner not in ["navigation","direct"]:return false
        if active and owner=="direct" and game.get_motion(id):return true
        if not active:
            if owner!="navigation" or game.get_motion(id):return false
            if i>=3:return true
    return false

func suspend_walkers(a:int,b:int) -> bool:
    var keys:=[game.persistent_id(a),game.persistent_id(b)]
    if keys[0]<=0 or keys[1]<=0 or keys[0]==keys[1]:return false
    # Drop the automatic window before returning both bodies. Reopening the
    # same window must not silently replace a direct character with an ODE one.
    game.direct_npc_spawn=false
    if not game.configure_motion(1,3,6.0,4,8):return false
    for i in 6:await get_tree().physics_frame
    if not game.get_motion(0) or game.get_motion(a) or game.get_motion(b):return false
    if backend(a)!="navigation" or backend(b)!="navigation":return false
    if not game.configure_motion(0,3,6.0,4,8):return false
    if not await check_recovery(b,false):return false
    var last_tick:int=game.last_step.tick
    var held:=0
    var until:=Time.get_ticks_msec()+10000
    while held<132 and Time.get_ticks_msec()<until:
        await get_tree().physics_frame
        if game.last_step.tick==last_tick:continue
        last_tick=game.last_step.tick
        if backend(a)!="navigation" or backend(b)!="navigation" or not game.is_player_motion_pending():return false
        if game.get_motion(a) or game.get_motion(b):return false
        held+=1
    if held<132 or not game.navigation_step(a,Vector3(.06,0,0)):return false
    game.direct_npc_spawn=true
    if not game.configure_motion(2,3,10.0,4,8):return false
    for i in 180:
        await get_tree().physics_frame
        if not game.get_motion(0) or not game.get_motion(a) or not game.get_motion(b):continue
        print("NPC RESUME ",held," ",backend(a)," ",backend(b)," keys ",keys)
        return backend(a)=="direct" and backend(b)=="direct" and keys==[game.persistent_id(a),game.persistent_id(b)]
    return false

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
    game.motion_policy=1 if OS.get_cmdline_user_args().has("mutants") or OS.get_cmdline_user_args().has("death") else 0
    game.motion_entered.connect(func(id:int,_body:Node3D):entries.append(id))
    world.add_child(game)
    add_child(world)
    var ok:=await exercise()
    game.shutdown()
    world.queue_free()
    await get_tree().process_frame
    var label:="NPC DEATH " if OS.get_cmdline_user_args().has("death") else "NPC BUDGET "
    print("MUTANTS " if OS.get_cmdline_user_args().has("mutants") else label,ok," standalone ",not OS.has_feature("editor"))
    get_tree().quit(0 if ok else 3)
