extends Node

const SLOT:=62
const CAMP:=Vector3(258.04,20.01,-550.824)
var world:=GammaR4World.new()
var saves:=GammaR4Save.new()
var progress:=GammaProgress.new()
var marker:=GammaR4Spawn.new()
var pda:=GammaR4Gameplay.new()
var tasks:={}
var errors:=[]
var arrivals:=[]
var restored:=[]
var started:=0
var spawned:=0
var actor:=0
var npc:=0
var task:=""

func _ready():
    run.call_deferred()

func run():
    world.take_input=false
    world.scene_body_limit=0
    world.object_updates=5
    world.filesystem=OS.get_cmdline_user_args()[0]
    progress.campaign="gre_travel"
    saves.name="Travel"
    saves.progress=progress
    marker.name="TestNpc"
    marker.section="sim_default_stalker_1"
    marker.position=CAMP
    marker.spawned.connect(func(_id):spawned+=1)
    marker.failed.connect(func(reason):errors.append(reason))
    world.world_ready.connect(func():started+=1)
    world.world_restored.connect(func(slot):restored.append(slot))
    saves.operation_failed.connect(func(_slot,error):errors.append(error))
    saves.travel_completed.connect(func(slot,level,point,actual):arrivals.append([slot,level,point,actual]))
    pda.task_received.connect(func(token,id,key,slot,count):tasks[token]=[id,key,slot,count])
    for node in [marker,progress,saves,pda]:world.add_child(node)
    add_child(world)
    await world.world_ready
    var ok:=check_simulation() and await verify()
    if not ok:print("Travel failure ",errors," arrivals ",arrivals," restored ",restored," starts ",started," spawns ",spawned)
    world.shutdown()
    print("TRAVEL ",ok," standalone ",not OS.has_feature("editor"))
    get_tree().quit(0 if ok else 2)

func check_simulation() -> bool:
    var step:=world.last_step
    var eye:=world.eye_position()
    var look:=world.look_direction()
    print("SIMULATION observer ",eye," forward ",look," passes ",step.direct_passes,"/",step.legacy_passes)
    return world.is_simulation_only() and not world.runtime.set_simulation_only(false) and not world.request_world_frame() and not world.request_horizon_state() and not world.texture and step.direct_passes==0 and step.legacy_passes==0 and eye.is_finite() and eye.distance_to(world.active_object_position(0))<5.0 and look.is_normalized()

func read_task(token:int) -> Array:
    if token:
        for frame in 150:
            if tasks.has(token):return tasks[token]
            await get_tree().process_frame
    return []

func level_name() -> String:
    return world.invoke_lua("return level.name()").get("text","")

func travel(level:String,point:Vector3,radius:float) -> bool:
    var session:=world.runtime
    var before:=arrivals.size()
    if level=="jupiter":
        var graph:=Node.new()
        graph.set_script(load("res://travel-test.torch"))
        world.add_child(graph)
        for frame in 60:
            if saves.is_busy() or errors:break
            await get_tree().process_frame
        graph.queue_free()
        if not saves.is_busy():return false
    elif not saves.travel_world(SLOT,level,point,radius):return false
    while saves.is_busy():await get_tree().process_frame
    if errors or arrivals.size()!=before+1:return false
    for frame in 180:
        if restored.size()>before and not world.is_loading() and world.objects.has(0):break
        await get_tree().process_frame
    if not check_simulation():return false
    var arrived:Array=arrivals.back()
    var position:=world.active_object_position(0)
    print("Arrival ",arrived," player ",position," actor ",world.persistent_id(0)," NPC ",marker.spawned_identity)

    if world.runtime!=session or level_name()!=level or world.is_loading():return false
    if arrived[0]!=SLOT or arrived[1]!=level or point.distance_to(arrived[2])>radius or position.distance_to(arrived[3])>3.0:return false
    if level=="jupiter":
        # CoP's first-visit guide teleports the player to Yanov at startup.
        var guide:=world.invoke_lua("local p=patrol('jup_a6_actor_walk'):point(0) return has_alife_info('jup_travel_made') and db.actor:position():distance_to(p)<3")
        print("Guide arrival ",guide)
        if guide.get("text","")!="true" or position.distance_to(arrived[2])<10.0:return false
    elif position.distance_to(arrived[2])>3.0:return false
    if started!=1 or spawned!=1 or restored.size()!=before+1 or restored.back()!=SLOT:return false
    if world.persistent_id(0)!=actor or marker.spawned_identity!=npc or marker.spawned_id<=0:return false
    if progress.reference_identity("guide")!=npc or progress.objective_target("meet")!=npc or progress.objective_progress("meet")!=1:return false
    tasks.clear()
    var target:=await read_task(pda.inspect_task(task))
    var lua:=world.invoke_lua("return level.gamma_id(db.actor:get_task('%s',true):get_map_object_id())"%task)
    print("PDA ",target," Lua ",lua.get("text",""))
    return target.size()==4 and target[0]==task and target[1]==npc and target[2]==marker.spawned_id and lua.get("text","")=="%016x"%npc

func verify() -> bool:
    for frame in 300:
        if marker.spawned_id>0 and not world.is_loading() and world.objects.has(marker.spawned_id):break
        await get_tree().process_frame
    actor=world.persistent_id(0)
    npc=marker.spawned_identity
    if errors or actor<=0 or npc<=0 or level_name()!="zaton":return false
    var initial:=await read_task(pda.inspect_task_at(0))
    if initial.size()!=4:return false
    task=initial[0]
    var target:=await read_task(pda.set_task_target(task,npc))
    print("Departure ",actor," NPC ",npc," PDA ",target)
    if target.size()!=4 or target[1]!=npc:return false
    if not progress.bind_reference("guide",npc) or not progress.start_target_objective("meet",2,npc) or not progress.advance_target_objective("meet",1,npc):return false
    if not await travel("jupiter",Vector3(210,0,175),150.0):return false
    var digest:=FileAccess.get_sha256(progress._path(SLOT))
    if digest.is_empty() or not saves.travel_world(SLOT,"missing_level",Vector3.ZERO):return false
    while saves.is_busy():await get_tree().process_frame
    print("Rejected destination ",errors)
    if errors.size()!=1 or not str(errors[0]).contains("No destination") or arrivals.size()!=1 or level_name()!="jupiter":return false
    if digest!=FileAccess.get_sha256(progress._path(SLOT)) or world.persistent_id(0)!=actor:return false
    errors.clear()
    return await travel("zaton",CAMP,100.0)
