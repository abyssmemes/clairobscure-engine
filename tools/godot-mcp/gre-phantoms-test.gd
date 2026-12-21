extends Node

var game:=GammaR4World.new()
var scene:=GammaWorld3D.new()
var target:=GammaR4Object.new()

func _ready():
    run.call_deferred()

func run():
    game.filesystem=OS.get_cmdline_user_args()[0]
    game.take_input=false
    game.motion_policy=1
    game.scene_body_limit=0
    var observer:=Node3D.new()
    observer.name="Observer"
    observer.position=Vector3(256.24,20.01,-550.824)
    scene.add_child(observer)
    scene.observer_path=NodePath("Observer")
    scene.add_child(game)
    add_child(scene)
    var ok:=await exercise()
    print("PHANTOMS ",ok," standalone ",not OS.has_feature("editor"))
    game.shutdown()
    scene.queue_free()
    await get_tree().process_frame
    get_tree().quit(0 if ok else 3)

func backend(id:int) -> String:
    var result:=game.invoke_lua("local b,d=gre_character_backend(%d,true) return d and 'direct' or b"%id)
    return str(result.get("text",""))

func exercise() -> bool:
    var until:=Time.get_ticks_msec()+65000
    while Time.get_ticks_msec()<until and not game.get_motion(0):await get_tree().physics_frame
    if not game.get_motion(0):return false
    var mark:=GammaR4Spawn.new()
    mark.auto_spawn=false
    mark.section="psy_dog_normal"
    mark.position=Vector3(253.8,20.01,-550.824)
    game.add_child(mark)
    target.name="Target"
    target.initial_psy_phantoms=0
    if not target.follow_spawn(mark):return false
    game.add_child(target)
    mark.spawn()
    for tick in 240:
        await get_tree().physics_frame
        if target.online:break
    var dog:=mark.spawned_id
    var limit:=target.psy_phantom_limit()
    print("PHANTOM OWNER ",dog," limit ",limit," count ",target.psy_phantom_count()," ",backend(dog))
    if not target.online or limit<2 or target.psy_phantom_target()!=0 or target.psy_phantom_count()!=0:return false
    if target.set_psy_phantoms(limit+1) or target.set_psy_phantoms(-2) or game.set_psy_phantoms(0,1):return false
    var graph:=Node.new()
    graph.set_script(load("res://phantoms-test.torch"))
    game.add_child(graph)
    graph.queue_free()
    for tick in 360:
        await get_tree().physics_frame
        if target.psy_phantom_count()==2:break
    var a:=target.psy_phantom_id(0)
    var b:=target.psy_phantom_id(1)
    print("PHANTOM GRAPH ",target.psy_phantom_count()," ",a," ",backend(a)," ",b," ",backend(b))
    if a<=0 or b<=0 or a==b or target.psy_phantom_id(2)!=-1 or target.psy_phantom_target()!=2:return false
    if game.set_psy_phantoms(a,1) or backend(a)!="navigation" or backend(b)!="navigation":return false
    if not game.configure_motion(2,12,12.0,4,7):return false
    for tick in 120:
        await get_tree().physics_frame
        if game.get_motion(a) and game.get_motion(b):break
    print("PHANTOM JOLT ",a," ",backend(a)," ",b," ",backend(b))
    for id in [a,b]:
        var entity:=game.read_entity(id)
        if not entity or not entity.is_monster() or entity.has_shell() or not entity.alive():return false
        if not game.get_motion(id) is CharacterBody3D or backend(id)!="direct":return false
    if not game.configure_motion(1,1,12.0,4,7):return false
    for tick in 12:await get_tree().physics_frame
    print("PHANTOM RETIRE ",backend(a)," ",backend(b))
    if backend(a)!="navigation" or backend(b)!="navigation":return false
    if not target.set_psy_phantoms(1):return false
    for tick in 180:
        await get_tree().physics_frame
        if target.psy_phantom_count()==1 and not game.read_entity(b):break
    if target.psy_phantom_id(0)!=a or game.read_entity(b) or game.get_motion(b):return false
    if not game.configure_motion(3,12,12.0,4,7):return false
    for tick in 120:
        await get_tree().physics_frame
        if game.get_motion(a) and game.get_motion(dog):break
    print("PHANTOM READOPT ",backend(a)," ",backend(dog))
    if backend(a)!="direct" or backend(dog)!="direct":return false
    var result:=game.invoke_lua("local npc=level.object_by_id(%d) if npc and npc:alive() then npc:kill(npc) return 'sent' end"%dog)
    if result.get("text")!="sent":return false
    for tick in 150:
        await get_tree().physics_frame
        if not game.read_entity(a) and not game.get_motion(a) and game.read_entity(dog) and game.read_entity(dog).has_native_rig():break
    var corpse:=game.read_entity(dog)
    print("PHANTOM DEATH ",game.read_entity(a)," ",game.get_motion(a)," owner rig ",corpse and corpse.has_native_rig())
    if game.read_entity(a) or game.get_motion(a) or not corpse or not corpse.has_native_rig():return false
    if target.set_psy_phantoms(1) or target.psy_phantom_target()!=-2:return false
    return await check_dismissal()

func check_dismissal() -> bool:
    var mark:=GammaR4Spawn.new()
    mark.auto_spawn=false
    mark.section="psy_dog_normal"
    mark.position=Vector3(258.9,20.01,-550.824)
    game.add_child(mark)
    var owner:=GammaR4Object.new()
    owner.initial_psy_phantoms=2
    if not owner.follow_spawn(mark):return false
    game.add_child(owner)
    mark.spawn()
    for tick in 360:
        await get_tree().physics_frame
        if owner.online and owner.psy_phantom_count()==2:break
    var a:=owner.psy_phantom_id(0)
    var b:=owner.psy_phantom_id(1)
    print("PHANTOM INITIAL ",mark.spawned_id," ",owner.psy_phantom_target()," ",a," ",b)
    if owner.psy_phantom_target()!=2 or a<=0 or b<=0 or a==b:return false
    for tick in 120:
        await get_tree().physics_frame
        if game.get_motion(a) and game.get_motion(b):break
    if not game.get_motion(a) or not game.get_motion(b) or not owner.set_psy_phantoms(0):return false
    for tick in 180:
        await get_tree().physics_frame
        if not game.read_entity(a) and not game.read_entity(b) and not game.get_motion(a) and not game.get_motion(b):break
    if game.read_entity(a) or game.read_entity(b) or game.get_motion(a) or game.get_motion(b):return false
    if owner.psy_phantom_count()!=0 or owner.psy_phantom_target()!=0:return false
    if not owner.set_psy_phantoms(-1):return false
    for tick in 15:await get_tree().physics_frame
    print("PHANTOM DISMISSED ",a," ",b," AI target ",owner.psy_phantom_target())
    return owner.online and owner.psy_phantom_target()==-1
