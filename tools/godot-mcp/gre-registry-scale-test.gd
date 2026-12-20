extends Node

# Spawn real online inventory children, in batches below the event budget.
# The checkpoint intentionally predates every item in the first branch.
const SPAWN := """
local actor = db.actor
local items = {}
for i=1,64 do
    local item = assert(alife():create('%s',actor:position(),actor:level_vertex_id(),actor:game_vertex_id(),actor:id()))
    items[i]=tostring(item.id)
end
return table.concat(items,',')
"""

func _ready():
    run.call_deferred()

func run():
    var game:=GammaR4World.new()
    game.take_input=false
    game.scene_body_limit=0
    game.object_updates=5
    game.filesystem=OS.get_cmdline_user_args()[0]
    var progress:=GammaProgress.new()
    progress.campaign="gre_registry_scale"
    var saves:=GammaR4Save.new()
    saves.progress=progress
    game.add_child(progress)
    game.add_child(saves)
    add_child(game)
    await game.world_ready
    var ok:=await verify(game,saves)
    game.shutdown()
    print("REGISTRY SCALE ",ok," standalone ",not OS.has_feature("editor"))
    get_tree().quit(0 if ok else 2)

func batch(game:GammaR4World,section:String) -> Array[int]:
    var result:=game.invoke_lua(SPAWN%section)
    var ids:Array[int]=[]
    if result.get("status",-1)!=0:
        print("SPAWN FAILURE ",result)
        return ids
    for s in result.text.split(","):
        if not s.is_valid_int():return []
        ids.append(s.to_int())
    return ids

func verify(game:GammaR4World,saves:GammaR4Save) -> bool:
    var errors:=[]
    var loaded:=[]
    saves.operation_failed.connect(func(_slot,error):errors.append(error))
    saves.world_loaded.connect(func(slot):loaded.append(slot))
    var actor:=game.persistent_id(0)
    await game.simulation_advanced
    var progress:=saves.progress
    if actor<=0 or not progress.start_target_objective("return",1,actor) or not progress.bind_reference("owner",actor):return false
    if not saves.save_world(61):return false
    while saves.is_busy():await get_tree().process_frame
    if errors:return false
    var issued:={}
    var distinct:={}
    for index in 65:
        var ids:=batch(game,"bandage")
        if ids.size()!=64:return false
        for slot in ids:
            var key:=game.persistent_id(slot)
            if key<=0 or issued.has(slot) or distinct.has(key):return false
            issued[slot]=key
            distinct[key]=true
        await get_tree().physics_frame
    for frame in 240:
        if game.objects.has(issued.keys().back()):break
        await get_tree().process_frame
    var seen:=0
    for slot in issued:
        var row:Dictionary=game.objects.get(slot,{})
        if row.get("identity")==issued[slot] and row.get("section")=="bandage" and game.resolve_id(issued[slot])==slot:seen+=1
    print("ACTIVE CLIENT OBJECTS ",game.objects.size()," bandages ",seen," unique ",distinct.size())
    if seen!=4160 or game.objects.size()<=4096:return false
    var retired:=[]
    game.resident_retired.connect(func(key,slot):retired.append([key,slot]))
    for slot in issued.keys().slice(0,64):
        if not game.watch_resident(issued[slot]):return false
    # This graph deliberately survives a rewind, unlike the paired campaign.
    # Bind more than a single sweep and more than the native subscription cap.
    var story:=GammaProgress.new()
    story.world=game
    game.add_child(story)
    var lost:={}
    var cleared:=[]
    story.objective_target_lost.connect(func(key,identity):lost[key]=identity)
    story.reference_lost.connect(func(_key,identity):cleared.append(identity))
    for slot in issued.keys().slice(0,80):
        if not story.start_target_objective(str(slot),1,issued[slot]):return false
    var original:int=issued.values().front()
    if not story.bind_reference("supply",original):return false
    if not progress.set_objective_target("return",original) or not progress.bind_reference("owner",original):return false
    if not saves.load_world(61):return false
    while saves.is_busy():await get_tree().process_frame
    for frame in 90:
        if retired.size()==64 and cleared:break
        await get_tree().physics_frame
    if errors or loaded!=[61] or retired.size()!=64 or game.persistent_id(0)!=actor:return false
    if progress.objective_target("return")!=actor or progress.reference_identity("owner")!=actor or progress.objective_slot("return")!=0:return false
    print("STORY RETIREMENTS ",lost.size()," cleared ",cleared," restored actor ",progress.reference_identity("owner"))
    if lost.size()!=80 or cleared!=[original] or story.reference_identity("supply")!=0:return false
    for key in lost:
        if lost[key]!=issued[key.to_int()] or story.objective_target(key)!=0 or story.advance_objective(key,1):return false
    for pair in retired:
        if pair[0]!=issued[pair[1]]:return false
    for key in distinct:
        if game.resolve_id(key)!=-1:return false
    # The allocator is free to choose any slot after the reload.
    for index in 64:
        var ids:=batch(game,"medkit")
        if ids.size()!=64:return false
        for slot in ids:
            if not issued.has(slot):continue
            var old:int=issued[slot]
            var fresh:=game.persistent_id(slot)
            for frame in 90:
                if game.objects.get(slot,{}).get("identity")==fresh:break
                await get_tree().process_frame
            var row:=game.alife_record(slot)
            print("SLOT REISSUE ",slot," old ",old," new ",fresh," retired ",retired.size())
            var quest:String=lost.keys().front()
            if story.advance_target_objective(quest,1,fresh) or story.set_objective_target(quest,old) or story.bind_reference("supply",old):return false
            if game.execute_for_resident(old,"return gre_id"):return false
            if not story.set_objective_target(quest,fresh) or not story.advance_target_objective(quest,1,fresh):return false
            var replies:={}
            game.reply.connect(func(token,response):replies[token]=response)
            var ticket:=game.execute_for_resident(fresh,"return gre_key..':'..gre_id")
            if not ticket:return false
            for frame in 120:
                if replies.has(ticket):break
                await get_tree().process_frame
            print("STORY REBIND ",story.objective_state(quest)," Lua ",replies.get(ticket))
            if replies.get(ticket,{}).get("text")!="%016x:%d"%[fresh,slot] or story.objective_target(quest)!=0:return false
            return fresh>0 and not distinct.has(fresh) and game.resolve_id(old)==-1 and not game.watch_resident(old) and game.resolve_id(fresh)==slot and game.objects.get(slot,{}).get("section")=="medkit" and row.get("identity")==fresh
        await get_tree().physics_frame
    return false
