extends Area3D
class_name GammaHazard3D

## Continuous character exposure. Attach CollisionShape3D children and set the
## collision mask to the character motion layer. Rates are raw hit power/s.
@export var affect_player:=true:
    set(value):
        affect_player=value
        _refresh()
@export var affect_npcs:=true:
    set(value):
        affect_npcs=value
        _refresh()
@export var enabled:=true:
    set(value):
        enabled=value
        _refresh()
@export_range(0,10,0.001) var radiation:=0.0:
    set(value):
        if not is_finite(value):return
        radiation=clampf(value,0,10)
        _refresh()
@export_range(0,10,0.001) var telepathy:=0.0:
    set(value):
        if not is_finite(value):return
        telepathy=clampf(value,0,10)
        _refresh()
@export_range(0,10,0.001) var burn:=0.0:
    set(value):
        if not is_finite(value):return
        burn=clampf(value,0,10)
        _refresh()
@export_range(0,10,0.001) var chemical_burn:=0.0:
    set(value):
        if not is_finite(value):return
        chemical_burn=clampf(value,0,10)
        _refresh()

var _characters:Dictionary={}

func _init():
    collision_layer=0
    collision_mask=4
    monitorable=false
    body_entered.connect(_enter_body)
    body_exited.connect(_leave_body)

func set_exposure(rates:Vector4) -> bool:
    if not rates.is_finite():return false
    for i in 4:
        if rates[i]<0.0 or rates[i]>10.0:return false
    radiation=rates.x
    telepathy=rates.y
    burn=rates.z
    chemical_burn=rates.w
    return true

func exposure() -> Vector4:
    return Vector4(radiation,telepathy,burn,chemical_burn) if enabled else Vector4.ZERO

func _enter_body(body:Node3D):
    if not body is CharacterBody3D:return
    var id:int=body.get_meta(&"alife_id",-1)
    if id>=0 and id<65535:
        _characters[body.get_instance_id()]=weakref(body)
        _publish(body,exposure())

func _leave_body(body:Node3D):
    if is_instance_valid(body) and _characters.erase(body.get_instance_id()):
        _publish(body,Vector4.ZERO)

func _exit_tree():
    _refresh(true)
    _characters.clear()

func _refresh(clear:bool=false):
    if not is_inside_tree():return
    for id in _characters.keys():
        var body:=_characters[id].get_ref() as CharacterBody3D
        if not body or body.is_queued_for_deletion():
            _characters.erase(id)
        else:
            _publish(body,Vector4.ZERO if clear else exposure())

# Recompute only on contact or parameter changes. Keep each source
# separate so removing a saturated contribution restores the correct sum.
func _publish(body:Node3D,rates:Vector4):
    if not (affect_player if body.get_meta(&"alife_id",-1)==0 else affect_npcs):
        rates=Vector4.ZERO
    var sources:Dictionary=body.get_meta(&"gamma_area_sources",{})
    if rates==Vector4.ZERO:
        sources.erase(get_instance_id())
    else:
        sources[get_instance_id()]=rates
    if sources.is_empty():
        if body.has_meta(&"gamma_area_sources"):body.remove_meta(&"gamma_area_sources")
        if body.has_meta(&"gamma_area_rates"):body.remove_meta(&"gamma_area_rates")
        return
    var total:=Vector4.ZERO
    for v:Vector4 in sources.values():total+=v
    body.set_meta(&"gamma_area_sources",sources)
    body.set_meta(&"gamma_area_rates",total.clampf(0.0,10.0))
