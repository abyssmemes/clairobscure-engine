extends Node
class_name GammaR4Save

## Two alternating native saves per slot. The .sav manifest commits last.
@export var world: GammaR4World
@export var progress: GammaProgress
## -1 starts a fresh game. Other values resume only when a paired slot exists.
@export_range(-1,99,1) var resume_slot := -1
var _boot := false
## The native file has closed and Jolt is still on its matching step.
## Flush synchronous graph state into GammaProgress here. Wait for world_saved
## before treating the pair as durable.
signal checkpoint_capturing(slot:int, tick:int, frame:int)
signal world_saved(slot: int)
signal world_loaded(slot: int)
## Map-local positions. A level's arrival script can move the player away
## from the graph vertex stored in the checkpoint before the world is ready.
signal travel_completed(slot:int, level_name:String, graph_point:Vector3, arrival:Vector3)
var _travel:={}
var _arriving:=false
signal operation_failed(slot: int, reason: String)
var _slot := -1
var _next := 0
var _deadline := 0
var _token := 0
var _phase := ""
var _snapshot := {}
var _waiting: Array[Node] = []
var _remaining := {}
var _tag := ""
var _name := ""
var _native_path := ""
var _previous_hash := ""

# The .sav holds just the hash of this generation. Never read paths from it.
# Each page is a self-contained object table for one named scene.
class RegionArchive:
    const MAGIC := 0x32505247 # GRP2, an index of immutable, slot-local pages
    const MAX_REGIONS := 65536
    const MAX_PAGE := 64*1024*1024
    const MAX_TOTAL := 512*1024*1024
    const MAX_DESCRIPTOR := 16384
    const MAX_INDEX := 64*1024*1024

    # Written only by the worker, consumed after wait_to_finish().
    var entries:={}
    var created:=PackedStringArray()
    var obsolete:={}
    var captured:Dictionary

    static func directory(path:String) -> String:
        return path.get_basename().get_basename()+".pages"

    static func location(page:Dictionary) -> String:
        return page.directory.path_join(page.digest+".grb")

    static func checksum(bytes:PackedByteArray) -> String:
        var h:=HashingContext.new()
        if h.start(HashingContext.HASH_SHA256)!=OK or h.update(bytes)!=OK:return ""
        return h.finish().hex_encode()

    static func valid_hash(value:Variant) -> bool:
        return value is String and value.length()==64 and value.is_valid_hex_number(false) and not value.begins_with("-") and not value.begins_with("+") and value==value.to_lower()

    static func payload(page:Dictionary) -> PackedByteArray:
        var f:=FileAccess.open(location(page),FileAccess.READ)
        if not f or f.get_length()!=page.stored:return PackedByteArray()
        var bytes:=f.get_buffer(page.stored)
        if bytes.size()!=page.stored or checksum(bytes)!=page.digest:return PackedByteArray()
        return bytes

    static func unpack(page:Dictionary) -> PackedByteArray:
        var bytes:=payload(page)
        if bytes.is_empty():return bytes
        if page.raw>page.stored:bytes=bytes.decompress(page.raw,FileAccess.COMPRESSION_ZSTD)
        if bytes.size()!=page.raw or checksum(bytes)!=page.source:return PackedByteArray()
        return bytes

    static func read(path:String, tag:String, digest:String) -> Dictionary:
        if not valid_hash(digest) or not FileAccess.file_exists(path):return {}
        var file:=FileAccess.open(path,FileAccess.READ)
        if not file or file.get_length()<25 or file.get_length()>MAX_INDEX:return {}
        if file.get_32()!=MAGIC or file.get_buffer(17)!=tag.to_ascii_buffer():return {}
        var count:=file.get_32()
        if count<1 or count>MAX_REGIONS or FileAccess.get_sha256(path)!=digest:return {}
        var total:=0
        var result:={}
        for i in count:
            if file.get_length()-file.get_position()<4:return {}
            var size:=file.get_32()
            if size<1 or size>MAX_DESCRIPTOR or size>file.get_length()-file.get_position():return {}
            var info:Variant=bytes_to_var(file.get_buffer(size))
            if not info is Array or info.size()!=6 or not info[0] is StringName or not info[1] is String or result.has(info[0]):return {}
            if not info[2] is int or not info[3] is int or not valid_hash(info[4]) or not valid_hash(info[5]):return {}
            if info[2]<1 or info[2]>MAX_PAGE or info[3]<1 or info[3]>info[2]:return {}
            total+=info[2]
            if total>MAX_TOTAL:return {}
            var page:={"directory":directory(path),"raw":info[2],"stored":info[3],"digest":info[4],"source":info[5]}
            result[info[0]]={"region":info[0],"path":info[1],"page":page}
        if file.get_position()!=file.get_length():return {}
        return {"version":3,"entries":result}

    func _store(folder:String, entry:Dictionary, old:Dictionary) -> Dictionary:
        var page:Dictionary=entry.get("page",{})
        var blob:PackedByteArray
        if page.is_empty():
            var raw:PackedByteArray=entry.objects
            if raw.is_empty() or raw.size()>MAX_PAGE:return {}
            var source:=checksum(raw)
            if source.is_empty():return {}
            if old.get("source")==source and FileAccess.file_exists(location(old)):
                return old if FileAccess.get_sha256(location(old))==old.digest else {}
            blob=raw.compress(FileAccess.COMPRESSION_ZSTD)
            if blob.is_empty():return {}
            if blob.size()>=raw.size():blob=raw
            var digest:=checksum(blob)
            if digest.is_empty():return {}
            page={"directory":folder,"raw":raw.size(),"stored":blob.size(),"digest":digest,"source":source}
        elif page.directory==folder:
            return page if FileAccess.file_exists(location(page)) else {}
        else:
            # A different save slot must survive deletion of the source slot.
            blob=payload(page)
            if blob.is_empty():return {}
            page=page.duplicate()
            page.directory=folder
        var target:=location(page)
        if FileAccess.file_exists(target):
            return page if FileAccess.get_sha256(target)==page.digest else {}
        var out:=FileAccess.open(target,FileAccess.WRITE)
        if not out:return {}
        created.append(target)
        if not out.store_buffer(blob):return {}
        out.flush()
        if out.get_error()!=OK:return {}
        out.close()
        return page

    func write(path:String, tag:String, old_path:String, old_tag:String, old_hash:String) -> String:
        if captured.is_empty() or captured.size()>MAX_REGIONS:return ""
        var folder:=directory(path)
        if DirAccess.make_dir_recursive_absolute(folder)!=OK:return ""
        var previous:Dictionary={}
        if old_path and old_hash:
            previous=read(old_path,old_tag,old_hash).get("entries",{})
            for entry in previous.values():obsolete[location(entry.page)]=true
        var file:=FileAccess.open(path,FileAccess.WRITE)
        if not file:return ""
        if not file.store_32(MAGIC) or not file.store_buffer(tag.to_ascii_buffer()) or not file.store_32(captured.size()):return ""
        var total:=0
        for key in captured:
            var entry:Dictionary=captured[key]
            var page:=_store(folder,entry,previous.get(key,{}).get("page",{}))
            if page.is_empty():return ""
            total+=page.raw
            var descriptor:=var_to_bytes([key,entry.path,page.raw,page.stored,page.digest,page.source])
            if descriptor.size()>MAX_DESCRIPTOR or total>MAX_TOTAL or file.get_position()+4+descriptor.size()>MAX_INDEX:return ""
            if not file.store_32(descriptor.size()) or not file.store_buffer(descriptor):return ""
            obsolete.erase(location(page))
            entries[key]={"region":key,"path":entry.path,"page":page}
        file.flush()
        if file.get_error()!=OK:return ""
        file.close()
        return FileAccess.get_sha256(path)

    func close(committed:bool):
        if committed:
            for name in obsolete:DirAccess.remove_absolute(name)
        else:
            for name in created:DirAccess.remove_absolute(name)

var _archive:RegionArchive
var _old_tag:=""
var _old_hash:=""
var _writer:Thread
var _writing_path:=""
var _old_archive:=""

func _archive_path(slot:int,tag:String) -> String:
    return progress._path(slot)+"."+tag.left(1)+".grp"

func _read_regions(slot:int,saved:Dictionary) -> bool:
    if not saved.has("region_sha256"):return true
    if saved.has("regions") or not saved.region_sha256 is String:return false
    var pages:=RegionArchive.read(_archive_path(slot,saved.world_tag),saved.world_tag,saved.region_sha256)
    if pages.is_empty():return false
    # Validate active bodies before retiring the current world. Distant
    # regions read their immutable page on the native worker at first entry.
    # One directory enumeration keeps preflight from opening thousands of
    # files on the main thread. Only resident payloads need decoding here.
    var available:={}
    for name in DirAccess.get_files_at(RegionArchive.directory(_archive_path(slot,saved.world_tag))):
        available[name]=true
    for key in pages.entries:
        var entry:Dictionary=pages.entries[key]
        if world._world_root.get_entity(key):
            var data:=RegionArchive.unpack(entry.page)
            if data.is_empty():return false
            entry.objects=data
            entry.erase("page")
        elif not available.has(entry.page.digest+".grb"):
            return false
    saved.regions=pages
    return _paired(saved)

func _close_writer(committed:bool):
    if _writer:
        _writer.wait_to_finish()
        _writer=null
    if _archive:
        if committed and is_instance_valid(world) and is_instance_valid(world._world_root):
            world._world_root._commit_region_pages(_archive.captured,_archive.entries)
        _archive.close(committed)
        _archive=null
    _old_tag=""
    _old_hash=""
    var obsolete:=_old_archive if committed else _writing_path
    if not obsolete.is_empty() and FileAccess.file_exists(obsolete):
        DirAccess.remove_absolute(obsolete)
    _old_archive=""
    _writing_path=""

func _ready():
    if not world:
        world = get_parent() as GammaR4World
    if world:
        if progress:progress.world=world
        world.reply.connect(_reply)
        world.stopped.connect(_level_stopped)
        world.new_game_starting.connect(_new_campaign)
        if not world.start_in_menu and resume_slot>=0 and progress and progress.has_checkpoint(resume_slot):
            if not world._register_resume(self):
                operation_failed.emit(resume_slot,"Resume already configured or session started")
    set_process(false)

func _new_campaign():
    if is_instance_valid(progress):progress.reset_campaign()

func _resume():
    # A-Life has already loaded the selected file. Match its in-world tag
    # before restoring the editor nodes and delivering world_loaded.
    if _boot and _phase=="starting":
        _phase="restored"
        _next=0

func is_busy() -> bool:
    return _slot>=0

func _level_stopped():
    if _boot and _phase=="starting" and world._resume_owner==self and world.in_menu():return
    _release()

func _release():
    if is_busy():
        _finish("Session closed")

func _exit_tree():
    _release()

func _waiting_for_grip() -> bool:
    return _boot and _phase=="grip"

func _finish(reason:String,delta:float=0.0):
    var slot := _slot
    var loading := _phase in ["restored","binding","grip"]
    var grip:Dictionary=_snapshot.get("grip",{})
    var depart:=not _travel.is_empty()
    var arrived:=_arriving
    var destination:String=_snapshot.get("travel_level","")
    var point:Vector3=_snapshot.get("travel_point",Vector3.ZERO)
    var arrival:=Vector3.ZERO
    if arrived and loading and reason.is_empty():
        var index:int=world.current.get("ids",[]).find(0)
        if index<0:
            reason="Player missing in destination snapshot"
        else:
            arrival=world.current.positions[index]
    _travel={}
    _arriving=false
    _close_writer(false)
    _waiting.clear()
    _remaining.clear()
    _slot = -1
    _phase = ""
    _token = 0
    _snapshot = {}
    set_process(false)
    if _boot:
        _boot = false
        if is_instance_valid(world):
            reason=world._end_resume(slot,reason,grip,delta)
    if is_instance_valid(world) and world.get_meta(&"gre_save_owner",0)==get_instance_id():
        world.remove_meta(&"gre_save_owner")
    if not reason.is_empty():
        operation_failed.emit(slot,reason)
    elif loading:
        world_loaded.emit(slot)
        if arrived:travel_completed.emit(slot,destination,point,arrival)
    elif depart:
        # Claim the load gate before delivering a callback that might start another save.
        if _load_checkpoint(slot,true):world_saved.emit(slot)
    else:
        world_saved.emit(slot)

func save_world(slot: int) -> bool:
    return _begin(slot,false)

## Writes the arrival into the requested paired slot. No change to the source
## level until the new native file, graph manifest and region pages are durable.
func travel_world(slot:int, level_name:String, position:Vector3, radius:float=50.0) -> bool:
    if not level_name.is_valid_ascii_identifier() or level_name.length()>63 or not position.is_finite() or not is_finite(radius) or radius<=0 or radius>1000:
        operation_failed.emit(slot,"Invalid travel destination")
        return false
    return _begin(slot,false,{"level":level_name,"position":position,"radius":radius})

func load_world(slot: int) -> bool:
    if is_instance_valid(world) and world.in_menu():
        return _load_checkpoint(slot)
    return _begin(slot,true)

func _prefix(slot:int) -> String:
    return "gre_"+(OS.get_user_data_dir()+"/"+progress.campaign).sha256_text().left(16)+"_%02d_"%slot

func _paired(saved:Dictionary) -> bool:
    var tag:String=saved.get("world_tag","")
    if tag.length()!=17 or not tag.is_valid_hex_number(false) or tag.left(1) not in ["0","1"] or is_instance_valid(progress.patrol)==saved.patrol.is_empty():return false
    if saved.has("region_sha256") and (not saved.region_sha256 is String or saved.region_sha256.length()!=64 or not is_instance_valid(world) or not is_instance_valid(world._world_root)):return false
    if saved.has("grip"):
        var grip=saved.grip
        if not grip is Dictionary or saved.has("travel_level"):return false
        for key in ["actor","target"]:
            if not grip.get(key) is int or grip[key]<4294967296:return false
        if grip.actor==grip.target or not grip.get("bone") is int or grip.bone< -1 or grip.bone>=65535:return false
        if not grip.get("manual") is bool or not is_instance_valid(world) or not world._can_restore_grip(grip):return false
    if saved.has("travel_level"):
        if not saved.travel_level is String or not saved.travel_level.is_valid_ascii_identifier() or saved.travel_level.length()>63:return false
        if not saved.get("travel_point") is Vector3 or not saved.travel_point.is_finite():return false
        if not saved.get("travel_actor") is int or saved.travel_actor<4294967296:return false
    if not saved.has("regions"):return true
    return saved.regions is Dictionary and is_instance_valid(world) and is_instance_valid(world._world_root) and world._world_root.can_restore_regions(saved.regions)

## Local manifests for the slot picker. Verify native data only for the chosen slot.
func checkpoint_slots() -> PackedInt32Array:
    var slots:=PackedInt32Array()
    if is_instance_valid(progress):
        for number in 100:
            if _paired(progress._read_slot(number)):slots.append(number)
    return slots

func _load_checkpoint(slot:int, arriving:bool=false) -> bool:
    if is_busy() or not world.runtime or world.has_meta(&"gre_save_owner") or not is_instance_valid(progress) or progress._path(slot).is_empty():
        operation_failed.emit(slot,"Invalid checkpoint request")
        return false
    var saved:=progress._read_slot(slot)
    if not _paired(saved):
        operation_failed.emit(slot,"Incompatible or missing paired checkpoint")
        return false
    if not _read_regions(slot,saved):
        operation_failed.emit(slot,"Region checkpoint missing, altered or incompatible")
        return false
    var tag:String=saved.world_tag
    var basename:=_prefix(slot)+tag.left(1)
    var path:String=world.runtime._checkpoint_path(basename)
    if not path.is_absolute_path() or path.get_file()!=basename+".scop" or not FileAccess.file_exists(path):
        operation_failed.emit(slot,"Missing or incompatible native checkpoint")
        return false
    var digest:=FileAccess.get_sha256(path)
    if digest.is_empty() or digest!=saved.get("world_sha256",""):
        operation_failed.emit(slot,"Native checkpoint missing or altered")
        return false
    _slot=slot
    _tag=tag
    _snapshot=saved
    _arriving=arriving
    _boot=true
    _phase="starting"
    _deadline=Time.get_ticks_msec()+90000
    world.set_meta(&"gre_save_owner",get_instance_id())
    set_process(true)
    if world._start_checkpoint(self,basename):return true
    _boot=false
    _finish("Checkpoint launch refused")
    return false

func _begin(slot: int, loading: bool, destination:Dictionary={}) -> bool:
    if not is_instance_valid(world) or world.is_game_paused() or world._leaving or world.current.is_empty() or world.has_meta(&"gre_save_owner") or not is_instance_valid(progress) or progress._path(slot).is_empty():
        operation_failed.emit(slot,"World busy or configuration invalid")
        return false
    if not world._inventory_writes.is_empty():
        operation_failed.emit(slot,"Wait for pending inventory commands")
        return false
    if not world._placement_replies.is_empty() or world._placement_cursor<world._placements.size():
        operation_failed.emit(slot,"Wait for pending placements")
        return false
    var nodes := world._squad_nodes()
    for path in nodes:
        if nodes[path].is_busy():
            operation_failed.emit(slot,"Wait for squad command")
            return false
    if loading:return _load_checkpoint(slot)
    if not destination.is_empty() and (world._resuming or world.is_loading() or not world.runtime or not world.last_step.get("ready",false)):
        operation_failed.emit(slot,"World is not ready for travel")
        return false
    _travel=destination
    var old := progress._read_slot(slot)
    var prev: String = old.get("world_tag","")
    var prefix := _prefix(slot)
    _slot = slot
    world.set_meta(&"gre_save_owner",get_instance_id())
    _deadline = Time.get_ticks_msec()+45000
    set_process(true)
    # Commands may sit in the service queue for several physics steps.
    # Do not freeze any authored state until the native writer closes.
    _snapshot = {"campaign":progress.campaign}
    _tag = ("1" if prev.begins_with("0") else "0")+Crypto.new().generate_random_bytes(8).hex_encode()
    if prev.left(1) in ["0","1"] and old.has("region_sha256"):
        _old_archive=_archive_path(slot,prev)
        _old_tag=prev
        if old.region_sha256 is String:_old_hash=old.region_sha256
    _name = prefix+_tag.left(1)
    return _send("prepare",_resolve())

func _capture_step(basename:String, tick:int, frame:int):
    if not is_busy() or _phase not in ["save","saved"] or basename!=_name or _snapshot.has("world_tick"):return
    var ticket:=_tag
    # Snapshot the physical attachment before a graph can release it.
    # Cross-level travel leaves world props on the source map.
    var grip:={}
    if _travel.is_empty() and world.held_body()>=0:
        grip=world._capture_grip()
        if grip.is_empty():
            _finish("Cannot identify held body at checkpoint")
            return
    checkpoint_capturing.emit(_slot,tick,frame)
    if not is_busy() or ticket!=_tag:return
    if not is_instance_valid(progress) or progress.campaign!=_snapshot.campaign or not is_instance_valid(world):
        _finish("Campaign changed during save")
        return
    if not world._inventory_writes.is_empty() or not world._placement_replies.is_empty() or world._placement_cursor<world._placements.size():
        _finish("Pending world operation at checkpoint")
        return
    var squads:={}
    var nodes:=world._squad_nodes()
    for path in nodes:
        if nodes[path].is_busy():
            _finish("Pending squad command at checkpoint")
            return
        squads[path]=nodes[path]._snapshot()
    var captured:=progress._snapshot()
    if captured.is_empty():
        _finish("Patrol not initialized")
        return
    if not grip.is_empty():captured.grip=grip
    captured.markers=world._marker_snapshot()
    captured.squads=squads
    if is_instance_valid(world._world_root):
        var regions:=world._world_root.checkpoint_region_pages()
        if regions.is_empty():
            _finish("Invalid region state or duplicate region ID")
            return
        if not regions.entries.is_empty():
            _writing_path=_archive_path(_slot,_tag)
            _archive=RegionArchive.new()
            _archive.captured=regions.entries
            _writer=Thread.new()
            if _writer.start(_archive.write.bind(_writing_path,_tag,_old_archive,_old_tag,_old_hash))!=OK:
                _writer=null
                _finish("Cannot start region writer")
                return
        else:
            captured.regions=regions
    captured.world_tick=tick
    captured.world_frame=frame
    _snapshot=captured

func _resolve() -> String:
    return "return getFS():update_path('$game_saves$','%s.scop')"%_name

func _queue_native_save():
    if not _travel.is_empty():
        _phase="save"
        _token=world.runtime._travel_checkpoint(_name,_tag,_travel.level,_travel.position,_travel.radius)
        if not _token:_finish("Travel queue unavailable")
        return
    _send("save","""
local actor=level.object_by_id(0)
if not actor or not actor:alive() or game.get_saves_lock_status() then error('Saving unavailable') end
xr_logic.pstor_store(actor,'gre_checkpoint','%s')
get_console():execute('save %s')
return 'queued'
"""%[_tag,_name])

func _send(phase: String, code: String) -> bool:
    _phase = phase
    _token = world._service_lua(code)
    if not _token:
        _finish("Native queue unavailable")
        return false
    return true

func _process(_delta: float):
    if Time.get_ticks_msec()>_deadline or not is_instance_valid(progress) or not is_instance_valid(world):
        _finish("Session unavailable or timed out")
        return
    if _writer:
        if _writer.is_alive():return
        var digest:Variant=_writer.wait_to_finish()
        _writer=null
        if not digest is String or digest.length()!=64:
            _finish("Failed to write region checkpoint")
            return
        _snapshot.region_sha256=digest
    if _phase=="binding":
        _bind_squads()
        return
    if _token or Time.get_ticks_msec()<_next:
        return
    if _phase=="saved" and _snapshot.has("world_tick"):
        _send("saved","return valid_saved_game('%s')"%_name)
    elif _phase=="restored":
        _send("restored","local a=level.object_by_id(0) local tag=a and db.actor and xr_logic.pstor_retrieve(a,'gre_checkpoint') return tag and tag..'/'..level.name() or 'pending'")

func _reply(token: int, response: Dictionary):
    if not is_busy() or token!=_token:
        return
    _token = 0
    if response.status or not is_instance_valid(progress) or progress.campaign!=_snapshot.campaign:
        _finish("World operation failed: "+str(response.text))
        return
    _next = Time.get_ticks_msec()+150
    match _phase:
        "prepare":
            _native_path = str(response.text).replace("\\","/")
            if not _native_path.is_absolute_path() or _native_path.get_file()!=_name+".scop":
                _finish("Invalid X-Ray save path")
                return
            _previous_hash = FileAccess.get_sha256(_native_path) if FileAccess.file_exists(_native_path) else ""
            _queue_native_save()
        "save":
            if not _travel.is_empty():
                if not _snapshot.has("world_tick") or response.text!=_travel.level or not response.position.is_finite():
                    _finish("Missing travel checkpoint receipt")
                    return
                _snapshot.travel_level=response.text
                _snapshot.travel_point=response.position
                _snapshot.travel_actor=world.persistent_id(0)
            _phase = "saved"
        "saved":
            if response.text=="true":
                var digest := FileAccess.get_sha256(_native_path)
                if digest.is_empty() or digest==_previous_hash:
                    return
                _snapshot.world_sha256 = digest
                var ok := progress._write_slot(_slot,_snapshot,_tag,false)
                if ok:
                    _close_writer(true)
                    progress.checkpoint_saved.emit(_slot)
                if is_busy():_finish("" if ok else "Failed to commit checkpoint")
        "restored":
            if response.text.begins_with(_tag+"/"):
                if _snapshot.has("travel_level") and (response.text!=_tag+"/"+_snapshot.travel_level or world.persistent_id(0)!=_snapshot.travel_actor):
                    _finish("Destination level or actor does not match the checkpoint")
                    return
                if not _paired(_snapshot):
                    _finish("World configuration changed while loading")
                    return
                if is_instance_valid(world._world_root):
                    if not _snapshot.has("regions"):world._world_root.reset_regions()
                    elif not world._world_root.restore_regions(_snapshot.regions):
                        _finish("Failed to restore world regions")
                        return
                var ok := progress._restore(_slot,_snapshot)
                if ok and _snapshot.get("markers") is Dictionary:
                    world._restore_markers(_snapshot.markers)
                if not ok:
                    _finish("Failed to restore checkpoint")
                    return
                _phase = "binding"
                _remaining = world._squad_nodes()
                _bind_squads()
            elif response.text!="pending":
                _finish("World and progress revisions differ")

# Keep the input/save gate closed until the simulation replies. Do not flood
# the 32-command queue when loading a level populated by many authored squads.
func _bind_squads():
    for i in range(_waiting.size()-1,-1,-1):
        var pending = _waiting[i]
        if not is_instance_valid(pending) or not pending.is_inside_tree():
            _finish("Squad node removed during load")
            return
        if not pending.is_busy():
            if pending._restore_error!="":
                _finish(pending._restore_error)
                return
            _waiting.remove_at(i)
    if _remaining.is_empty() and _waiting.is_empty():
        if _snapshot.has("grip"):
            _phase="grip"
            return
        _finish("")
        return
    if _waiting.size()>=4:
        return
    var saved = _snapshot.get("squads",{})
    if not saved is Dictionary:
        _finish("Invalid squad data")
        return
    for path in _remaining.keys():
        if _waiting.size()>=4:
            break
        var node = _remaining[path]
        _remaining.erase(path)
        var entry = saved.get(path,{})
        if not is_instance_valid(node) or not node.is_inside_tree() or not entry is Dictionary:
            _finish("Invalid squad binding")
            return
        node._rebind(entry)
        _waiting.append(node)
