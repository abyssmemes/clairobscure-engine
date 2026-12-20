extends Node
class_name GammaR4Gameplay

## Typed gameplay commands. Each request is executed by xrGame on the simulation thread.
const World = preload("res://addons/gamma_core/r4_world.gd")
@export var world: World
signal player_status(token: int, health: float, stamina: float, satiety: float, radiation: float, money: int, alive: bool)
signal item_checked(token: int, section: String, found: bool, item_id: int)
signal item_given(token: int, section: String, item_id: int)
signal wallet_changed(token: int, balance: int)
signal time_received(token: int, hours: int, minutes: int, time_factor: float)
signal npc_received(token: int, id: int, community: String, goodwill: int, alive: bool)
signal inventory_page(token: int, owner_id: int, total: int, first: int, ids: PackedInt32Array, sections: PackedStringArray)
signal item_details(token: int, item_id: int, owner_id: int, section: String, condition: float, price: int, weight: float, quest: bool)
signal weapon_state(token: int, weapon_id: int, loaded: int, capacity: int, ammo_type: int, condition: float)
signal equipment_changed(token: int, slot: int, item_id: int)
signal trade_completed(token: int, item_id: int, recipient: int)
signal trade_submitted(token: int, item_id: int, recipient: int, player_money: int, npc_money: int)
signal faction_status(token: int, community: String, goodwill: int)
signal npc_behavior(token: int, id: int, talk: bool, trade: bool, vision: bool, enemy: int, sees_player: bool)
signal faction_relation(token: int, from_community: String, to_community: String, goodwill: int)
signal server_stalker(token: int, id: int, online: bool, alive: bool, community: String, rank: int, terrain_id: int, travel_speed: float, level_speed: float, total_goodwill: int)
signal simulation_policy(token: int, id: int, online: bool, switch_online: bool, switch_offline: bool)
signal health_changed(token: int, id: int, health: float)
signal local_lights(token: int, mask: int)
signal active_weapon(token: int, weapon_id: int, state: int, ready_to_fire: bool)
signal weapon_command(token: int, weapon_id: int, action: String)
signal trace_result(token: int, hit: bool, point: Vector3, distance: float, object_id: int, element: int)
signal hit_submitted(token: int, receiver_id: int)
## Empty task_id marks the end of enumeration. A task without a marker has key 0.
signal task_received(token:int, task_id:String, identity:int, slot:int, active_count:int)
signal command_failed(token: int, action: String, reason: String)
var _requests := {}
const ACTOR := """
local actor = level.object_by_id(0)
if not actor or not actor:is_actor() then error('No active player') end
"""
const NPC_RESULT := "return npc:character_community()..'|'..npc:goodwill(actor)..'|'..tostring(npc:alive())"

func _ready():
    if not world:
        world = get_parent() as World
    if world:
        world.reply.connect(_reply)
        world.stopped.connect(_cancel)

func _cancel():
    var pending := _requests
    _requests = {}
    for token in pending:
        command_failed.emit(token,pending[token].action,"World stopped")

func _fail(action: String, reason: String) -> int:
    command_failed.emit(0,action,reason)
    return 0

func _request(action: String, code: String, key := "", participants:Array[int]=[]) -> int:
    if not is_instance_valid(world) or world.current.is_empty():
        return _fail(action,"World is not ready")
    # Recheck both ends of an event in Lua before touching either live object.
    if not participants.is_empty() and world.has_meta(&"gre_save_owner"):
        return _fail(action,"Checkpoint in progress")
    for slot in participants:
        var identity:=world.persistent_id(slot)
        if identity<=0:return _fail(action,"Missing A-Life participant")
        code="assert(level.gamma_id(%d)=='%016x','Participant changed')\n"%[slot,identity]+code
    var token := world.execute_lua(code)
    if not token:
        return _fail(action,"Queue unavailable")
    _requests[token] = {"action":action,"key":key}
    return token

func _native(action:String, id:int=0, amount:int=0, scalar:float=0.0, secondary:float=0.0) -> int:
    if not is_instance_valid(world) or not world.runtime or world._resuming or world.current.is_empty():
        return _fail(action,"World is not ready")
    var writing:=action in ["equip","fire","reload","fire_mode"] or (action=="money" and amount!=0) or (action=="item" and scalar>=0) or (action=="weapon" and amount>=0)
    if writing and world.has_meta(&"gre_save_owner"):return _fail(action,"Checkpoint in progress")
    var token:=0
    var api: Object=world.runtime
    match action:
        "equip": token=api.equip_player_slot(id)
        "player": token=api.request_player_status()
        "clock": token=api.request_time()
        "advance": token=api.advance_time(amount)
        "rate": token=api.set_time_factor(scalar)
        "server_stalker": token=api.inspect_server_stalker(id)
        "travel":
            token=api.set_stalker_travel(id,scalar,secondary)
            action="server_stalker"
        "standing":
            token=api.set_stalker_standing(id,amount,int(scalar))
            action="server_stalker"
        "npc": token=api.inspect_stalker(id)
        "goodwill":
            token=api.change_stalker_goodwill(id,amount)
            action="npc"
        "behavior": token=api.configure_stalker(id,bool(amount&1),bool(amount&2),bool(amount&4))
        "policy": token=api.set_simulation_policy(id,bool(amount&1),bool(amount&2))
        "money": token=api.change_money(amount)
        "page": token=api.request_inventory(id,amount)
        "health": token=api.change_health(id,scalar)
        "item": token=api.item_details(id,scalar)
        "weapon": token=api.weapon_details(id,amount)
        "active": token=api.inspect_active_weapon()
        "fire": token=api.fire_once()
        "reload": token=api.reload_weapon()
        "fire_mode": token=api.next_fire_mode()
    if not token:return _fail(action,"Queue unavailable")
    if writing:world._inventory_writes[token]=id if action in ["item","weapon"] else 0
    _requests[token]={"action":action,"key":str(id)}
    return token

func request_player_status() -> int:
    return _native("player")

func check_item(section: String) -> int:
    return _section_order(section,false)

func give_item(section: String) -> int:
    return _section_order(section,true)

func _section_order(section:String,create:bool) -> int:
    var action:="give" if create else "check"
    if not section.is_valid_ascii_identifier() or section.length()>63:
        return _fail(action,"Invalid item section")
    if not is_instance_valid(world) or not world.runtime or world._resuming or world.current.is_empty() or (create and world.has_meta(&"gre_save_owner")):
        return _fail(action,"World unavailable")
    var token:int=world.runtime.give_item(section) if create else world.runtime.check_item(section)
    if not token:return _fail(action,"Queue unavailable")
    _requests[token]={"action":action,"key":section}
    if create:world._inventory_writes[token]=0
    return token

func change_money(amount: int) -> int:
    if amount < -2147483647 or amount > 2147483647:
        return _fail("money","Amount outside range")
    return _native("money",0,amount)

func request_time() -> int:
    return _native("clock")

func advance_time(minutes: int) -> int:
    if minutes<0 or minutes>1440:
        return _fail("advance","Expected 0 to 1440 minutes")
    return _native("advance",0,minutes)

func set_time_factor(factor: float) -> int:
    if not is_finite(factor) or factor<0.1 or factor>100:
        return _fail("rate","Invalid time factor")
    return _native("rate",0,0,factor)

func inspect_stalker(id: int) -> int:
    return _stalker(id,0,false)

func change_stalker_goodwill(id: int, delta: int) -> int:
    return _stalker(id,delta,true)

func _stalker(id: int,delta: int,edit: bool) -> int:
    if id<=0 or id>=65535 or delta< -1000 or delta>1000:
        return _fail("npc","Invalid NPC or goodwill")
    return _native("goodwill" if edit else "npc",id,delta)

func _reply(token: int, response: Dictionary):
    if not _requests.has(token):
        return
    var req: Dictionary = _requests[token]
    _requests.erase(token)
    var text: String = response.text
    if response.status!=0:
        command_failed.emit(token,req.action,text)
        return
    var fields := text.split("|")
    match req.action:
        "task":
            if fields.size()==4 and fields[0].is_valid_int() and fields[2].length()==16 and fields[2].is_valid_hex_number(false) and fields[3].is_valid_int():
                task_received.emit(token,fields[1],fields[2].hex_to_int(),fields[3].to_int(),fields[0].to_int())
                return
        "player":
            if fields.size()==6:
                player_status.emit(token,fields[0].to_float(),fields[1].to_float(),fields[2].to_float(),fields[3].to_float(),fields[4].to_int(),fields[5]=="true")
                return
        "check":
            if text.is_valid_int():
                item_checked.emit(token,req.key,text.to_int()>=0,text.to_int())
                return
        "give":
            if text.is_valid_int() and text.to_int()>0 and text.to_int()<65535:
                item_given.emit(token,req.key,text.to_int())
                return
        "trace":
            if fields.size()==4 and fields[1].is_valid_float():
                var t := clampf(fields[1].to_float()/req.length,0,1)
                var point: Vector3 = req.origin.lerp(req.end,t)
                trace_result.emit(token,fields[0]=="true",point,req.origin.distance_to(point),fields[2].to_int(),fields[3].to_int())
                return
        "hit":
            if text.is_valid_int():
                hit_submitted.emit(token,text.to_int())
                return
        "active":
            if fields.size()==3:
                active_weapon.emit(token,fields[0].to_int(),fields[1].to_int(),fields[2]=="true")
                return
        "lights":
            if text.is_valid_int():
                local_lights.emit(token,text.to_int())
                return
        "fire","reload","fire_mode":
            if text.is_valid_int():
                weapon_command.emit(token,text.to_int(),req.action)
                return
        "page":
            if fields.size()>=2 and fields.size()%2==0:
                var ids := PackedInt32Array()
                var sections := PackedStringArray()
                for i in range(2,fields.size(),2):
                    ids.append(fields[i].to_int())
                    sections.append(fields[i+1])
                inventory_page.emit(token,req.key.to_int(),fields[0].to_int(),fields[1].to_int(),ids,sections)
                return
        "item":
            if fields.size()==6:
                item_details.emit(token,req.key.to_int(),fields[0].to_int(),fields[1],fields[2].to_float(),fields[3].to_int(),fields[4].to_float(),fields[5]=="true")
                return
        "weapon":
            if fields.size()==4:
                weapon_state.emit(token,req.key.to_int(),fields[0].to_int(),fields[1].to_int(),fields[2].to_int(),fields[3].to_float())
                return
        "equip":
            if text.is_valid_int():
                equipment_changed.emit(token,req.key.to_int(),text.to_int())
                return
        "trade":
            if fields.size()==3:
                trade_submitted.emit(token,req.key.to_int(),fields[0].to_int(),fields[1].to_int(),fields[2].to_int())
                trade_completed.emit(token,req.key.to_int(),fields[0].to_int())
                return
        "faction":
            if text.is_valid_int():
                faction_status.emit(token,req.key,text.to_int())
                return
        "behavior":
            if fields.size()==5:
                npc_behavior.emit(token,req.key.to_int(),fields[0]=="true",fields[1]=="true",fields[2]=="true",fields[3].to_int(),fields[4]=="true")
                return
        "relation":
            if fields.size()==3:
                faction_relation.emit(token,fields[0],fields[1],fields[2].to_int())
                return
        "server_stalker":
            if fields.size()==8:
                server_stalker.emit(token,req.key.to_int(),fields[0]=="true",fields[1]=="true",fields[2],fields[3].to_int(),fields[4].to_int(),fields[5].to_float(),fields[6].to_float(),fields[7].to_int())
                return
        "policy":
            if fields.size()==3:
                simulation_policy.emit(token,req.key.to_int(),fields[0]=="true",fields[1]=="true",fields[2]=="true")
                return
        "health":
            if text.is_valid_float():
                health_changed.emit(token,req.key.to_int(),text.to_float())
                return
        "money":
            if text.is_valid_int():
                wallet_changed.emit(token,text.to_int())
                return
        "advance","rate","clock":
            if fields.size()==3:
                time_received.emit(token,fields[0].to_int(),fields[1].to_int(),fields[2].to_float())
                return
        "npc":
            if fields.size()==3:
                npc_received.emit(token,req.key.to_int(),fields[0],fields[1].to_int(),fields[2]=="true")
                return
    command_failed.emit(token,req.action,"Invalid reply")

const STALKER := """
local npc=level.object_by_id(%d)
if not npc or not npc:is_stalker() or not npc:alive() then error('Expected a living online stalker') end
"""
func request_inventory(owner_id: int, first: int) -> int:
    if owner_id<0 or owner_id>=65535 or first<0 or first>65535:
        return _fail("page","Invalid owner or index")
    return _native("page",owner_id,first)

func inspect_item(item_id: int) -> int:
    return _item(item_id,-1.0)

func set_item_condition(item_id: int, condition: float) -> int:
    if not is_finite(condition) or condition<0 or condition>1:
        return _fail("item","Condition outside 0..1")
    return _item(item_id,condition)

func _item(id: int, condition: float) -> int:
    if id<=0 or id>=65535:
        return _fail("item","Invalid item")
    return _native("item",id,0,condition)

func request_weapon(weapon_id: int) -> int:
    return _weapon(weapon_id,-1)

func set_magazine(weapon_id: int, rounds: int) -> int:
    if rounds<0 or rounds>65535:
        return _fail("weapon","Invalid number of rounds")
    return _weapon(weapon_id,rounds)

func _weapon(id: int, rounds: int) -> int:
    if id<=0 or id>=65535:
        return _fail("weapon","Invalid weapon")
    return _native("weapon",id,rounds)

func equip_player_slot(slot: int) -> int:
    if slot<1 or slot>5:
        return _fail("equip","Expected an equipment slot 1..5")
    return _native("equip",slot)

## trade_requested is immediate. Both balance and completion signals require
## matching A-Life and live owners, followed by native wallet settlement.
signal trade_requested(token:int,item_id:int,recipient:int)
func trade_item(stalker_id: int, item_id: int, buy_from_npc: bool, price: int) -> int:
    if stalker_id<1 or stalker_id>=65535 or item_id<1 or item_id>=65535 or price<0 or price>2147483647:
        return _fail("trade","Invalid trade")
    if not is_instance_valid(world) or not world.runtime or world._resuming or world.current.is_empty() or world._inventory_writes.values().has(item_id) or world.has_meta(&"gre_save_owner"):
        return _fail("trade","World unavailable or item busy")
    var token:int=world.runtime.trade_item(stalker_id,item_id,buy_from_npc,price)
    if not token:return _fail("trade","Missing identity or queue unavailable")
    world._inventory_writes[token]=item_id
    _requests[token]={"action":"trade","key":str(item_id)}
    trade_requested.emit(token,item_id,0 if buy_from_npc else stalker_id)
    return token

const COMMUNITY := """
local community='%s'
local ini=system_ini()
if not ini:line_exist('game_relations','communities') then error('Missing community registry') end
local known=false
for token in string.gmatch(ini:r_string('game_relations','communities'),'[a-zA-Z_]+') do
    if token==community then known=true break end
end
if not known then error('Unknown community') end
"""

func faction_goodwill(community: String, delta: int) -> int:
    if community not in ["stalker","bandit","military","dolg","freedom","killer","ecolog","monolith"] or delta< -1000 or delta>1000:
        return _fail("faction","Invalid faction or adjustment")
    return _request("faction",ACTOR+COMMUNITY%community+"""
local delta=%d
if delta~=0 then relation_registry.change_community_goodwill(community,actor:id(),delta) end
return relation_registry.community_goodwill(community,actor:id())
"""%delta,community,[0])

func set_stalker_faction(id: int, community: String) -> int:
    if id<=0 or id>=65535 or community not in ["stalker","bandit","military","dolg","freedom","killer","ecolog","monolith"]:
        return _fail("npc","Invalid stalker or faction")
    return _request("npc",ACTOR+STALKER%id+COMMUNITY%community+"npc:set_character_community(community,npc:squad(),npc:group()) "+NPC_RESULT,str(id),[0,id])

func configure_stalker(id: int, talk: bool, trade: bool, vision: bool) -> int:
    if id<=0 or id>=65535:
        return _fail("behavior","Invalid stalker")
    return _native("behavior",id,int(talk)+2*int(trade)+4*int(vision))

func set_simulation_policy(id: int, allow_online: bool, allow_offline: bool) -> int:
    if id<=0 or id>=65535 or not (allow_online or allow_offline):
        return _fail("policy","Expected an object and at least one permitted state")
    return _native("policy",id,int(allow_online)+2*int(allow_offline))

func change_health(id: int, amount: float) -> int:
    if id<0 or id>=65535 or not is_finite(amount) or amount< -1 or amount>1:
        return _fail("health","Invalid entity or health delta")
    return _native("health",id,0,amount)

## Bits 0..3 reflect live point lights, bit 4 the local volumetric spotlight.
func request_local_lights() -> int:
    return _request("lights","return gre_r4_lights()")

func fire_once() -> int:
    return _weapon_action(0,"fire")

func reload_weapon() -> int:
    return _weapon_action(1,"reload")

func next_fire_mode() -> int:
    return _weapon_action(2,"fire_mode")

func _weapon_action(_action: int, label: String) -> int:
    if is_inside_tree() and get_viewport().has_meta(&"gre_dialogue"):
        return _fail(label,"Dialogue open")
    return _native(label)

## Cast an arbitrary GRE segment against the live X-Ray collision database.
func trace_segment(origin: Vector3, end: Vector3, static_only: bool, ignore_player: bool) -> int:
    if not is_instance_valid(world) or not origin.is_finite() or not end.is_finite():
        return _fail("trace","Invalid ray")
    var p := world.to_local(origin)
    var d := world.to_local(end)-p
    if not p.is_finite() or not d.is_finite() or d.length()<0.001 or d.length()>5000:
        return _fail("trace","Invalid trace length")
    var token := _request("trace","""
local hit,dist,id,element=gre_trace(%.8f,%.8f,%.8f,%.8f,%.8f,%.8f,%s,%s)
return table.concat({tostring(hit),dist,id,element},'|')
"""%[p.x,p.y,-p.z,d.x,d.y,-d.z,str(static_only),str(ignore_player)])
    if token:
        _requests[token].origin = origin
        _requests[token].end = end
        _requests[token].length = d.length()
    return token

func trace_aim(range_m: float) -> int:
    if not is_instance_valid(world) or world.look_direction().is_zero_approx() or not is_finite(range_m) or range_m<=0:
        return _fail("trace","No camera or invalid range")
    var start := world.eye_position()
    return trace_segment(start,start+world.look_direction()*range_m,false,true)

## Submit an xrGame strike to an active prop or character OGF rig. hit_submitted confirms
## the game packet. GammaR4World.rig_hit reports delivery to the physical part.
func submit_rig_hit(source_id:int, receiver_id:int, bone_name:String, impulse:float, direction:Vector3) -> int:
    if not is_instance_valid(world) or source_id<0 or source_id>=65535 or receiver_id<=0 or receiver_id>=65535:
        return _fail("hit","Invalid participants")
    if bone_name.is_empty() or bone_name.length()>63:
        return _fail("hit","Invalid bone name")
    for c in bone_name:
        if not "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_-. ".contains(c):
            return _fail("hit","Invalid bone name")
    if not direction.is_finite() or not is_finite(impulse) or impulse<=0 or impulse>10000:
        return _fail("hit","Invalid impulse")
    var d:=(world.global_basis.inverse()*direction).normalized()
    if not d.is_finite() or d.is_zero_approx():return _fail("hit","Invalid direction")
    var target:=world.read_entity(receiver_id)
    if not target or not target.has_native_rig() or not world.rig_bone(receiver_id):
        return _fail("hit","Expected an active native rig")
    return _request("hit","""
local source,npc=level.object_by_id(%d),level.object_by_id(%d)
if not source or not npc or (npc:is_entity_alive() and npc:alive()) then error('Expected an articulated prop or dead character') end
local name='%s'
local bone=npc:get_bone_id(name)
if not bone or bone<0 or bone>=65535 then error('Unknown bone') end
local h=hit()
h.type=hit.strike
h.draftsman=source
h:bone(name)
h.power=0
h.impulse=%.6f
h.direction=vector():set(%.8f,%.8f,%.8f)
npc:hit(h)
return npc:id()
"""%[source_id,receiver_id,bone_name,impulse,d.x,d.y,-d.z],"",[source_id,receiver_id])

## Send an xrGame hit to an active direct Jolt prop. A hit without a
## named bone acts on the rigid body. Direction is in GRE world space.
func submit_prop_hit(source_id:int, receiver_id:int, impulse:float, direction:Vector3) -> int:
    if not is_instance_valid(world) or source_id<0 or source_id>=65535 or receiver_id<=0 or receiver_id>=65535:
        return _fail("hit","Invalid participants")
    if not direction.is_finite() or not is_finite(impulse) or impulse<=0 or impulse>10000:
        return _fail("hit","Invalid impulse")
    var d:=(world.global_basis.inverse()*direction).normalized()
    if not d.is_finite() or d.is_zero_approx():return _fail("hit","Invalid direction")
    if not world.has_native_prop(receiver_id) or not world.get_body(receiver_id):
        return _fail("hit","Expected an active native prop")
    return _request("hit","""
local source,prop=level.object_by_id(%d),level.object_by_id(%d)
if not source or not prop or prop:is_entity_alive() then error('Expected a prop') end
local h=hit()
h.type=hit.strike
h.draftsman=source
h.power=0
h.impulse=%.6f
h.direction=vector():set(%.8f,%.8f,%.8f)
prop:hit(h)
return prop:id()
"""%[source_id,receiver_id,impulse,d.x,d.y,-d.z],"",[source_id,receiver_id])

func submit_hit(source_id: int, receiver_id: int, kind: String, power: float, impulse: float, direction: Vector3) -> int:
    if not is_instance_valid(world) or source_id<0 or source_id>=65535 or receiver_id<0 or receiver_id>=65535 or kind not in ["burn","shock","strike","wound","radiation","telepatic","chemical_burn","explosion","fire_wound","light_burn"]:
        return _fail("hit","Invalid participants or damage type")
    if not direction.is_finite() or direction.is_zero_approx() or not is_finite(power) or power<0 or power>100 or not is_finite(impulse) or impulse<0 or impulse>10000:
        return _fail("hit","Invalid hit parameters")
    var d := (world.global_basis.inverse()*direction).normalized()
    if not d.is_finite() or d.is_zero_approx():
        return _fail("hit","Invalid direction")
    return _request("hit","""
local from,target=level.object_by_id(%d),level.object_by_id(%d)
if not from or not target or not target:is_entity_alive() or not target:alive() then error('Expected an active target and source') end
local h=hit()
h.draftsman=from
h.type=hit.%s
h.power=%.6f
h.impulse=%.6f
h.direction=vector():set(%.8f,%.8f,%.8f)
target:hit(h)
return target:id()
"""%[source_id,receiver_id,kind,power,impulse,d.x,d.y,-d.z],"",[source_id,receiver_id])

func inspect_active_weapon() -> int:
    return _native("active")

## Server-side calls work even without a live level object for this stalker.
func inspect_server_stalker(id: int) -> int:
    if id<1 or id>=65535:return _fail("server_stalker","Invalid ID")
    return _native("server_stalker",id)

func set_stalker_travel(id: int, map_speed: float, level_speed: float) -> int:
    if not is_finite(map_speed) or not is_finite(level_speed) or map_speed<0 or level_speed<0 or map_speed>30 or level_speed>30:
        return _fail("server_stalker","Expected speeds from 0 to 30 m/s")
    if id<1 or id>=65535:return _fail("server_stalker","Invalid ID")
    return _native("travel",id,0,map_speed,level_speed)

func set_stalker_standing(id: int, rank: int, total_goodwill: int) -> int:
    if rank<0 or rank>100000 or total_goodwill< -1000 or total_goodwill>1000:
        return _fail("server_stalker","Invalid rank or goodwill")
    if id<1 or id>=65535:return _fail("server_stalker","Invalid ID")
    return _native("standing",id,rank,float(total_goodwill))

func inspect_faction_relation(from_community: String, to_community: String) -> int:
    return _relation(from_community,to_community,0,false)

func set_faction_relation(from_community: String, to_community: String, value: int) -> int:
    return _relation(from_community,to_community,value,true)

func _relation(a: String, b: String, value: int, write: bool) -> int:
    if not a.is_valid_ascii_identifier() or not b.is_valid_ascii_identifier() or a.length()>63 or b.length()>63 or value< -1000 or value>1000 or (write and a==b):
        return _fail("relation","Invalid community pair or value")
    var code := COMMUNITY%a+"local sender=community "+COMMUNITY%b
    if write:
        code += "relation_registry.set_community_relation(sender,community,%d) "%value
    return _request("relation",code+"return sender..'|'..community..'|'..relation_registry.community_relation(sender,community)")

func _exit_tree():
    _cancel()

## Commands run on the same native task manager as the actor's PDA and Lua.
func inspect_task_at(index:int) -> int:
    if index<0:return _fail("task","Invalid task index")
    return _task("at","",index)

func inspect_task(task_id:String) -> int:
    return _task("read",task_id)

func set_task_target(task_id:String, identity:int) -> int:
    if identity<=0:return _fail("task","Expected a persistent identity")
    return _task("bind",task_id,identity)

func clear_task_target(task_id:String) -> int:
    return _task("clear",task_id)

func _task(operation:String, task_id:String, value:int=0) -> int:
    if not is_instance_valid(world) or not world.runtime or world.current.is_empty() or world._resuming or world._leaving or world.is_loading():
        return _fail("task","World is not ready")
    if operation in ["bind","clear"] and world.has_meta(&"gre_save_owner"):
        return _fail("task","Checkpoint in progress")
    var token:=0
    match operation:
        "at":token=world.runtime.inspect_task_at(value)
        "read":token=world.runtime.inspect_task(task_id)
        "bind":token=world.runtime.set_task_target(task_id,value)
        "clear":token=world.runtime.clear_task_target(task_id)
    if not token:return _fail("task","Invalid task, missing target or queue unavailable")
    _requests[token]={"action":"task"}
    return token
