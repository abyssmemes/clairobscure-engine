extends Node

var game:=GammaR4World.new()
var scene:=GammaWorld3D.new()
var target:=GammaR4Object.new()
var saves:=GammaR4Save.new()
var failures:=[]
var saved:=[]
var loaded:=[]
var released_ai:=GammaR4Object.new()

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
    var progress:=GammaProgress.new()
    progress.campaign="gre_phantoms"
    saves.progress=progress
    game.add_child(progress)
    game.add_child(saves)
    saves.operation_failed.connect(func(_slot,reason):failures.append(reason))
    saves.world_saved.connect(func(slot):saved.append(slot))
    saves.world_loaded.connect(func(slot):loaded.append(slot))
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
    if not await check_dismissal():return false
    if not await check_poltergeist("m_poltergeist_normal_tele",true):return false
    if not await check_poltergeist("m_poltergeist_normal_flame",false):return false
    return await check_restore(mark.spawned_identity)

func check_dismissal() -> bool:
    var mark:=GammaR4Spawn.new()
    mark.auto_spawn=false
    mark.section="psy_dog_normal"
    mark.position=Vector3(258.9,20.01,-550.824)
    game.add_child(mark)
    var owner:=released_ai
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

func check_poltergeist(section:String,solid_death:bool) -> bool:
    if not game.configure_motion(3,12,12.0,4,7):return false
    var mark:=GammaR4Spawn.new()
    mark.auto_spawn=false
    mark.section=section
    mark.position=Vector3(253.8,20.01,-550.824)
    game.add_child(mark)
    var ghost:=GammaR4Object.new()
    ghost.name="Ghost"
    ghost.initial_poltergeist_form=0
    if not ghost.follow_spawn(mark):return false
    game.add_child(ghost)
    mark.spawn()
    for tick in 240:
        await get_tree().physics_frame
        if ghost.online:break
    var id:=mark.spawned_id
    print("POLTERGEIST SPAWN ",section," ",id," form ",ghost.poltergeist_form()," backend ",backend(id))
    if not ghost.online or ghost.poltergeist_form()!=0 or game.get_motion(id) or backend(id)!="":return false
    if game.manifest_poltergeist(0,true) or ghost.set_psy_phantoms(1):return false
    var graph:=Node.new()
    graph.set_script(load("res://poltergeist-test.torch"))
    game.add_child(graph)
    graph.queue_free()
    for pass_index in 2:
        if pass_index and not ghost.manifest_poltergeist(true):return false
        for tick in 120:
            await get_tree().physics_frame
            if game.get_motion(id):break
        print("POLTERGEIST SOLID ",pass_index," ",ghost.poltergeist_form()," ",backend(id))
        if not game.get_motion(id) is CharacterBody3D or ghost.poltergeist_form()!=1 or backend(id)!="direct":return false
        if not ghost.manifest_poltergeist(true) or not ghost.manifest_poltergeist(false):return false
        for tick in 12:await get_tree().physics_frame
        var entity:=game.read_entity(id)
        print("POLTERGEIST FLIGHT ",pass_index," ",ghost.poltergeist_form()," ",backend(id))
        if not entity or entity.has_shell() or not entity.alive() or ghost.poltergeist_form()!=0:return false
        if game.get_motion(id) or backend(id)!="":return false
    if not game.configure_motion(1,1,12.0,4,7) or not ghost.manifest_poltergeist(true):return false
    for tick in 12:await get_tree().physics_frame
    print("POLTERGEIST NAVIGATION ",backend(id))
    if backend(id)!="navigation" or game.get_motion(id):return false
    if solid_death:
        if not game.configure_motion(3,12,12.0,4,7):return false
        for tick in 120:
            await get_tree().physics_frame
            if game.get_motion(id):break
        if backend(id)!="direct":return false
    elif not ghost.manifest_poltergeist(false):return false
    var result:=game.invoke_lua("local npc=level.object_by_id(%d) if npc and npc:alive() then npc:kill(npc) return 'sent' end"%id)
    if result.get("text")!="sent":return false
    for tick in 90:
        await get_tree().physics_frame
        var dead:=game.read_entity(id)
        if dead and dead.has_shell():
            print("POLTERGEIST LEGACY SHELL ",section," ",tick)
            return false
        if not dead and not game.get_motion(id):break
    var corpse:=game.read_entity(id)
    print("POLTERGEIST DEATH ",section," removed ",not corpse," rig ",corpse and corpse.has_native_rig())
    if game.get_motion(id) or ghost.poltergeist_form()!=-1 or ghost.manifest_poltergeist(true):return false
    ghost.queue_free()
    mark.queue_free()
    await get_tree().process_frame
    return not corpse or (not corpse.alive() and corpse.has_native_rig())

func check_restore(key:int) -> bool:
    if not key or not game.configure_motion(3,12,12.0,4,7):return false
    for tick in 12:await get_tree().physics_frame
    var before:=game.read_entity(game.resolve_id(key))
    if not before or not before.has_native_rig():return false
    var hound:=await spawn_live("Hound","psy_dog_normal",Vector3(254.5,20.01,-549.824))
    var ghost:=await spawn_live("Spirit","m_poltergeist_normal_tele",Vector3(254.8,20.01,-551.824))
    if not hound or not ghost:return false
    if not hound.set_psy_phantoms(2) or not ghost.manifest_poltergeist(true):return false
    for tick in 360:
        await get_tree().physics_frame
        if hound.psy_phantom_count()==2 and ghost.poltergeist_form()==1:break
    if hound.psy_phantom_count()!=2 or ghost.poltergeist_form()!=1:return false
    var hound_key:=hound.marker.spawned_identity
    var ghost_key:=ghost.marker.spawned_identity
    var members:=keys(hound)
    print("PHANTOM GROUP SAVING ",hound_key," members ",members," ghost ",ghost_key)
    if not saves.save_world(63):return false
    while saves.is_busy():await get_tree().process_frame
    print("PHANTOM SAVE ",saved," ",failures)
    if saved!=[63] or not failures.is_empty():return false
    if not ghost.manifest_poltergeist(false) or not hound.set_psy_phantoms(0):return false
    for tick in 180:
        await get_tree().physics_frame
        if not hound.psy_phantom_count() and ghost.poltergeist_form()==0:break
    if hound.psy_phantom_count()!=0 or ghost.poltergeist_form()!=0:return false
    if not saves.load_world(63):return false
    while saves.is_busy():await get_tree().process_frame
    for tick in 120:
        await get_tree().physics_frame
        if hound.online and ghost.online and released_ai.online and hound.psy_phantom_count()==2:break
    var restored:=keys(hound)
    print("PHANTOM GROUP RESTORED ",hound.marker.spawned_identity," members ",restored," target ",hound.psy_phantom_target()," AI ",released_ai.psy_phantom_target()," form ",ghost.poltergeist_form())
    if hound.marker.spawned_identity!=hound_key or ghost.marker.spawned_identity!=ghost_key:return false
    if hound.psy_phantom_target()!=2 or ghost.poltergeist_form()!=1 or released_ai.psy_phantom_target()!=-1:return false
    if members.size()!=2 or members[0]<=0 or members[0]==members[1] or restored!=members:return false
    if not hound.set_psy_phantoms(0):return false
    for tick in 180:
        await get_tree().physics_frame
        if hound.psy_phantom_count()==0 and game.resolve_id(members[0])<0 and game.resolve_id(members[1])<0:break
    if hound.psy_phantom_count()!=0 or game.resolve_id(members[0])>=0 or game.resolve_id(members[1])>=0:return false
    if not await roundtrip(ghost,ghost_key):return false
    if not await roundtrip(hound,hound_key):return false
    var id:=game.resolve_id(key)
    var after:=game.read_entity(id)
    var rig:=game.get_motion(id)
    var nodes:=rig.get_children(true) if rig else []
    var bodies:=nodes.filter(func(n):return n is RigidBody3D)
    var joints:=nodes.filter(func(n):return n is Joint3D)
    print("PHANTOM RELOAD ",loaded," ",failures," id ",id," rig ",after and after.has_native_rig()," bodies ",bodies.size()," joints ",joints.size()," legacy shell ",after and after.has_shell())
    if not rig or rig is CharacterBody3D or bodies.size()!=18 or joints.size()!=17:return false
    return failures.is_empty() and loaded==[63] and after and not after.alive() and after.has_native_rig() and not after.has_shell()

func keys(owner:GammaR4Object) -> Array:
    var result:=[]
    for index in owner.psy_phantom_count():
        result.append(game.persistent_id(owner.psy_phantom_id(index)))
    result.sort()
    return result

func spawn_live(label:String,section:String,at:Vector3) -> GammaR4Object:
    var mark:=GammaR4Spawn.new()
    mark.name=label+"Spawn"
    mark.auto_spawn=false
    mark.section=section
    mark.position=at
    game.add_child(mark)
    var obj:=GammaR4Object.new()
    obj.name=label
    if section=="psy_dog_normal":obj.initial_psy_phantoms=0
    else:obj.initial_poltergeist_form=0
    if not obj.follow_spawn(mark):return null
    game.add_child(obj)
    mark.spawn()
    for tick in 180:
        await get_tree().physics_frame
        if obj.online:return obj
    return null

func roundtrip(obj:GammaR4Object,key:int) -> bool:
    var actions:=GammaR4Gameplay.new()
    game.add_child(actions)
    var form:=obj.poltergeist_form()
    var previous:=game.resolve_id(key)
    if form<0 and not obj.set_psy_phantoms(1):return false
    if not actions.set_simulation_policy(previous,false,true):return false
    for tick in 300:
        await get_tree().physics_frame
        if not obj.online and not game.read_entity(previous) and not game.get_motion(previous):break
    var slot:=game.resolve_id(key)
    print("MONSTER OFFLINE ",previous," -> ",slot," online ",obj.online)
    if slot<=0 or obj.online or game.read_entity(previous) or game.get_motion(previous):return false
    if not actions.set_simulation_policy(slot,true,false):return false
    for tick in 360:
        await get_tree().physics_frame
        if obj.online and (obj.poltergeist_form()==1 if form>=0 else obj.psy_phantom_count()==1):break
    print("MONSTER ONLINE ",game.resolve_id(key)," form ",obj.poltergeist_form()," target ",obj.psy_phantom_target()," count ",obj.psy_phantom_count())
    actions.queue_free()
    if not obj.online or obj.tracked_id()!=game.resolve_id(key):return false
    if form>=0:return obj.poltergeist_form()==1 and backend(obj.tracked_id()) in ["direct","navigation"]
    return obj.psy_phantom_target()==1 and obj.psy_phantom_count()==1
