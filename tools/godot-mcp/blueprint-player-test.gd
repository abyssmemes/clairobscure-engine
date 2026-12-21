extends Node

var items := []

func _ready():
    var stage := load("res://author.tscn").instantiate() as Node3D
    var world := stage.get_node("World") as GammaR4World
    # This probe verifies rendered output even when launched without a window.
    world.output_mode = GammaR4World.OutputMode.RENDER
    var panel := world.get_node("Dialogue") as GammaDialogue
    var direct_npcs:Array[int]=[]
    world.motion_entered.connect(func(id:int,body:Node3D):
        if id==0 or not body is CharacterBody3D:return
        var result:Dictionary=world.invoke_lua("local backend,direct=gre_character_backend(%d,true) return direct and backend or 'indirect'"%id)
        if result.get("text","")=="jolt":direct_npcs.append(id))
    var notices: Array=[]
    var live_ids: Array=[]
    world.script_event.connect(func(topic,_payload):notices.append(topic))
    world.resident_changed.connect(func(id,record):
        if record.online and not live_ids.has(id):live_ids.append(id))
    world.take_input = false
    world.start_in_menu=true
    world.filesystem = OS.get_cmdline_user_args()[0]
    var squad := stage.get_node("World/Rangers") as GammaR4Squad
    world.water_reflections = false
    world.light_history = 0
    world.reflection_probe = false
    world.aim_edge_blur = 8
    world.hdr_lighting = false
    var native_mode := OS.get_cmdline_user_args().has("native")
    var native_frames := []
    var poses := []
    world.native_skins.connect(func(parts,hands,bones,triangles):
        if hands>0 and bones>0:poses.append([parts,hands,bones,triangles]))
    world.native_frame.connect(func(frames,solid,alpha,triangles,textures,returned,error):
        if frames>0 and solid>0 and alpha>0 and textures>0 and returned>0 and not error:
            native_frames.append([frames,solid,alpha,triangles,textures,returned]))
    var post_mask := 31
    var dxr := OS.get_cmdline_user_args().has("dxr")
    var paths := []
    var rays := []
    var transport := []
    world.light_transport.connect(func(probe,two,_history,hdr):
        if (probe or native_mode) and two and hdr:
            transport.append(true))
    world.lighting_report.connect(func(mask,faces,builds,dispatches,fallback):
        paths.append(mask)
        if mask==16256 and faces>0 and builds>0 and (native_mode or dispatches>0) and fallback==0:
            rays.append([faces,builds,dispatches]))
    var optics := []
    world.horizon_applied.connect(func(_r,m,_size): optics.append(m))
    var bursts := []
    var emitter := world.get_node("Emitter") as GammaAirEmitter
    emitter.emitted.connect(func(token): bursts.append(token))
    var service := world.get_node("Gameplay2") as GammaR4Gameplay
    service.item_given.connect(func(_t,s,id): items.append([s,id]))
    var shared:=GammaWorld3D.new()
    var stream:=GammaALife3D.new()
    stream.radius=1024
    stream.max_active=3
    stream.activation_budget=2
    stream.scan_budget=256
    world.add_child(stream)
    var carriage:=install_guide(world)
    shared.add_child(stage)
    # This scene also contains an independent first-person camera. Stream
    # the embedded actor for this test regardless of the active viewport.
    shared.observer_path=shared.get_path_to(world.get_node("PlayerLink"))
    add_child(shared)
    if not await preload("res://step-test.gd").start_menu(world):
        world.shutdown()
        get_tree().quit(3)
        return
    var start := Time.get_ticks_msec()
    while Time.get_ticks_msec()-start<45000 and not panel.is_open():
        await get_tree().process_frame
    var ok := panel.choose(0)
    ok=ok and preload("res://streaming-graph-test.gd").check(stage)
    while Time.get_ticks_msec()-start<50000 and (not optics.has(post_mask) or bursts.is_empty() or items.is_empty() or squad.is_busy() or squad.squad_id<1):
        await get_tree().process_frame
    ok = ok and not OS.has_feature("editor") and items.size()==1 and items[0][0]=="medkit" and items[0][1]>0
    print("AIR GRAPH ",bursts)
    ok = ok and bursts.size()==1 and squad.members().size()>=2 and squad.route_target>0 and panel.progress.last_choice(panel.character_key,panel.topic)==0
    print("PLAYER RANGERS ",squad.squad_id," ",squad.members()," ",squad.route_target)
    var leader := world.get_node("CommanderLink") as GammaR4Object
    var follower := world.get_node("StalkerLink2") as GammaR4Object
    print("LINK TARGETS ",leader.tracked_id()," ",follower.tracked_id())
    ok = ok and leader.tracked_id()==squad.commander_id and leader.tracked_id()>0 and follower.tracked_id()>0 and follower.tracked_id()==world.get_node("Stalker2").spawned_id
    if ok:ok=await check_trade(world,service,follower.tracked_id(),int(items[0][1]))
    print("OPTICS GRAPH ",optics," ",world.aperture_radius," ",world.aim_edge_blur," ",paths)
    ok = ok and optics.has(post_mask) and world.post_mode==1 and world.aperture_radius==14 and world.aim_edge_blur==65 and world.light_history==72 and world.reflection_probe and world.water_reflections and paths.has(16256 if dxr else 384)
    if dxr:
        print("EXPORTED DXR ",rays)
        print("EXPORTED TRANSPORT ",transport)
        ok = ok and not rays.is_empty() and not transport.is_empty() and world.second_bounce
    if native_mode:
        for i in 12:
            if not native_frames.is_empty():
                break
            world.request_horizon_state()
            await get_tree().create_timer(.15).timeout
        print("EXPORTED NATIVE ",native_frames)
        print("EXPORTED SKINNING ",poses)
        ok = ok and not poses.is_empty() and world.native_characters and world.trace_characters
        var driver := RenderingServer.get_current_rendering_driver_name()
        var readback := OS.get_cmdline_user_args().has("readback")
        ok = ok and world.native_level and world.display_hdr and not native_frames.is_empty()
        if readback:
            print("EXPORTED OFFSCREEN ",DisplayServer.get_name()," ",world.texture.get_class())
            ok = ok and DisplayServer.get_name()=="headless" and world.texture is ImageTexture
        else:
            await RenderingServer.frame_post_draw
            print("EXPORTED OUTPUT ",driver," HDR REQUEST ",world.display_hdr," LINEAR ",get_window().get_output_max_linear_value())
            ok = ok and driver=="d3d12" and world.texture is Texture2DRD
            var source := world.texture as Texture2DRD
            if not source:
                get_tree().quit(1)
                return
            var fmt := RenderingServer.get_rendering_device().texture_get_format(source.texture_rd_rid)
            var usage := RenderingDevice.TEXTURE_USAGE_SAMPLING_BIT | RenderingDevice.TEXTURE_USAGE_CAN_COPY_FROM_BIT
            print("EXPORTED SHARED TEXTURE FLAGS ",fmt.usage_bits)
            ok = ok and fmt.usage_bits == usage
        var shots:Array[Image]=[]
        world.world_frame_captured.connect(func(image:Image):shots.append(image),CONNECT_ONE_SHOT)
        var frame_graph:=Node.new()
        frame_graph.set_script(load("res://frame-test.torch"))
        world.add_child(frame_graph)
        var duplicate_rejected := not world.request_world_frame()
        for i in 60:
            if not shots.is_empty():break
            await get_tree().process_frame
        var shot_ok := shots.size()==1 and shots[0]!=null and shots[0].get_size()==Vector2i(world.texture.get_size())
        print("EXPORTED FRAME GRAPH ",shot_ok," DUPLICATE REJECTED ",duplicate_rejected)
        ok=ok and shot_ok and duplicate_rejected
        frame_graph.queue_free()
        if ok:ok=await preload("res://shared-frame-test.gd").check_gradient(world)
        var plants:=world.ground_cover_instances()
        var cover_graph:=Node.new()
        cover_graph.set_script(load("res://cover-test.torch"))
        world.add_child(cover_graph)
        for i in 6:await get_tree().physics_frame
        print("EXPORTED COVER GRAPH ",plants," -> ",world.ground_cover_instances())
        ok=ok and plants>0 and world.ground_cover_distance==0 and world.ground_cover_instances()==0
        cover_graph.queue_free()
        ok=ok and world.configure_ground_cover(36)
    var spawn_state := world.invoke_lua("local backend,direct=gre_character_backend(0,true) return direct and backend or 'indirect'").get("text","") as String
    print("EXPORTED PLAYER SPAWN ",spawn_state)
    ok=ok and spawn_state=="jolt"
    for i in 60:
        if direct_npcs.has(follower.tracked_id()):break
        await get_tree().physics_frame
    print("EXPORTED NPC SPAWN ",direct_npcs," expected ",follower.tracked_id())
    ok=ok and direct_npcs.has(follower.tracked_id()) and world.get_motion(follower.tracked_id()) is CharacterBody3D
    var actor_physics:=world.get_motion(0) as CharacterBody3D
    print("EXPORTED PHYSICS ",ProjectSettings.get_setting("physics/3d/physics_engine")," actor ",actor_physics!=null)
    ok=ok and actor_physics!=null and ProjectSettings.get_setting("physics/3d/physics_engine")=="Jolt Physics"
    print("EXPORTED SIMULATION ",notices," ",live_ids)
    ok = ok and notices.has("simulation.ready") and live_ids.has(0)
    if ok:ok=check_registry(world,follower)
    var ids:=stream.resident_ids()
    print("EXPORTED ALIFE ",ids)
    ok=ok and not ids.is_empty() and ids.size()<=3
    for id in ids:
        var resident:=stream.get_resident(id)
        ok=ok and resident!=null and resident.get_meta("alife_id")==id and shared.identify(resident)==world.registry_key(id,&"alife") and stream.get_persistent_resident(world.persistent_id(id))==resident
    if ok:
        ok=await check_simulation_commands(service,follower.tracked_id())
    if ok:
        ok=await check_impact_graph(world,actor_physics)
    if ok:
        ok=await preload("res://step-test.gd").check(world,actor_physics)
    print("EXPORTED GUIDE ",carriage.position," progress ",world.load_fraction())
    ok=ok and absf(carriage.position.x-.3)<.02 and world.load_fraction()==1.0
    if native_mode and ok:
        var layer:=stage.get_node("Geometry") as GammaR4Geometry3D
        ok=layer!=null and await preload("res://shared-frame-test.gd").check(world,false,layer)
    if ok:
        var slots:=world.motion_limit
        var target:=follower.tracked_id()
        ok=await preload("res://step-test.gd").check_navigation(world,target)
        ok=ok and world.configure_motion(world.motion_policy,slots,world.motion_radius,world.motion_layer,world.motion_mask)
        for i in 90:
            if not ok or world.get_motion(target):break
            await get_tree().physics_frame
        ok=ok and world.get_motion(target) is CharacterBody3D and not world.read_entity(target).uses_navigation()
        print("EXPORTED NAVIGATION ",ok)
    if ok:
        ok=await preload("res://step-test.gd").check_death(world,follower.tracked_id())
        print("EXPORTED NPC DEATH ",ok)
    if ok:
        var distant:=world.get_node("StalkerLink") as GammaR4Object
        ok=await preload("res://step-test.gd").check_dormant_death(world,distant.tracked_id())
        print("EXPORTED DORMANT RIG ",ok)
    if ok:
        ok=await preload("res://step-test.gd").check_mutants(world,Vector3(256.24,20.01,-550.824),PackedStringArray(["dog_normal","gigant_normal"]))
        print("EXPORTED MUTANTS ",ok)
    if ok:
        ok=await check_native_prop(world)
    if ok:
        ok=await preload("res://step-test.gd").check_assembly(world)
        print("EXPORTED ASSEMBLY ",ok)
    if ok:
        ok=await preload("res://step-test.gd").cycle_world(world)
        print("EXPORTED WORLD CYCLE ",ok)
    if ok:ok=await preload("res://step-test.gd").pause_game(world)
    if ok:
        var saved:=GammaR4Save.new()
        var progress:=GammaProgress.new()
        progress.campaign="gre_export_menu"
        saved.progress=progress
        world.add_child(progress)
        world.add_child(saved)
        var supply:=GammaR4Spawn.new()
        supply.name="RestoreSupply"
        supply.position=Vector3(256.24,20.01,-550.824)
        world.add_child(supply)
        for n in 240:
            if supply.spawned_id>0 and world._placement_replies.is_empty() and not squad.is_busy():break
            await get_tree().process_frame
        # check_region_limits moves the observer 20 m away twice. Each move
        # must park the same player and restore a Jolt body before the next.
        var changes:=[]
        var checkpoint_cycle:int=world.last_step.load_cycle
        var actor_id:=world.persistent_id(0)
        var parked:=func(id:int):
            if id!=0 or not world.is_player_motion_pending():return
            var distance:=shared.get_observer().global_position.distance_to(world.eye_position())
            changes.append("park" if not world.get_motion(0) and distance>world.motion_radius+2 and world.persistent_id(0)==actor_id else "invalid")
        var acquired:=func(id:int,body:Node3D):
            if id!=0 or world.last_step.load_cycle!=checkpoint_cycle:return
            changes.append("resume" if body is CharacterBody3D and not world.is_player_motion_pending() and world.persistent_id(0)==actor_id else "invalid")
        world.motion_left.connect(parked)
        world.motion_entered.connect(acquired)
        ok=await preload("res://step-test.gd").checkpoint_menu(world,saved,supply)
        world.motion_left.disconnect(parked)
        world.motion_entered.disconnect(acquired)
        print("EXPORTED PLAYER WINDOW ",changes)
        ok=ok and changes==["park","resume","park","resume"]
        print("EXPORTED MENU RESTORE ",ok)
    var ending_actor := world.get_motion(0) as CharacterBody3D
    var shutdown_count := []
    world.stopped.connect(func():
        shutdown_count.append(1)
        world.shutdown())
    world.shutdown()
    ok=ok and stream.resident_ids().is_empty() and shutdown_count.size()==1
    ok=ok and is_instance_valid(ending_actor) and ending_actor.is_queued_for_deletion()
    ok=ok and ending_actor.collision_layer==0 and ending_actor.collision_mask==0
    if ok:
        print("GRE PLAYER OK ",items)
    get_tree().quit(0 if ok else 3)

# Only the exported Orchestrator graph changes the player's damage multiplier.
# A failed connection or stripped graph keeps the second hit damaging.
func check_impact_graph(world:GammaR4World,actor:CharacterBody3D) -> bool:
    var graph:=Node.new()
    graph.set_script(load("res://impact-test.torch"))
    world.add_child(graph)
    var impacts:Array=[]
    world.character_impact.connect(func(id,speed,power,_point,_normal):
        if id==0:impacts.append([speed,power]))
    for trial in 2:
        if not is_instance_valid(actor) or actor!=world.get_motion(0):return false
        var before:=world.read_entity(0).health()
        if not world.drive_character(0,Vector3.ZERO,true,4.0):return false
        for tick in 7:await get_tree().physics_frame
        impacts.clear()
        actor.velocity=Vector3.DOWN*19.0
        for tick in 25:await get_tree().physics_frame
        var after:=world.read_entity(0).health()
        print("EXPORTED IMPACT ",trial," hp ",before," -> ",after," events ",impacts)
        if impacts.size()!=1 or impacts[0][0]<18.0:return false
        if trial==0 and (impacts[0][1]<=0 or after>=before):return false
        if trial==1 and (impacts[0][1]!=0 or after<before-.001):return false
    graph.queue_free()
    return true

# No GDScript command starts the motor. An exported graph awaits loading_finished.
func install_guide(world:GammaR4World) -> RigidBody3D:
    var anchor:=StaticBody3D.new()
    var carriage:=RigidBody3D.new()
    carriage.gravity_scale=0
    carriage.collision_layer=0
    carriage.collision_mask=0
    var box:=CollisionShape3D.new()
    box.shape=BoxShape3D.new()
    carriage.add_child(box)
    var guide:=Generic6DOFJoint3D.new()
    guide.name="TestGuide"
    var drive:=GammaJointDrive3D.new()
    drive.name="Drive"
    drive.mode=GammaJointDrive3D.Drive.GUIDE
    drive.start_enabled=false
    drive.upper=.3
    guide.add_child(drive)
    world.add_child(anchor)
    world.add_child(carriage)
    world.add_child(guide)
    guide.node_a=guide.get_path_to(anchor)
    guide.node_b=guide.get_path_to(carriage)
    var graph:=Node.new()
    graph.set_script(load("res://guide-test.torch"))
    world.add_child(graph)
    return carriage

func check_simulation_commands(service:GammaR4Gameplay,id:int) -> bool:
    var received:Dictionary={}
    service.time_received.connect(func(token,hour,minute,rate):received[token]=[hour,minute,rate])
    service.server_stalker.connect(func(token,who,online,alive,team,rank,_terrain,map_speed,level_speed,standing):
        received[token]=[who,online,alive,team,rank,map_speed,level_speed,standing])
    var clock:=service.request_time()
    var resident:=service.inspect_server_stalker(id)
    if not clock or not resident or clock==resident:return false
    for i in 90:
        if received.has(clock) and received.has(resident):break
        await get_tree().physics_frame
    if not received.has(clock) or not received.has(resident):return false
    print("EXPORTED CLOCK ",received[clock]," SERVER STALKER ",received[resident])
    return received[clock][2]>0 and received[resident][0]==id and received[resident][2]

# Only the graph can issue this hit. Require actual motion after xrGame
# consumes the packet, plus the last pose on re-entry into Jolt.
func check_native_prop(world:GammaR4World) -> bool:
    var id:=-1
    for candidate in world.objects:
        var info:=world.inspect_body(candidate)
        if not info.get("native_prop",false) or info.mass<2.0 or info.mass>1000.0:continue
        id=candidate
        break
    if id<0:return false
    var link:=GammaR4Object.new()
    link.object_id=id
    link.name="PropLink"
    world.add_child(link)
    var service:=GammaR4Gameplay.new()
    service.name="PropService"
    world.add_child(service)
    for tick in 8:
        await get_tree().physics_frame
        if link.online:break
    if not link.has_native_prop() or link.read_entity().has_shell():return false
    var prop:=link.adopt_body(0,0)
    if not prop or not prop.get_meta("native_prop",false):return false
    prop.gravity_scale=0
    prop.linear_damp_mode=RigidBody3D.DAMP_MODE_REPLACE
    prop.linear_damp=0
    prop.linear_velocity=Vector3.ZERO
    prop.angular_velocity=Vector3.ZERO
    prop.sleeping=true
    for tick in 3:await get_tree().physics_frame
    var start:=prop.global_position
    var accepted:=[]
    service.hit_submitted.connect(func(_token,receiver):accepted.append(receiver))
    var graph:=Node.new()
    graph.set_script(load("res://prop-hit-test.torch"))
    world.add_child(graph)
    for tick in 22:await get_tree().physics_frame
    if not is_instance_valid(prop) or world.get_body(id)!=prop:return false
    var momentum:=prop.linear_velocity*prop.mass
    var pos:=prop.global_position
    print("EXPORTED PROP ",id," mass ",prop.mass," accepted ",accepted," momentum ",momentum," travel ",pos.distance_to(start))
    if accepted!=[id] or momentum.distance_to(Vector3(0,0,10))>.15 or pos.distance_to(start)<.001:return false
    if not link.release_body() or not link.has_native_prop():return false
    var again:=link.adopt_body(0,0)
    if not again or again==prop or link.read_entity().has_shell():return false
    if again.global_position.distance_to(pos)>.005 or (again.linear_velocity*again.mass).distance_to(momentum)>.01:return false
    graph.queue_free()
    service.queue_free()
    link.queue_free()
    return world.release_body(id)

func check_registry(world:GammaR4World,follower:GammaR4Object) -> bool:
    var npc:int=follower.tracked_id()
    var key:int=world.persistent_id(npc)
    if key<=4294967296 or world.resolve_id(key)!=npc or world.read_persistent(key)==null:return false
    if world.resolve_id(0)!=-1 or world.persistent_id(65535)!=0:return false
    var found:=world.invoke_lua("return level.gamma_slot('%016x')"%key)
    if found.get("text","")!=str(npc):return false
    var seen:={}
    var offline:=0
    var first:=0
    while first<65535:
        var rows:=world.alife_page(first,256)
        if rows.is_empty():break
        for row in rows:
            var slot:int=row.id
            var identity:int=world.persistent_id(slot)
            if slot<first or not identity or row.identity!=identity or seen.has(identity) or world.resolve_id(identity)!=slot:
                print("REGISTRY MISMATCH ",slot," ",identity)
                return false
            seen[identity]=slot
            if not row.online:offline+=1
            first=slot+1
    var clients:Dictionary=world.runtime.snapshot(true)
    for i in clients.ids.size():
        if clients.identities[i]!=world.persistent_id(clients.ids[i]):return false
    print("EXPORTED REGISTRY ",seen.size()," offline ",offline," client ",clients.ids.size()," npc ","%016x"%key)
    return seen.size()>4096 and offline>0 and clients.ids.size()==clients.identities.size() and seen.has(key)

func check_trade(world:GammaR4World,service:GammaR4Gameplay,npc:int,item:int) -> bool:
    var saves:=world.get_node("WorldSave") as GammaR4Save
    var failures:=[]
    var completed:=[]
    var balances:=[]
    var requests:=[]
    saves.operation_failed.connect(func(slot,reason):failures.append([slot,reason]),CONNECT_ONE_SHOT)
    service.trade_requested.connect(func(t,id,to):requests.append([t,id,to]))
    service.trade_submitted.connect(func(t,id,to,player,cash):balances.append([t,id,to,player,cash]))
    service.trade_completed.connect(func(t,id,to):completed.append([t,id,to]))
    service.command_failed.connect(func(t,op,error):print("EXPORTED COMMAND ERROR ",t," ",op," ",error))
    var key:=world.persistent_id(item)
    if key<=0:return false
    for buying in [false,true]:
        var token:=service.trade_item(npc,item,buying,7 if buying else 0)
        var recipient:int=0 if buying else npc
        if not token or requests.back()!=[token,item,recipient] or completed.size()>=requests.size():return false
        if not buying:
            if saves.save_world(58) or failures!=[[58,"Wait for pending inventory commands"]]:return false
        var until:=Time.get_ticks_msec()+6000
        while Time.get_ticks_msec()<until and completed.size()<requests.size():
            await get_tree().process_frame
        if completed!=requests or balances.size()!=requests.size() or balances.back().slice(0,3)!=requests.back():return false
        if world.persistent_id(item)!=key or not world._inventory_writes.is_empty():return false
    print("EXPORTED TRADE ",balances," KEY ",key," SAVE ",failures)
    return balances[1][3]==balances[0][3]-7 and balances[1][4]==balances[0][4]+7
