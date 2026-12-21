extends Node

var game:=GammaR4World.new()
var scene:=GammaWorld3D.new()
var observer:=Node3D.new()
var target:=GammaR4Object.new()
var events:=[]
var saves:=GammaR4Save.new()
var failures:=[]
var loaded:=[]

func _ready():
    run.call_deferred()

func run():
    game.filesystem=OS.get_cmdline_user_args()[0]
    game.take_input=false
    game.motion_policy=1
    game.scene_body_limit=0
    observer.name="Observer"
    observer.position=Vector3(256.24,20.01,-550.824)
    scene.add_child(observer)
    scene.observer_path=NodePath("Observer")
    var progress:=GammaProgress.new()
    progress.campaign="gre_grip"
    saves.progress=progress
    game.add_child(progress)
    game.add_child(saves)
    saves.operation_failed.connect(func(_slot,reason):failures.append(reason))
    saves.world_loaded.connect(func(slot):loaded.append([slot,game.held_body(),game.held_bone()]))
    scene.add_child(game)
    add_child(scene)
    var ok:=await exercise()
    print("GRIP ",ok," standalone ",not OS.has_feature("editor"))
    game.shutdown()
    scene.queue_free()
    await get_tree().process_frame
    get_tree().quit(0 if ok else 3)

func exercise() -> bool:
    var until:=Time.get_ticks_msec()+65000
    while Time.get_ticks_msec()<until and not game.get_motion(0):await get_tree().physics_frame
    if not game.get_motion(0):return false
    var player:=GammaR4Object.new()
    game.add_child(player)
    for tick in 10:await get_tree().physics_frame
    if not await preload("res://step-test.gd").check_grip(game,game.get_motion(0),player):return false
    var mark:=GammaR4Spawn.new()
    mark.auto_spawn=false
    mark.section="sim_default_stalker_1"
    mark.position=Vector3(253.8,20.01,-550.824)
    game.add_child(mark)
    mark.spawn()
    var id:=-1
    for tick in 150:
        await get_tree().physics_frame
        id=mark.spawned_id
        if id>0 and game.read_entity(id):break
    var data:=game.read_entity(id)
    if id<=0 or not data or not data.alive() or game.grab_rig(id) or game.grab_body(id):return false
    target.name="Target"
    target.object_id=id
    game.add_child(target)
    mark.queue_free()
    var command:=game.invoke_lua("local npc=level.object_by_id(%d) if npc and npc:alive() then npc:kill(npc) return 'sent' end"%id)
    if command.get("text","")!="sent":return false
    for tick in 60:
        await get_tree().physics_frame
        data=game.read_entity(id)
        if data and not data.alive() and data.has_native_rig() and target.read_entity():break
    if not data or data.alive() or not data.has_native_rig() or data.has_shell():return false
    var info:=game.inspect_motion(id,true)
    if not info.get("native_ragdoll",false) or info.bones.size()<3:return false
    print("NPC ",id," parts ",info.bones.size()," mass ",info.total_mass," pos ",info.position," eye ",game.eye_position())
    game.body_grabbed.connect(func(who:int,_bone:RigidBody3D):events.append(who))
    game.body_dropped.connect(func(who:int):events.append(-who))
    game.grab_reach=4.0
    var rig:=game.adopt_rig(id,4,game.static_layer)
    if not rig or target.grab_rig(65534):return false
    var pick:int=info.bones[1]
    game.grab_rig_mass_limit=1.0
    if not target.grab_rig(pick):return false
    for i in 2:await get_tree().physics_frame
    if game.held_body()!=-1 or game.runtime.player_grip()!=-1 or not events.is_empty():return false
    game.grab_rig_mass_limit=120
    var bone:=target.rig_bone(pick)
    var point:=game.eye_position()+game.look_direction()*game.grab_hold_distance
    var before:=bone.global_position.distance_to(point)
    if not target.grab_rig(pick) or target.grab_rig(pick):return false
    for i in 24:
        await get_tree().physics_frame
        if game.held_body()!=id or target.held_bone()!=pick:
            print("LOST ",i," bone ",pick," events ",events," held ",game.held_body()," grip ",game.runtime.player_grip())
            return false
    var after:=bone.global_position.distance_to(point)
    print("DRAG ",pick," distance ",before," -> ",after," events ",events)
    if after>=before-.05 or not target.drop_body() or events!=[id,-id]:return false
    if game.held_bone()!=-1 or game.get_motion(id)!=rig:return false
    if not target.release_motion() or not game.configure_motion(3,12,8,4,7):return false
    var graph:=Node.new()
    graph.set_script(load("res://grip-test.torch"))
    game.add_child(graph)
    graph.queue_free()
    for i in 3:await get_tree().physics_frame
    print("GRAPH ",game.held_body()," bone ",target.held_bone()," events ",events)
    if game.held_body()!=id or target.held_bone()<0 or events!=[id,-id,id]:return false
    await use_grip()
    print("KEY RELEASE ",game.held_body()," events ",events)
    if game.held_body()!=-1 or events!=[id,-id,id,-id]:return false
    # Bring the physical torso onto the camera ray without changing joint frames.
    # A new press has to resolve the real X-Ray HUD hit, with no graph request.
    var chest:=target.rig_bone(pick)
    var shift:=game.eye_position()+game.look_direction()*1.4-chest.to_global(chest.center_of_mass)
    for node in game.get_motion(id).get_children(true):
        if node is RigidBody3D:
            node.global_position+=shift
            node.linear_velocity=Vector3.ZERO
            node.angular_velocity=Vector3.ZERO
    for i in 5:await get_tree().physics_frame
    await use_grip()
    print("KEY GRAB ",game.held_body()," bone ",game.held_bone()," events ",events)
    if game.held_body()!=id or game.held_bone()<0:return false
    var restored:=await grip_checkpoint(56)
    if restored<=0 or events!=[id,-id,id,-id,id,-id,restored]:return false
    events.assign([restored])
    id=restored
    var remove:=game.invoke_lua("local sim=alife() local npc=sim:object(%d) if npc then sim:release(npc,true) return 'sent' end"%id)
    if remove.get("text","")!="sent":return false
    for i in 120:
        await get_tree().physics_frame
        if not game.read_entity(id) and not game.get_motion(id) and game.held_body()<0:break
    for i in 3:await get_tree().physics_frame
    print("REMOVED ",id," held ",game.held_body()," events ",events)
    if game.read_entity(id) or game.get_motion(id) or game.held_body()!=-1 or game.runtime.player_grip()!=-1 or events!=[id,-id]:return false
    return await remove_prop()

func use_grip():
    game.set_player_input(true,false)
    game._focused=true
    for code in [KEY_SHIFT,KEY_F]:
        var key:=InputEventKey.new()
        key.physical_keycode=code
        key.pressed=true
        game._input(key)
    for i in 5:await get_tree().physics_frame
    game.set_player_input(false,false)
    for tick in 2:await get_tree().physics_frame

func remove_prop() -> bool:
    events.clear()
    var id:=-1
    for key in game.objects:
        var info:=game.inspect_body(key)
        if not info.get("native_prop",false) or info.mass>20 or info.size.length()>1.0:continue
        if game.alife_record(key).is_empty():continue
        id=key
        break
    if id<0:return false
    var prop:=game.adopt_body(id,128,0)
    if not prop:return false
    prop.global_position=game.eye_position()+game.look_direction()*1.5-prop.global_basis*prop.center_of_mass
    prop.sleeping=false
    if not game.grab_body(id):return false
    for i in 3:await get_tree().physics_frame
    if game.held_body()!=id or events!=[id]:return false
    var restored:=await grip_checkpoint(57)
    if restored<=0 or events!=[id,-id,restored] or is_instance_valid(prop):return false
    events.assign([restored])
    id=restored
    prop=game.get_body(id)
    if not prop:return false
    var remove:=game.invoke_lua("local sim=alife() local obj=sim:object(%d) if obj then sim:release(obj,true) return 'sent' end"%id)
    if remove.get("text","")!="sent":return false
    for i in 120:
        await get_tree().physics_frame
        if not game.read_entity(id) and not game.get_body(id) and game.held_body()<0:break
    for i in 3:await get_tree().physics_frame
    print("PROP REMOVED ",id," held ",game.held_body()," events ",events)
    return not is_instance_valid(prop) and not game.read_entity(id) and not game.get_body(id) and game.held_body()==-1 and game.runtime.player_grip()==-1 and events==[id,-id]


func grip_checkpoint(slot:int) -> int:
    var key:=game.persistent_id(game.held_body())
    var bone:=game.held_bone()
    var actor:=game.persistent_id(0)
    if not saves.save_world(slot):return -1
    while saves.is_busy():await get_tree().process_frame
    var manifest:=saves.progress._read_slot(slot)
    print("GRIP SAVE ",slot," ",manifest.get("grip")," ",failures," held ",game.held_body())
    if not failures.is_empty() or manifest.get("grip")!={"actor":actor,"target":key,"bone":bone,"manual":bone<0}:return -1
    var broken:=manifest.duplicate(true)
    broken.grip.bone=65535
    if saves._paired(broken):return -1
    broken.grip.bone=bone
    broken.grip.target=actor
    if saves._paired(broken):return -1
    game.player_grab_enabled=false
    var rejected:=not saves.load_world(slot)
    game.player_grab_enabled=true
    if not rejected or failures!=["Incompatible or missing paired checkpoint"] or game.held_body()!=game.resolve_id(key):return -1
    failures.clear()
    if bone<0:
        if not game.return_to_menu():return -1
        for tick in 120:
            await get_tree().physics_frame
            if game.in_menu():break
        if not game.in_menu() or game.held_body()!=-1:return -1
        print("GRIP MENU ",slot)
    loaded.clear()
    if not saves.load_world(slot):return -1
    while saves.is_busy():await get_tree().process_frame
    print("GRIP LOAD ",slot," ",loaded," ",failures," events ",events)
    if not failures.is_empty() or not game.runtime:return -1
    var id:=game.resolve_id(key)
    if id<=0 or loaded!=[[slot,id,bone]] or game.persistent_id(0)!=actor:return -1
    for tick in 8:
        await get_tree().physics_frame
        if game.held_body()!=id or game.held_bone()!=bone or game.runtime.player_grip()!=id:return -1
    return id
