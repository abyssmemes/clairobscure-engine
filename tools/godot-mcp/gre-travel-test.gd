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
var drawer:GammaR4Object
var lamp:GammaR4Object
var shared:=GammaWorld3D.new()
var observer:=Node3D.new()
var region:=GammaRegion3D.new()
var loads:=[]
var retirements:=0
var away:=false
var saw_hold:=false
var supply:=GammaR4Spawn.new()
var levels:=[]
var placements:=[]
var keys:=[]
var moves:=[]

func _physics_process(_delta:float):
    if region.is_content_held():saw_hold=true
    if world.last_step.get("ready",false) and observer.is_inside_tree():
        observer.global_position=world.eye_position()+(Vector3.UP*200.0 if away else Vector3.ZERO)

func loaded(root:Node3D):
    loads.append(root.get_instance_id())
    drawer=root.get_node("AssemblyLink")
    lamp=root.get_node("Lamp")
    for link in [drawer,lamp]:
        var label:=str(link.name)
        link.marker.failed.connect(func(reason):errors.append(reason))
        link.marker.spawned.connect(func(_id):placements.append(label))
    print("STREAM IN ",loads.size()," ",drawer.tracked_identity()," ",lamp.tracked_identity())

func graph_action(path:String):
    var action:=Node.new()
    action.set_script(load(path))
    region.get_content().add_child(action)
    action.queue_free()

func rigs_ready() -> bool:
    for frame in 300:
        if errors:break
        if is_instance_valid(drawer) and is_instance_valid(lamp) and drawer.online and lamp.online and world.get_motion(drawer.tracked_id()) and world.get_motion(lamp.tracked_id()):
            return drawer.has_native_assembly() and lamp.has_native_assembly()
        await get_tree().physics_frame
    print("Missing travel rig ",loads," ",retirements," eye ",world.eye_position()," active ",world.active_level_name())
    return false

func _ready():
    run.call_deferred()

func run():
    world.take_input=false
    world.scene_body_limit=0
    world.static_collision=1
    world.motion_radius=12.0
    world.relocation_resolved.connect(func(id,dest,ok):
        if id==0:moves.append([dest,ok])
    )
    world.level_activated.connect(func(level):levels.append(level))
    observer.name="Observer"
    observer.position=CAMP
    shared.add_child(observer)
    shared.observer_path=NodePath("Observer")
    region.position=CAMP
    region.region_id=&"shelter"
    region.bounds=AABB(Vector3(-6,-3,-3),Vector3(8,8,6))
    region.radius=9
    region.retention=2
    region.scene_path="res://gre-travel-region.tscn"
    region.loaded.connect(loaded)
    region.unloaded.connect(func():retirements+=1)
    region.load_failed.connect(func(path):errors.append(path))
    world.add_child(region)
    supply.name="YanovSupply"
    supply.level_name="jupiter"
    supply.failed.connect(func(reason):errors.append(reason))
    supply.spawned.connect(func(_id):placements.append("Supply"))
    world.add_child(supply)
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
    saves.travel_completed.connect(func(slot,level,point,actual):
        arrivals.append([slot,level,point,actual])
        if level=="jupiter":supply.position=actual+Vector3.RIGHT
    )
    pda.task_received.connect(func(token,id,key,slot,count):tasks[token]=[id,key,slot,count])
    for node in [marker,progress,saves,pda]:world.add_child(node)
    shared.add_child(world)
    add_child(shared)
    await world.world_ready
    var ok:=check_simulation() and await verify()
    if not ok:print("Travel failure ",errors," arrivals ",arrivals," restored ",restored," starts ",started," spawns ",spawned," levels ",levels," placed ",placements)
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
    for frame in 240:
        if world.get_motion(0):break
        await get_tree().physics_frame
    # Verify the physical handoff after the first sync, not just the arrival snapshot.
    for tick in 15:await get_tree().physics_frame
    var body:=world.get_motion(0)
    if not body or body.global_position.distance_to(arrivals.back()[3])>3.0 or moves:
        print("Bad arrival ",arrivals.back()," relocations ",moves)
        return false
    if not check_simulation():return false
    var arrived:Array=arrivals.back()
    var position:=world.active_object_position(0)
    print("Arrival ",arrived," player ",position," actor ",world.persistent_id(0)," NPC ",marker.spawned_identity)

    if world.runtime!=session or level_name()!=level or world.active_level_name()!=level or world.is_loading():return false
    if arrived[0]!=SLOT or arrived[1]!=level or point.distance_to(arrived[2])>radius or position.distance_to(arrived[3])>3.0:return false
    if level=="jupiter":
        # CoP's first-visit guide teleports the player to Yanov at startup.
        var guide:=world.invoke_lua("local p=patrol('jup_a6_actor_walk'):point(0) return has_alife_info('jup_travel_made') and db.actor:position():distance_to(p)<3")
        print("Guide arrival ",guide," body ",body.global_position)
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
    if levels!=["zaton"] or supply.spawned_identity or not await rigs_ready():return false
    keys=[drawer.tracked_identity(),lamp.tracked_identity()]
    if keys.min()<=0 or lamp.lamp_state()!=1 or not drawer.drive_joint(0,0,-1.5,300):return false
    graph_action("res://lamp-test.torch")
    for tick in 45:await get_tree().physics_frame
    var opened:=drawer.joint_state(0)
    print("DEPARTURE RIG ",keys," travel ",opened.get("travel")," light ",lamp.lamp_state())
    if absf(opened.get("travel",0.0)+.5)>.002 or lamp.lamp_state()!=0:return false
    var initial:=await read_task(pda.inspect_task_at(0))
    if initial.size()!=4:return false
    task=initial[0]
    var target:=await read_task(pda.set_task_target(task,npc))
    print("Departure ",actor," NPC ",npc," PDA ",target)
    if target.size()!=4 or target[1]!=npc:return false
    if not progress.bind_reference("guide",npc) or not progress.start_target_objective("meet",2,npc) or not progress.advance_target_objective("meet",1,npc):return false
    if not await travel("jupiter",Vector3(210,0,175),150.0):return false
    for tick in 180:
        if supply.spawned_identity or errors:break
        await get_tree().physics_frame
    var package_key:=supply.spawned_identity
    print("YANOV STREAM ",loads," retired ",retirements," supply ",package_key," deferred ",region.has_deferred_page())
    if package_key<=0 or supply.spawned_id<=0 or region.get_content() or not retirements:return false
    if is_instance_valid(drawer) or is_instance_valid(lamp) or world._markers.size()!=2:return false
    for key in keys:
        var id:=world.resolve_id(key)
        if id<=0 or world.get_motion(id) or world.has_active_object(id):return false
    var data:=region.snapshot_region()
    if not data.has("objects") or data.objects.size()!=2:return false
    var record:Dictionary=data.objects[NodePath("Props/DrawerSpawn")].spawn
    if record.identity!=keys[0] or record.activating or record.level!="zaton":return false
    record.identity=-1
    if region.restore_region(data):return false
    var digest:=FileAccess.get_sha256(progress._path(SLOT))
    if digest.is_empty() or not saves.travel_world(SLOT,"missing_level",Vector3.ZERO):return false
    while saves.is_busy():await get_tree().process_frame
    print("Rejected destination ",errors)
    if errors.size()!=1 or not str(errors[0]).contains("No destination") or arrivals.size()!=1 or level_name()!="jupiter":return false
    if digest!=FileAccess.get_sha256(progress._path(SLOT)) or world.persistent_id(0)!=actor:return false
    errors.clear()
    if not await travel("zaton",CAMP,100.0):return false
    print("RETURN PAGE ",region.has_deferred_page()," hold seen ",saw_hold)
    if not region.has_deferred_page() or not saw_hold:return false
    if not await approach_camp() or not await rigs_ready():return false
    if loads.size()<2 or loads[0]==loads.back() or world._markers.size()!=4:return false
    var state:=drawer.joint_state(0)
    print("RETURN RIG ",[drawer.tracked_identity(),lamp.tracked_identity()]," travel ",state.get("travel")," light ",lamp.lamp_state()," levels ",levels," placed ",placements)
    if [drawer.tracked_identity(),lamp.tracked_identity()]!=keys or supply.spawned_identity!=package_key or supply.spawned_id<=0:return false
    if levels!=["zaton","jupiter","zaton"] or placements.count("Supply")!=1 or placements.count("Lamp")!=1 or placements.count("AssemblyLink")!=1:return false
    if absf(state.get("travel",0.0)+.5)>.005 or lamp.lamp_state()!=0:return false
    graph_action("res://drive-hinge-test.torch")
    for tick in 65:await get_tree().physics_frame
    print("RETURN GRAPH ",drawer.joint_state(0).get("travel"))
    if not errors.is_empty() or absf(drawer.joint_state(0).get("travel",1.0))>=.005:return false
    return await stream_again()

# Zaton's nearest graph vertex is over 30 m from the authoring markers.
# Only issue local moves when the streamed collision window covers the step.
func approach_camp() -> bool:
    var start:=world.get_motion(0).global_position
    for step in range(1,5):
        var target:=start.lerp(CAMP,step*.25)+Vector3.UP*1.8
        var issued:=false
        for frame in 90:
            await get_tree().physics_frame
            var player:=world.get_motion(0) as CharacterBody3D
            if player and shared.is_body_path_ready(player,target) and world.request_relocation(0,target):
                issued=true
                break
        if not issued:return false
        for tick in 20:
            await get_tree().physics_frame
            if moves.size()==step and world.eye_position().distance_to(target)<3.0:break
        if moves.size()!=step or not moves.back()[1]:
            print("Could not reach camp ",moves)
            return false
    return true

func stream_again() -> bool:
    var count:=loads.size()
    if not drawer.set_guide_twist(0,-.21,.29):return false
    if not region.hold_content(lamp,true) or region.hold_content(observer,true):return false
    away=true
    for tick in 10:await get_tree().physics_frame
    if not region.get_content() or not region.hold_content(lamp,false):return false
    for tick in 80:
        await get_tree().physics_frame
        if not region.get_content() and not is_instance_valid(lamp):break
    if region.get_content() or is_instance_valid(lamp) or is_instance_valid(drawer) or world._markers.size()!=2:return false
    # Force a multi-tick return. Detached markers must not register with
    # A-Life, claim a Jolt body or resubmit either spawn before publication.
    var original:=shared.streaming_budget_ms
    shared.streaming_budget_ms=.001
    away=false
    for tick in 90:
        await get_tree().physics_frame
        if region.is_preparing():break
    if not region.is_preparing() or region.get_content() or shared.get_entity(region.region_id):return false
    if world._markers.size()!=2 or placements.size()!=3 or loads.size()!=count:return false
    print("STAGED SHELTER markers ",world._markers.size()," placements ",placements.size())
    if not await rigs_ready():return false
    shared.streaming_budget_ms=original
    var restored_joint:=drawer.joint_state(0)
    print("LOCAL STREAM loads ",loads.size()," retired ",retirements," twist ",restored_joint.get("twist_lower")," light ",lamp.lamp_state())
    if loads.size()!=count+1 or placements.size()!=3 or world._markers.size()!=4:return false
    if keys!=[drawer.tracked_identity(),lamp.tracked_identity()] or lamp.lamp_state()!=0:return false
    return errors.is_empty() and absf(restored_joint.get("twist_lower",0.0)+.21)<.0001
