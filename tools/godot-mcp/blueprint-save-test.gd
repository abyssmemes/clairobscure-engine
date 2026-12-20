extends SceneTree

var result := ""
var amount := -1
var signals_seen := 0
var started := 0
var restored := -1
var spawned := 0
var bound := -1
var tasks:={}

func read_task(token:int) -> Array:
    if token:
        for frame in 150:
            if tasks.has(token):return tasks[token]
            await process_frame
    return []

func check_pda(world:GammaR4World, game:GammaR4Gameplay, identity:int) -> bool:
    var task:=await read_task(game.inspect_task_at(0))
    print("PDA SNAPSHOT ",task)
    if task.size()!=4 or task[1]!=identity or task[2]!=world.resolve_id(identity):return false
    var lua:=world.invoke_lua("return level.gamma_id(db.actor:get_task('%s',true):get_map_object_id())"%task[0])
    return lua.get("text","")=="%016x"%identity


func _initialize():
    go.call_deferred()

func wait_done(saves: GammaR4Save) -> String:
    while saves.is_busy():
        await process_frame
    print("SAVE PHASE ",result)
    return result

func go():
    var world := GammaR4World.new()
    world.filesystem = OS.get_cmdline_user_args()[0]
    world.take_input = false
    world.static_collision = 1
    world.scene_body_limit = 0
    var progress := GammaProgress.new()
    progress.campaign = "gre_lab_pair"
    var saves := GammaR4Save.new()
    saves.progress = progress
    var cold := OS.get_cmdline_user_args().has("resume")
    var marker := GammaR4Spawn.new()
    marker.name = "TestNpc"
    marker.section = "sim_default_stalker_1"
    marker.position = Vector3(258.04,20.01,-550.824)
    marker.spawned.connect(func(_id): spawned+=1)
    marker.restored.connect(func(id): bound=id)
    world.add_child(marker)
    var link := GammaR4Object.new()
    link.follow_spawn(marker)
    world.add_child(link)
    world.world_ready.connect(func(): started+=1)
    world.world_restored.connect(func(slot): restored=slot)
    if cold:
        world.motion_policy=1
        saves.resume_slot = 58
    var game := GammaR4Gameplay.new()
    world.add_child(progress)
    world.add_child(saves)
    world.add_child(game)
    game.task_received.connect(func(token,name,key,slot,count):tasks[token]=[name,key,slot,count])
    game.command_failed.connect(func(token,action,why):print("PDA COMMAND ",token," ",action," ",why))
    game.wallet_changed.connect(func(_token,b): amount=b)
    progress.objective_completed.connect(func(_key): signals_seen+=1)
    saves.world_saved.connect(func(_slot): result="saved")
    saves.world_loaded.connect(func(_slot): result="loaded")
    saves.operation_failed.connect(func(_slot,why): result=why)
    root.add_child(world)
    if cold:
        var start := Time.get_ticks_msec()
        while restored<0 and result in ["","loaded"] and started==0 and Time.get_ticks_msec()-start<60000:
            await process_frame
        if restored==58:
            game.change_money(0)
            await game.wallet_changed
        for i in 120:
            if link.online:
                break
            await process_frame
        var record:Dictionary=progress._read_slot(58)
        var key:int=record.markers["TestNpc"][1]
        var pinned:=GammaR4Object.new()
        world.add_child(pinned)
        var stable:=key>4294967296 and pinned.follow_identity(key) and pinned.tracked_id()==bound and world.resolve_id(key)==bound and key==link.tracked_identity() and key==marker.spawned_identity
        var lua_key:=world.invoke_lua("return level.gamma_id(%d)"%bound)
        stable=stable and lua_key.get("text","")=="%016x"%key and world.read_persistent(key)!=null
        stable=stable and await check_pda(world,game,key)
        print("COLD KEY ","%016x"%key," slot ",bound," Lua ",lua_key," stable ",stable)
        print("SPAWN LINK ",link.tracked_id()," ",link.online," ",link.section)
        var ok := stable and link.tracked_id()==bound and link.online and link.section==marker.section and restored==58 and result=="loaded" and started==0 and spawned==0 and bound>0 and bound==marker.spawned_id and bound==progress.objective_slot("meet") and progress.objective_target("meet")==key and progress.reference_identity("npc")==key and progress.reference_slot("npc")==bound and progress.objective_progress("meet")==1 and amount==progress.counter("wallet") and signals_seen==0 and progress.objective_state("trader")==2 and world.active_object_section(bound)==marker.section
        ok=ok and await preload("res://step-test.gd").check_prop_save(world,progress)
        print("BOOT ",result," ",restored," starter ",started," spawned ",spawned," bound ",bound," stored ",progress.reference_identity("npc")," balance ",amount," section ",world.active_object_section(bound))
        world.shutdown()
        if ok:
            print("GRE RESUME OK")
        quit(0 if ok else 2)
        return
    await world.world_ready
    await marker.activated
    await create_timer(0.5).timeout
    game.change_money(18)
    await game.wallet_changed
    var npc_key:=marker.spawned_identity
    var actor_key:=world.persistent_id(0)
    print("SAVE IDS ","%016x"%actor_key," ","%016x"%npc_key)
    var saved := amount
    progress.start_objective("trader",1)
    progress.advance_objective("trader",1)
    progress.add_to_counter("runs",3)
    var first:=await read_task(game.inspect_task_at(0))
    print("PDA INITIAL ",first)
    if first.size()!=4 or first[3]==0:
        world.shutdown()
        quit(2)
        return
    var target:=await read_task(game.set_task_target(first[0],npc_key))
    print("PDA SET ",target)
    var targeted:bool=target.size()==4 and target[1]==npc_key and progress.start_target_objective("meet",2,npc_key) and progress.bind_reference("npc",npc_key)
    targeted=targeted and not progress.advance_objective("meet",1) and not progress.advance_target_objective("meet",1,actor_key)
    targeted=targeted and progress.advance_target_objective("meet",1,npc_key)
    var dialogue:=GammaDialogue.new()
    world.add_child(dialogue)
    var choices:=[]
    dialogue.resident_selected.connect(func(index,identity):choices.append([index,identity]))
    targeted=targeted and dialogue.show_for_identity(npc_key) and dialogue.speaker_identity()==npc_key and dialogue.choose(0) and choices==[[0,npc_key]]
    print("NPC OBJECTIVE ",targeted," dialogue ",choices)
    progress.add_to_counter("wallet",saved)
    if not await preload("res://step-test.gd").prepare_prop_save(world,progress):
        world.shutdown()
        quit(2)
        return
    if not preload("res://step-test.gd").arm_fall(world,saves):
        world.shutdown()
        quit(2)
        return
    saves.save_world(58)
    var ok := await wait_done(saves)=="saved" and npc_key>4294967296 and actor_key>4294967296 and npc_key!=actor_key and targeted
    if ok:ok=preload("res://step-test.gd").check_fall_checkpoint(world,saves,58)
    if ok:
        game.change_money(15)
        await game.wallet_changed
        progress.add_to_counter("runs",1)
        var cleared:=await read_task(game.clear_task_target(first[0]))
        ok=ok and cleared.size()==4 and cleared[1]==0 and cleared[2]==-1
        ok=ok and progress.fail_objective("meet") and progress.clear_reference("npc") and not progress.objective_target("meet")
        var disturbed:=world.physics_body(progress.counter("moving_slot"),Vector3(2,0,0))
        print("PRELOAD ",saved," ",amount)
        ok = not disturbed.is_empty() and amount==saved+15 and not progress.load_checkpoint(58)
        var leaving:=[]
        var menus:=[]
        var same_core:=world.runtime
        var cycle:int=world.last_step.load_cycle
        world.stopped.connect(func():leaving.append(1))
        world.menu_entered.connect(func():menus.append(1))
        var late:=await grant_and_watch(world,game)
        if late<=0:
            world.shutdown()
            quit(2)
            return
        var retired:=[]
        world.resident_retired.connect(func(key,_slot):retired.append(key))
        var accepted:=saves.load_world(58)
        var closed:=world.execute_lua("return 'old level'")==0 and world.query_alife(0)==0
        var loaded := await wait_done(saves)
        for frame in 120:
            if restored==58:break
            await process_frame
        print("LIVE RELOAD ",accepted," gated ",closed," stopped ",leaving," menus ",menus," restored ",restored," cycle ",cycle," -> ",world.last_step.get("load_cycle",-1))
        ok=ok and accepted and closed and restored==58 and leaving==[1] and menus.is_empty() and started==1 and spawned==1 and same_core==world.runtime and world.last_step.get("load_cycle",-1)==cycle+1
        game.change_money(0)
        await game.wallet_changed
        ok=ok and await check_pda(world,game,npc_key)
        ok=ok and progress.objective_target("meet")==npc_key and progress.reference_identity("npc")==npc_key and progress.objective_slot("meet")==bound and progress.objective_progress("meet")==1
        ok=ok and actor_key==world.persistent_id(0) and npc_key==marker.spawned_identity and world.resolve_id(npc_key)==bound
        ok=ok and await preload("res://step-test.gd").check_prop_save(world,progress)
        var fresh:=await grant_and_watch(world,game)
        print("REWIND KEYS ",late," -> ",fresh," retired ",retired)
        ok=ok and fresh>late and world.resolve_id(late)==-1 and retired==[late]
        print("RESTORE IDS ","%016x"%world.persistent_id(0)," ","%016x"%marker.spawned_identity," ",ok)
        print("RESTORE ",amount," ",progress.counter("runs")," ",signals_seen)
        ok = ok and loaded=="loaded" and amount==saved and progress.counter("runs")==3 and signals_seen==1
        var bad := progress._read_slot(58)
        var invalid:=bad.duplicate(true)
        invalid.targets.meet=bound
        ok=ok and not progress._valid_data(invalid)
        invalid.targets.meet=npc_key
        invalid.targets.trader=npc_key
        ok=ok and not progress._valid_data(invalid)
        ok=ok and progress.advance_target_objective("meet",1,npc_key) and progress.objective_target("meet")==0 and signals_seen==2
        var previous: String = bad.world_sha256
        bad.world_sha256 = "damaged"
        progress._write_slot(58,bad,bad.world_tag)
        var denied:=not saves.load_world(58)
        ok = await wait_done(saves)=="Native checkpoint missing or altered" and ok and denied and leaving==[1] and not world._resuming and world.persistent_id(0)==actor_key
        bad.world_sha256 = previous
        progress._write_slot(58,bad,bad.world_tag)
    world.shutdown()
    if ok:
        print("GRE SAVE OK")
    quit(0 if ok else 2)

func grant_and_watch(world:GammaR4World, game:GammaR4Gameplay) -> int:
    var ids:=[]
    game.item_given.connect(func(_token,_section,id):ids.append(id),CONNECT_ONE_SHOT)
    if not game.give_item("bandage"):return 0
    for frame in 120:
        if ids:
            var key:=world.persistent_id(ids[0])
            return key if world.watch_resident(key) else 0
        await process_frame
    return 0
