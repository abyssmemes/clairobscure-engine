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
    const MAGIC := 0x31505247 # GRP1
    const MAX_REGIONS := 65536
    const MAX_PAGE := 64*1024*1024
    const MAX_TOTAL := 512*1024*1024
    const MAX_DESCRIPTOR := 16384

    static func write(path:String, tag:String, entries:Dictionary) -> String:
        if entries.is_empty() or entries.size()>MAX_REGIONS:return ""
        var file:=FileAccess.open(path,FileAccess.WRITE)
        if not file:return ""
        file.store_32(MAGIC)
        file.store_buffer(tag.to_ascii_buffer())
        file.store_32(entries.size())
        var total:=0
        for key in entries:
            var entry:Dictionary=entries[key]
            var raw:PackedByteArray=entry.objects
            var descriptor:=var_to_bytes([key,entry.path])
            total+=raw.size()+descriptor.size()
            if descriptor.size()>MAX_DESCRIPTOR or raw.is_empty() or raw.size()>MAX_PAGE or total>MAX_TOTAL:return ""
            var blob:=raw.compress(FileAccess.COMPRESSION_ZSTD)
            if blob.is_empty():return ""
            # Equal lengths mean a raw page, including incompressible data.
            if blob.size()>=raw.size():blob=raw
            if not file.store_32(descriptor.size()) or not file.store_32(raw.size()) or not file.store_32(blob.size()):return ""
            if not file.store_buffer(descriptor) or not file.store_buffer(blob):return ""
        file.flush()
        if file.get_error()!=OK:return ""
        file.close()
        return FileAccess.get_sha256(path)

    static func read(path:String, tag:String, digest:String) -> Dictionary:
        if digest.length()!=64 or not FileAccess.file_exists(path):return {}
        var file:=FileAccess.open(path,FileAccess.READ)
        if not file or file.get_length()<25 or file.get_length()>25+MAX_REGIONS*12+MAX_TOTAL:return {}
        if file.get_32()!=MAGIC or file.get_buffer(17)!=tag.to_ascii_buffer():return {}
        var count:=file.get_32()
        if count<1 or count>MAX_REGIONS or FileAccess.get_sha256(path)!=digest:return {}
        var total:=0
        var entries:={}
        for i in count:
            if file.get_length()-file.get_position()<12:return {}
            var size:=file.get_32()
            var raw_size:=file.get_32()
            var packed_size:=file.get_32()
            total+=raw_size+size
            if total>MAX_TOTAL or size<1 or size>MAX_DESCRIPTOR or raw_size<1 or raw_size>MAX_PAGE or packed_size<1 or packed_size>raw_size:return {}
            if size+packed_size>file.get_length()-file.get_position():return {}
            var info:Variant=bytes_to_var(file.get_buffer(size))
            if not info is Array or info.size()!=2 or not info[0] is StringName or not info[1] is String or entries.has(info[0]):return {}
            var bytes:=file.get_buffer(packed_size)
            if bytes.size()!=packed_size:return {}
            if packed_size<raw_size:bytes=bytes.decompress(raw_size,FileAccess.COMPRESSION_ZSTD)
            if bytes.size()!=raw_size:return {}
            entries[info[0]]={"region":info[0],"path":info[1],"objects":bytes}
        if file.get_position()!=file.get_length():return {}
        return {"version":2,"entries":entries}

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
    saved.regions=pages
    return _paired(saved)

func _close_writer(committed:bool):
    if _writer:
        _writer.wait_to_finish()
        _writer=null
    var obsolete:=_old_archive if committed else _writing_path
    if not obsolete.is_empty() and FileAccess.file_exists(obsolete):
        DirAccess.remove_absolute(obsolete)
    _old_archive=""
    _writing_path=""

func _ready():
    if not world:
        world = get_parent() as GammaR4World
    if world:
        world.reply.connect(_reply)
        world.stopped.connect(_release)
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

func _release():
    if is_busy():
        _finish("Session closed")

func _exit_tree():
    _release()

func _finish(reason: String):
    var slot := _slot
    var loading := _phase in ["restored","binding"]
    _close_writer(false)
    _waiting.clear()
    _remaining.clear()
    _slot = -1
    _phase = ""
    _token = 0
    _snapshot = {}
    if is_instance_valid(world) and world.get_meta(&"gre_save_owner",0)==get_instance_id():
        world.remove_meta(&"gre_save_owner")
    set_process(false)
    if _boot:
        _boot = false
        if is_instance_valid(world):
            world._end_resume(slot,reason)
    if not reason.is_empty():
        operation_failed.emit(slot,reason)
    elif loading:
        world_loaded.emit(slot)
    else:
        world_saved.emit(slot)

func save_world(slot: int) -> bool:
    return _begin(slot,false)

func load_world(slot: int) -> bool:
    if is_instance_valid(world) and world.in_menu():
        return _load_from_menu(slot)
    return _begin(slot,true)

func _prefix(slot:int) -> String:
    return "gre_"+(OS.get_user_data_dir()+"/"+progress.campaign).sha256_text().left(16)+"_%02d_"%slot

func _paired(saved:Dictionary) -> bool:
    var tag:String=saved.get("world_tag","")
    if tag.length()!=17 or not tag.is_valid_hex_number(false) or tag.left(1) not in ["0","1"] or is_instance_valid(progress.patrol)==saved.patrol.is_empty():return false
    if saved.has("region_sha256") and (not saved.region_sha256 is String or saved.region_sha256.length()!=64 or not is_instance_valid(world) or not is_instance_valid(world._world_root)):return false
    if not saved.has("regions"):return true
    return saved.regions is Dictionary and is_instance_valid(world) and is_instance_valid(world._world_root) and world._world_root.can_restore_regions(saved.regions)

## Local manifests for the slot picker. Verify native data only for the chosen slot.
func checkpoint_slots() -> PackedInt32Array:
    var slots:=PackedInt32Array()
    if is_instance_valid(progress):
        for number in 100:
            if _paired(progress._read_slot(number)):slots.append(number)
    return slots

func _load_from_menu(slot:int) -> bool:
    if is_busy() or world.has_meta(&"gre_save_owner") or not is_instance_valid(progress) or progress._path(slot).is_empty():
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
    _boot=true
    _phase="starting"
    _deadline=Time.get_ticks_msec()+90000
    world.set_meta(&"gre_save_owner",get_instance_id())
    set_process(true)
    if world._start_checkpoint(self,basename):return true
    _boot=false
    _finish("Checkpoint launch refused")
    return false

func _begin(slot: int, loading: bool) -> bool:
    if not is_instance_valid(world) or world.is_game_paused() or world._leaving or world.current.is_empty() or world.has_meta(&"gre_save_owner") or not is_instance_valid(progress) or progress._path(slot).is_empty():
        operation_failed.emit(slot,"World busy or configuration invalid")
        return false
    if not world._trading.is_empty():
        operation_failed.emit(slot,"Wait for pending trades")
        return false
    if not world._placement_replies.is_empty() or world._placement_cursor<world._placements.size():
        operation_failed.emit(slot,"Wait for pending placements")
        return false
    var nodes := world._squad_nodes()
    for path in nodes:
        if nodes[path].is_busy():
            operation_failed.emit(slot,"Wait for squad command")
            return false
    var old := progress._read_slot(slot)
    var prev: String = old.get("world_tag","")
    var prefix := _prefix(slot)
    if loading and not _paired(old):
        operation_failed.emit(slot,"Incompatible or missing paired checkpoint")
        return false
    if loading and not _read_regions(slot,old):
        operation_failed.emit(slot,"Region checkpoint missing, altered or incompatible")
        return false
    _slot = slot
    world.set_meta(&"gre_save_owner",get_instance_id())
    _deadline = Time.get_ticks_msec()+45000
    set_process(true)
    if loading:
        _snapshot = old
        _tag = prev
        _name = prefix+prev.left(1)
        return _send("verify",_resolve())
    # Commands may sit in the service queue for several physics steps.
    # Do not freeze any authored state until the native writer closes.
    _snapshot = {"campaign":progress.campaign}
    _tag = ("1" if prev.begins_with("0") else "0")+Crypto.new().generate_random_bytes(8).hex_encode()
    if prev.left(1) in ["0","1"] and old.has("region_sha256"):
        _old_archive=_archive_path(slot,prev)
    _name = prefix+_tag.left(1)
    return _send("prepare",_resolve())

func _capture_step(basename:String, tick:int, frame:int):
    if not is_busy() or _phase not in ["save","saved"] or basename!=_name or _snapshot.has("world_tick"):return
    var ticket:=_tag
    checkpoint_capturing.emit(_slot,tick,frame)
    if not is_busy() or ticket!=_tag:return
    if not is_instance_valid(progress) or progress.campaign!=_snapshot.campaign or not is_instance_valid(world):
        _finish("Campaign changed during save")
        return
    if not world._trading.is_empty() or not world._placement_replies.is_empty() or world._placement_cursor<world._placements.size():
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
    captured.markers=world._marker_snapshot()
    captured.squads=squads
    if is_instance_valid(world._world_root):
        var regions:=world._world_root.snapshot_region_pages()
        if regions.is_empty():
            _finish("Invalid region state or duplicate region ID")
            return
        if not regions.entries.is_empty():
            _writing_path=_archive_path(_slot,_tag)
            _writer=Thread.new()
            if _writer.start(RegionArchive.write.bind(_writing_path,_tag,regions.entries))!=OK:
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
    _send("save","""
local actor=level.object_by_id(0)
if not actor or not actor:alive() or game.get_saves_lock_status() then error('Saving unavailable') end
xr_logic.pstor_store(actor,'gre_checkpoint','%s')
get_console():execute('save %s')
return 'queued'
"""%[_tag,_name])

func _send(phase: String, code: String) -> bool:
    _phase = phase
    _token = world.execute_lua(code)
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
        _send("restored","local actor=level.object_by_id(0) return actor and db.actor and xr_logic.pstor_retrieve(actor,'gre_checkpoint') or 'pending'")

func _reply(token: int, response: Dictionary):
    if not is_busy() or token!=_token:
        return
    _token = 0
    if response.status or not is_instance_valid(progress) or progress.campaign!=_snapshot.campaign:
        _finish("World operation failed: "+str(response.text))
        return
    _next = Time.get_ticks_msec()+150
    match _phase:
        "verify","prepare":
            _native_path = str(response.text).replace("\\","/")
            if not _native_path.is_absolute_path() or _native_path.get_file()!=_name+".scop":
                _finish("Invalid X-Ray save path")
                return
            _previous_hash = FileAccess.get_sha256(_native_path) if FileAccess.file_exists(_native_path) else ""
            if _phase=="prepare":
                _queue_native_save()
                return
            if _previous_hash.is_empty() or _previous_hash!=_snapshot.get("world_sha256",""):
                _finish("Native checkpoint missing or altered")
                return
            _send("load","""
local name='%s'
if not valid_saved_game(name) then error('Missing or damaged native save') end
local actor=level.object_by_id(0)
if actor then xr_logic.pstor_store(actor,'gre_checkpoint','pending') end
get_console():execute('load '..name)
return 'queued'
"""%_name)
        "save":
            _phase = "saved"
        "load":
            _phase = "restored"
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
            if response.text==_tag:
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
