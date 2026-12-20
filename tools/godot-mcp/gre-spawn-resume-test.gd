extends Node

var game:=GammaR4World.new()
var identity:=0
var entered:=[]
var left:=[]
var previous_tick:=-1
var deadline:=0

func _ready():
    run.call_deferred()

func run():
    deadline=Time.get_ticks_msec()+85000
    game.filesystem=OS.get_cmdline_user_args()[0]
    game.take_input=false
    game.static_collision=1
    game.motion_policy=1
    game.scene_body_limit=0
    game.motion_entered.connect(func(id,body):
        if id==0:entered.append(body.get_instance_id()))
    game.motion_left.connect(func(id):
        if id==0:left.append(id))
    add_child(game)
    # Reserve the player for Jolt but delay the first static window.
    game.static_collision=2
    var ok:=await exercise()
    print("SPAWN RESUME ",ok," standalone ",not OS.has_feature("editor")," entered ",entered," left ",left)
    game.shutdown()
    game.queue_free()
    await get_tree().process_frame
    get_tree().quit(0 if ok else 3)

func tick() -> bool:
    while game.runtime and Time.get_ticks_msec()<deadline:
        await get_tree().physics_frame
        if not game.last_step.get("ready",false) or game.last_step.tick==previous_tick:continue
        previous_tick=game.last_step.tick
        if identity==0:identity=game.persistent_id(0)
        if identity<=0 or identity!=game.persistent_id(0):return false
        return true
    return false

func backend() -> String:
    return str(game.invoke_lua("local b,d=gre_character_backend(0,true) return d and 'direct' or b").get("text",""))

func hold(count:int) -> Vector3:
    var start:=Vector3.INF
    for i in count:
        if not await tick():return Vector3.INF
        var info:=game.inspect_motion(0)
        if game.get_motion(0) or not game.is_player_motion_pending() or backend()!="pending":
            print("RESERVATION LOST ",previous_tick," ",backend()," ",info)
            return Vector3.INF
        if i==0:start=info.position
        if not start.is_equal_approx(info.position):return Vector3.INF
    print("RESERVED ",count," ticks at ",start," persistent ",identity)
    return start

func resume(start:Vector3) -> bool:
    if not start.is_finite() or not game.configure_static_collision(1,1):return false
    for i in 120:
        if not await tick():return false
        var body:=game.get_motion(0) as CharacterBody3D
        if not body:
            if backend()!="pending":return false
            continue
        if game.is_player_motion_pending() or backend()!="direct" or body.global_position.distance_to(start)>.03:return false
        for j in 120:
            if not await tick() or game.get_motion(0)!=body or backend()!="direct":return false
            if body.is_on_floor():return true
        return false
    return false

func exercise() -> bool:
    if not await resume(await hold(155)):return false
    var original:WeakRef=weakref(game.get_motion(0))
    if not game.configure_static_collision(2,1):return false
    var pos:=await hold(140)
    if original.get_ref() or not await resume(pos):return false
    if entered.size()!=2 or entered[0]==entered[1] or left!=[0]:return false
    if not game.configure_motion(0,1,10.0,4,7):return false
    if not (await hold(3)).is_finite():return false
    if not game.configure_motion(1,1,10.0,4,7):return false
    if not await resume(game.inspect_motion(0).position):return false
    return entered.size()==3 and entered[1]!=entered[2] and left==[0,0]
