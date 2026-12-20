extends Node
class_name GammaProgress

## One campaign per node. Slot data belongs to the project, not to an X-Ray save.
@export var campaign := "main"
@export var patrol: GammaDistrictPatrol
## Paired checkpoints set this automatically. Bind explicitly for separate story graphs.
@export var world: GammaR4World:
    set(value):
        if is_instance_valid(world) and world.simulation_advanced.is_connected(_check_links):
            world.simulation_advanced.disconnect(_check_links)
        world=value
        if is_instance_valid(world):
            world.simulation_advanced.connect(_check_links)
signal encounter_recorded(character: String, topic: String, count: int, choice: int, trust: int)
signal memory_removed(character: String, topic: String)
signal flag_changed(key: String, value: bool)
signal counter_changed(key: String, value: int)
signal objective_updated(key: String, progress: int, goal: int)
signal objective_completed(key: String)
signal objective_failed(key: String)
signal objective_target_lost(key: String, identity: int)
signal reference_lost(key: String, identity: int)
signal checkpoint_saved(slot: int)
signal checkpoint_loaded(slot: int)
signal checkpoint_failed(slot: int, reason: String)
var _flags := {}
var _counters := {}
var _objectives := {}
# Zero marks an active objective awaiting explicit reassignment after target loss.
var _targets := {}
var _references := {}
var _links: Array[String] = []
var _cursor := 0
const LINKS_PER_STEP := 16
var _memory := {}
var _entries := 0
const MEMORY_LIMIT := 1024
const LIMIT := 2147483647
const MAX_BYTES := 1048576

## Clear the running campaign without deleting a checkpoint.
func reset_campaign():
    _flags.clear()
    _counters.clear()
    _objectives.clear()
    _targets.clear()
    _references.clear()
    _links.clear()
    _cursor=0
    _memory.clear()
    _entries=0

func _valid(key: String) -> bool:
    return not key.is_empty() and key.length()<=128

func flag(key: String) -> bool:
    return _flags.get(key,false)

func set_flag(key: String, value: bool) -> bool:
    if not _valid(key):
        return false
    if flag(key)!=value:
        _flags[key] = value
        flag_changed.emit(key,value)
    return true

func counter(key: String) -> int:
    return _counters.get(key,0)

func add_to_counter(key: String, amount: int) -> bool:
    if not _valid(key) or amount< -LIMIT or amount>LIMIT:
        return false
    var next := counter(key)+amount
    if next< -LIMIT or next>LIMIT:
        return false
    if amount:
        _counters[key] = next
        counter_changed.emit(key,next)
    return true

func start_objective(key: String, goal: int) -> bool:
    return _start(key,goal,0)

func start_target_objective(key: String, goal: int, identity: int) -> bool:
    return _resolve(identity)>=0 and _start(key,goal,identity)

func _start(key: String, goal: int, identity:int) -> bool:
    if not _valid(key) or goal<=0 or goal>LIMIT or _objectives.has(key):
        return false
    if identity:
        _targets[key]=identity
        _links.append("q"+key)
    _objectives[key] = Vector3i(0,goal,1)
    objective_updated.emit(key,0,goal)
    return true

## 0 unavailable, 1 active, 2 completed, 3 failed.
func objective_state(key: String) -> int:
    return _objectives.get(key,Vector3i.ZERO).z

func objective_progress(key: String) -> int:
    return _objectives.get(key,Vector3i.ZERO).x

func advance_objective(key: String, amount: int) -> bool:
    return not _targets.has(key) and _advance(key,amount)

func advance_target_objective(key: String, amount: int, identity: int) -> bool:
    return identity==objective_target(key) and _resolve(identity)>=0 and _advance(key,amount)

func _advance(key: String, amount: int) -> bool:
    if objective_state(key)!=1 or amount<=0 or amount>LIMIT:
        return false
    var row: Vector3i = _objectives[key]
    row.x = mini(row.x+amount,row.y)
    if row.x==row.y:
        row.z = 2
        _drop_target(key)
    _objectives[key] = row
    objective_updated.emit(key,row.x,row.y)
    if row.z==2 and objective_state(key)==2:
        objective_completed.emit(key)
    return true

func fail_objective(key: String) -> bool:
    if objective_state(key)!=1:
        return false
    var row: Vector3i = _objectives[key]
    row.z = 3
    _drop_target(key)
    _objectives[key] = row
    objective_failed.emit(key)
    return true

func _path(slot: int) -> String:
    if slot<0 or slot>99 or not campaign.is_valid_ascii_identifier() or campaign.length()>48:
        return ""
    return "user://gre_%s_%02d.sav"%[campaign,slot]

func has_checkpoint(slot: int) -> bool:
    var file := _path(slot)
    return not file.is_empty() and FileAccess.file_exists(file)

func _error(slot: int, reason: String) -> bool:
    checkpoint_failed.emit(slot,reason)
    return false

func _checksum(data: PackedByteArray) -> PackedByteArray:
    var hash := HashingContext.new()
    hash.start(HashingContext.HASH_SHA256)
    hash.update(data)
    return hash.finish()

func save_checkpoint(slot: int) -> bool:
    var path := _path(slot)
    if path.is_empty():
        return _error(slot,"Invalid campaign or slot")
    if not _targets.is_empty() or not _references.is_empty():
        return _error(slot,"Use save_world for A-Life references")
    if has_checkpoint(slot) and not _read_slot(slot).get("world_tag","").is_empty():
        return _error(slot,"Use save_world for a paired checkpoint")
    return _write_slot(slot,_snapshot(),"")

func _snapshot() -> Dictionary:
    var district := patrol.snapshot_patrol() if is_instance_valid(patrol) else PackedByteArray()
    if is_instance_valid(patrol) and district.is_empty():
        return {}
    return {"version":1,"campaign":campaign,"flags":_flags.duplicate(),"counters":_counters.duplicate(),
        "objectives":_objectives.duplicate(),"targets":_targets.duplicate(),"references":_references.duplicate(),
        "memory":_memory.duplicate(true),"patrol":district,"closed":patrol.closed if is_instance_valid(patrol) else 0}

func _write_slot(slot: int, snapshot: Dictionary, tag: String, notify:bool=true) -> bool:
    var path := _path(slot)
    if snapshot.is_empty() or path.is_empty() or snapshot.campaign!=campaign:
        return _error(slot,"Invalid progress or patrol")
    snapshot.world_tag = tag
    var data := var_to_bytes(snapshot)
    if data.size()>MAX_BYTES:
        return _error(slot,"Checkpoint too large")
    var tmp := path+".tmp"
    var file := FileAccess.open(tmp,FileAccess.WRITE)
    if not file:
        return _error(slot,"Failed to open checkpoint")
    file.store_buffer(_checksum(data))
    file.store_buffer(data)
    file.flush()
    var ok := file.get_error()==OK and file.get_length()==32+data.size()
    file.close()
    if not ok or DirAccess.rename_absolute(tmp,path)!=OK:
        DirAccess.remove_absolute(tmp)
        return _error(slot,"Failed to save checkpoint")
    if notify:checkpoint_saved.emit(slot)
    return true

func _valid_data(data: Variant) -> bool:
    if not data is Dictionary or data.get("version")!=1 or data.get("campaign")!=campaign:
        return false
    if not data.get("patrol") is PackedByteArray or not data.get("closed") is int or data.closed<0 or data.closed>3:
        return false
    if _memory_count(data.get("memory",{}))<0:
        return false
    for group in ["flags","counters","objectives"]:
        if not data.get(group) is Dictionary:
            return false
        for key in data[group]:
            if not key is String or not _valid(key):
                return false
            var value = data[group][key]
            match group:
                "flags":
                    if not value is bool:
                        return false
                "counters":
                    if not value is int or value< -LIMIT or value>LIMIT:
                        return false
                "objectives":
                    if not value is Vector3i or value.y<1 or value.x<0 or value.x>value.y or value.z<1 or value.z>3 or (value.z==2)!=(value.x==value.y):
                        return false
    for group in ["targets","references"]:
        var links = data.get(group,{})
        if not links is Dictionary or (not links.is_empty() and data.get("world_tag","")==""):
            return false
        for key in links:
            if not key is String or not _valid(key) or not links[key] is int:
                return false
            if group=="targets":
                if data.objectives.get(key,Vector3i.ZERO).z!=1:return false
                if links[key]==0:continue
            if links[key]<4294967296:return false
    return true

func _read_slot(slot: int) -> Dictionary:
    if not has_checkpoint(slot):
        return {}
    var file := FileAccess.open(_path(slot),FileAccess.READ)
    if not file or file.get_length()<=32 or file.get_length()>MAX_BYTES+32:
        return {}
    var digest := file.get_buffer(32)
    var data := file.get_buffer(file.get_length()-32)
    file.close()
    if digest!=_checksum(data):
        return {}
    var saved = bytes_to_var(data)
    if not _valid_data(saved) or not saved.get("world_tag","") is String:
        return {}
    return saved

func load_checkpoint(slot: int) -> bool:
    var saved := _read_slot(slot)
    if saved.is_empty() or not saved.get("world_tag","").is_empty():
        return _error(slot,"Invalid local checkpoint or paired world required")
    return _restore(slot,saved)

func _restore(slot: int, saved: Dictionary) -> bool:
    if is_instance_valid(patrol)==saved.patrol.is_empty():
        return _error(slot,"Different district configuration")
    if is_instance_valid(patrol):
        if not patrol.restore_patrol(saved.patrol):
            return _error(slot,"Incompatible patrol")
        patrol.closed = saved.closed
    _flags = saved.flags
    _counters = saved.counters
    _objectives = saved.objectives
    _targets = saved.get("targets",{})
    _references = saved.get("references",{})
    _links.clear()
    _cursor=0
    for key in _targets:
        if _targets[key]:_links.append("q"+key)
    for key in _references:_links.append("r"+key)
    _memory = saved.get("memory",{})
    _entries = _memory_count(_memory)
    # No replay of completion or reward events on load.
    checkpoint_loaded.emit(slot)
    return true

## Stable authored identities survive changes of the X-Ray network ID.
## Each topic stores the meeting count, last answer and cumulative trust.
func remember_encounter(character: String, topic: String, choice: int, trust_delta: int) -> bool:
    if not _valid(character) or not _valid(topic) or choice< -1 or choice>65535 or trust_delta< -1000 or trust_delta>1000:
        return false
    var topics: Dictionary = _memory.get(character,{})
    if not topics.has(topic):
        if _entries>=MEMORY_LIMIT:
            return false
        _entries+=1
    var old: Vector3i = topics.get(topic,Vector3i(0,-1,0))
    var next := Vector3i(mini(LIMIT,old.x+1),choice,clampi(old.z+trust_delta,-1000,1000))
    topics[topic] = next
    _memory[character] = topics
    encounter_recorded.emit(character,topic,next.x,next.y,next.z)
    return true

func encounter_count(character: String, topic: String) -> int:
    return _memory.get(character,{}).get(topic,Vector3i.ZERO).x

func last_choice(character: String, topic: String) -> int:
    return _memory.get(character,{}).get(topic,Vector3i(0,-1,0)).y

func trust_score(character: String, topic: String) -> int:
    return _memory.get(character,{}).get(topic,Vector3i.ZERO).z

func forget_encounter(character: String, topic: String) -> bool:
    if not _memory.has(character) or not _memory[character].erase(topic):
        return false
    _entries-=1
    if _memory[character].is_empty():
        _memory.erase(character)
    memory_removed.emit(character,topic)
    return true

func _memory_count(data: Variant) -> int:
    if not data is Dictionary:
        return -1
    var count := 0
    for key in data:
        if not key is String or not _valid(key) or not data[key] is Dictionary or data[key].is_empty():
            return -1
        for topic in data[key]:
            var row = data[key][topic]
            count+=1
            if count>MEMORY_LIMIT or not topic is String or not _valid(topic) or not row is Vector3i or row.x<1 or row.y< -1 or row.y>65535 or row.z< -1000 or row.z>1000:
                return -1
    return count

func _drop_target(key:String):
    if _targets.erase(key):_links.erase("q"+key)

func _resolve(identity:int) -> int:
    if identity<=0 or not is_instance_valid(world) or world._loading or world._resuming or world._leaving or world.in_menu():return -1
    return world.resolve_id(identity)

func objective_target(key:String) -> int:
    return _targets.get(key,0)

func objective_slot(key:String) -> int:
    return _resolve(objective_target(key))

func set_objective_target(key:String, identity:int) -> bool:
    if objective_state(key)!=1 or _resolve(identity)<0:return false
    if not objective_target(key):_links.append("q"+key)
    _targets[key]=identity
    return true

## Persistent references for custom graph or Lua rules, separate from quest names.
func bind_reference(key:String, identity:int) -> bool:
    if not _valid(key) or _resolve(identity)<0:return false
    if not _references.has(key):_links.append("r"+key)
    _references[key]=identity
    return true

func clear_reference(key:String) -> bool:
    if not _references.erase(key):return false
    _links.erase("r"+key)
    return true

func reference_identity(key:String) -> int:
    return _references.get(key,0)

func reference_slot(key:String) -> int:
    return _resolve(reference_identity(key))

# Only check on a ready simulation step. Offline records still resolve.
# Mutate before callbacks so they may safely retarget, reset or load another slot.
func _check_links(_tick:int,_frame:int,_time_ms:int):
    for i in mini(LINKS_PER_STEP,_links.size()):
        if _links.is_empty() or not is_instance_valid(world) or not world.runtime or world._loading or world._resuming or world._leaving or world.in_menu():return
        _cursor%=_links.size()
        var entry:=_links[_cursor]
        var key:=entry.substr(1)
        var quest:=entry.begins_with("q")
        var identity:=objective_target(key) if quest else reference_identity(key)
        if world.resolve_id(identity)>=0:
            _cursor+=1
            continue
        _links.remove_at(_cursor)
        if quest:
            _targets[key]=0
            objective_target_lost.emit(key,identity)
        else:
            _references.erase(key)
            reference_lost.emit(key,identity)
