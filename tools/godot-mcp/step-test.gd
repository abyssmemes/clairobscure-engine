extends RefCounted

static func check(world:GammaR4World,body:CharacterBody3D,actor:GammaR4Object=null) -> bool:
    if world.invoke_lua("return gre_character_backend(0)").get("text","")!="jolt":return false
    var collider:=body.get_child(0) as CollisionShape3D
    var capsule:=collider.shape as CapsuleShape3D
    if not capsule or world.set_step_height(0,-0.01) or world.set_step_height(0,0.61) or world.set_step_height(0,NAN):return false
    if not world.set_step_height(0,0.0):return false
    var origin:=body.global_position
    var bottom:float=collider.position.y-capsule.height*.5
    var platform:=StaticBody3D.new()
    platform.collision_layer=32
    platform.collision_mask=0
    platform.name="Footing"
    world.add_child(platform)
    platform.global_position=origin+Vector3.UP*bottom
    var ceiling:CollisionShape3D
    for entry in [[Vector3(7,.2,3),Vector3(0,-.1,0)],
                  [Vector3(3,.30,3),Vector3(2.5,.15,0)],
                  [Vector3(5,.2,3),Vector3(0,capsule.height+.19,0)]]:
        var shape:=BoxShape3D.new()
        shape.size=entry[0]
        var part:=CollisionShape3D.new()
        part.shape=shape
        part.position=entry[1]
        platform.add_child(part)
        ceiling=part
    if not await check_grip(world,body,actor):return false
    var old_mask:=body.collision_mask
    body.collision_mask=32
    body.velocity=Vector3.ZERO
    if not await check_stance(world,body,capsule,ceiling,actor):return false
    if not check_sweep(world,body,actor):return false
    var changes:Array[int]=[]
    var on_floor_changed:=func(id:int,material:int):
        if id==0:changes.append(material)
    world.floor_material_changed.connect(on_floor_changed)
    for phase in 3:
        if phase==2 and not actor:
            var floor_graph:=Node.new()
            floor_graph.set_script(load("res://floor-test.torch"))
            world.add_child(floor_graph)
            if platform.get_meta(&"gamma_step_material")!=12:return false
        elif not world.set_step_material([10,16383,12][phase],platform):return false
        if phase==1:
            if actor:
                if not actor.set_step_height(.32):return false
            else:
                var graph:=Node.new()
                graph.set_script(load("res://step-test.torch"))
                world.add_child(graph)
        ceiling.disabled=phase!=1
        for i in 36:
            if not world.drive_character(0,Vector3.RIGHT*3.0):return false
            await world.get_tree().physics_frame
        var expected:int=[10,-1,12][phase]
        var material:=world.floor_material(0)
        var query:=world.invoke_lua("return gre_floor_material(0) or -1")
        print("JOLT STEP MATERIAL ",material," xrGame ",query," changes ",changes)
        if material!=expected or query.get("text","")!=str(expected) or changes.is_empty() or changes.back()!=expected:return false
        if actor and actor.floor_material()!=expected:return false
        var delta:=body.global_position-origin
        print("JOLT STEP ",phase," ",delta," floor ",body.is_on_floor())
        if phase<2 and (delta.x>.90 or delta.y>.10):return false
        if phase==2 and (delta.x<1.25 or absf(delta.y-.30)>.03 or not body.is_on_floor()):return false
    world.floor_material_changed.disconnect(on_floor_changed)
    if world.set_step_material(16384,platform) or world.set_step_material(-2,platform):return false
    if not world.set_step_material(-1,platform) or platform.has_meta(&"gamma_step_material"):return false
    if not await check_relocation(world,body,origin,actor):return false
    if not await check_gravity(world,body,actor):return false
    if not await check_impulse(world,body,actor):return false
    body.collision_mask=old_mask
    body.global_position=origin
    body.velocity=Vector3.ZERO
    platform.queue_free()
    await world.get_tree().physics_frame
    return true

static func check_relocation(world:GammaR4World,body:CharacterBody3D,origin:Vector3,actor:GammaR4Object) -> bool:
    var answers:=[]
    var callback:=func(id:int,destination:Vector3,accepted:bool):
        if id==0:answers.append([accepted,destination,body.global_position,body.velocity])
    world.relocation_resolved.connect(callback)
    if world.request_relocation(-1,origin) or world.request_relocation(0,Vector3.INF):return false
    var before:=body.global_position
    var blocked:=origin+Vector3.DOWN*.5
    if not world.request_relocation(0,blocked) or world.request_relocation(0,origin):return false
    for i in 4:
        await world.get_tree().physics_frame
        if not answers.is_empty():break
    print("JOLT RELOCATION blocked ",answers," from ",before)
    if answers.size()!=1 or answers[0][0] or before.distance_to(answers[0][2])>.12:return false
    var free:=origin+Vector3(-1,.22,0)
    if actor:
        if not actor.request_relocation(free):return false
    else:
        var marker:=Marker3D.new()
        marker.name="Arrival"
        world.add_child(marker)
        marker.global_position=free
        var graph:=Node.new()
        graph.set_script(load("res://relocate-test.torch"))
        world.add_child(graph)
        graph.queue_free()
        marker.queue_free()
    for i in 4:
        await world.get_tree().physics_frame
        if answers.size()>=2:break
    if answers.size()!=2 or not answers[1][0] or free.distance_to(answers[1][2])>.01 or answers[1][3]!=Vector3.ZERO:return false
    var target:=origin+Vector3(.1,.25,0)
    var local:=world.to_local(target)
    if not world.execute_lua("db.actor:set_actor_position(vector():set(%f,%f,%f)) return true"%[local.x,local.y,-local.z]):return false
    for i in 30:
        await world.get_tree().physics_frame
        if answers.size()>=3:break
    world.relocation_resolved.disconnect(callback)
    print("JOLT RELOCATION script ",answers)
    return answers.size()==3 and answers[2][0] and target.distance_to(answers[2][2])<.01 and world.get_motion(0)==body

static func check_gravity(world:GammaR4World,body:CharacterBody3D,actor:GammaR4Object) -> bool:
    if world.set_character_gravity(-1,false) or world.character_gravity(65535)!=-1:return false
    if world.character_gravity(0)!=1:return false
    if actor:
        if not actor.set_character_gravity(false) or actor.character_gravity()!=0:return false
    else:
        var graph:=Node.new()
        graph.set_script(load("res://gravity-test.torch"))
        world.add_child(graph)
        graph.queue_free()
    if world.character_gravity(0)!=0:return false
    if world.invoke_lua("return gre_character_gravity(0) and 'on' or 'off'").get("text","")!="off":return false
    var free:=GammaCharacterBody3D.new()
    var shape:=CollisionShape3D.new()
    shape.shape=SphereShape3D.new()
    free.add_child(shape)
    free.collision_layer=0
    free.collision_mask=0
    world.add_child(free)
    if not free.gravity_enabled:return false
    free.gravity_enabled=false
    free.velocity=Vector3.UP*.6
    body.velocity=free.velocity
    var y:=body.global_position.y
    for i in 6:
        if not free.advance_motion(Vector3.ZERO,0,0,0):return false
        await world.get_tree().physics_frame
        if absf(body.velocity.y-.6)>.005 or absf(body.velocity.y-free.velocity.y)>.005:return false
    var rise:=body.global_position.y-y
    if absf(rise-.06)>.005:return false
    if world.invoke_lua("return gre_character_gravity(0,true) and 'on' or 'off'").get("text","")!="on":return false
    free.gravity_enabled=true
    if not free.advance_motion(Vector3.ZERO,0,0,0):return false
    var standalone:=free.velocity.y
    free.queue_free()
    await world.get_tree().physics_frame
    print("JOLT GRAVITY rise ",rise," restored ",body.velocity.y," standalone ",standalone)
    if absf(standalone-body.velocity.y)>.005:return false
    return world.character_gravity(0)==1 and absf(body.velocity.y-.4367)<.01

static func check_impulse(world:GammaR4World,body:CharacterBody3D,actor:GammaR4Object) -> bool:
    if world.apply_character_impulse(0,Vector3.INF) or world.apply_character_impulse(0,Vector3.ZERO):return false
    if world.apply_character_impulse(0,Vector3(0,10001,0)) or world.apply_character_impulse(-1,Vector3.UP):return false
    body.velocity=Vector3.ZERO
    if actor:
        if not actor.apply_character_impulse(Vector3.UP*160):return false
    else:
        var graph:=Node.new()
        graph.set_script(load("res://impulse-test.torch"))
        world.add_child(graph)
        graph.queue_free()
    if not world.apply_character_impulse(0,Vector3.UP*160):return false
    await world.get_tree().physics_frame
    var first:=body.velocity.y
    await world.get_tree().physics_frame
    var second:=body.velocity.y
    print("JOLT IMPULSE 320 Ns ",first," -> ",second)
    if not check_snapshot(world,body):return false
    # The CoP fixture uses an 80 kg actor at 60 Hz.
    if absf(first-3.84)>.08 or second>=first or first-second>.25:return false
    if not world.execute_lua("return gre_character_impulse(0,0,160,0)"):return false
    var prior:=second
    for i in 12:
        await world.get_tree().physics_frame
        var speed:=body.velocity.y
        if speed>prior+1:
            print("JOLT XR IMPULSE 160 Ns ",prior," -> ",speed)
            await world.get_tree().physics_frame
            return absf(speed-prior-1.84)<.08 and body.velocity.y<speed
        prior=speed
    return false

static func check_stance(world:GammaR4World,body:CharacterBody3D,capsule:CapsuleShape3D,ceiling:CollisionShape3D,actor:GammaR4Object) -> bool:
    if world.set_player_stance(-2) or world.set_player_stance(3):return false
    var changes:=[]
    var heights:=[]
    var callback:=func(pose:int):
        changes.append(pose)
        heights.append(capsule.height)
    world.player_stance_changed.connect(callback)
    var standing:=capsule.height
    var high:=ceiling.position
    var origin:=body.global_position
    if actor:
        if not world.set_player_stance(2):return false
    else:
        var graph:=Node.new()
        graph.set_script(load("res://stance-test.torch"))
        world.add_child(graph)
        graph.queue_free()
    for i in 15:
        world.drive_character(0,Vector3.ZERO)
        await world.get_tree().physics_frame
    var low:=capsule.height
    print("STANCE low ",world.player_stance()," ",standing," -> ",low," ",changes)
    if world.player_stance()!=2 or low>=standing-.05:return false
    if not world.set_player_stance(1):return false
    for i in 10:
        world.drive_character(0,Vector3.ZERO)
        await world.get_tree().physics_frame
    var medium:=capsule.height
    print("STANCE crouch ",world.player_stance()," ",medium)
    if world.player_stance()!=1 or medium<=low or medium>=standing:return false
    ceiling.position=Vector3.UP*((standing+medium)*.5+.1)
    await world.get_tree().physics_frame
    if not world.set_player_stance(0):return false
    for i in 10:
        world.drive_character(0,Vector3.ZERO)
        await world.get_tree().physics_frame
    print("STANCE blocked ",world.player_stance()," ",capsule.height)
    if world.player_stance()!=1 or not is_equal_approx(capsule.height,medium):return false
    ceiling.position=high
    for i in 12:
        world.drive_character(0,Vector3.ZERO)
        await world.get_tree().physics_frame
    print("STANCE clear ",world.player_stance()," ",capsule.height," ",changes," shift ",body.global_position-origin)
    world.player_stance_changed.disconnect(callback)
    if changes!=[2,1,0] or heights!=[low,medium,standing]:return false
    return world.player_stance()==0 and is_equal_approx(standing,capsule.height) and world.set_player_stance(-1) and body.global_position.distance_to(origin)<.08

static func check_sweep(world:GammaR4World,body:CharacterBody3D,actor:GammaR4Object) -> bool:
    var start:=body.global_position
    var speed:=body.velocity
    if not world.sweep_character(0,start+Vector3.UP*10.0).is_empty():return false
    if not world.sweep_character(0,Vector3.INF).is_empty():return false
    var left:=start+Vector3.LEFT
    var free:=actor.sweep_character(left) if actor else world.sweep_character(0,left)
    var right:=world.sweep_character(0,start+Vector3.RIGHT*2)
    print("JOLT SWEEP ",free," ",right," from ",start)
    if not free.get("clear",false) or left.distance_to(free.position)>.003:return false
    if right.get("clear",true) or not is_instance_valid(body):return false
    var dx:float=right.position.x-start.x
    return dx>.4 and dx<.9 and body.global_position==start and body.velocity==speed

static func check_snapshot(world:GammaR4World,body:CharacterBody3D) -> bool:
    var backend:=world.invoke_lua("return gre_character_backend(0)").get("text","") as String
    print("PLAYER BODY ",backend)
    if backend!="jolt":return false
    var snapshot:=world.invoke_lua("return string.format('%.6f %.6f %.6f %.6f %.6f %.6f %.6f %.6f %.6f %.6f %.6f %.6f',gre_character_state(0))")
    if snapshot.get("status",-1)!=0:return false
    var v:=String(snapshot.text).split_floats(" ")
    if v.size()!=12:return false
    var p:=world.to_global(Vector3(v[0],v[1],v[2]))
    var velocity:=world.global_basis*Vector3(v[3],v[4],v[5])
    var previous:=world.to_global(Vector3(v[6],v[7],v[8]))
    print("JOLT SNAPSHOT ",p," previous ",previous," velocity ",velocity," body ",body.global_position," ",body.velocity)
    return p.distance_to(body.global_position)<.001 and velocity.distance_to(body.velocity)<.001 and previous.distance_to(p-body.get_position_delta())<.002

static func check_grip(world:GammaR4World,body:CharacterBody3D,actor:GammaR4Object) -> bool:
    if world.grab_body(0) or world.grab_body(65535) or world.drop_body():return false
    var id:=-1
    var info:Dictionary
    for key in world.objects:
        info=world.inspect_body(key)
        if not info.is_empty() and info.mass>0.2 and info.mass<=10 and info.size.length()<1.6 and info.center.length()<.5:
            id=key
            break
    if id<0:return false
    var prop:=world.adopt_body(id,128,0)
    if not prop:return false
    prop.gravity_scale=0
    var eye:=world.eye_position()
    var dir:=world.look_direction()
    print("GRIP START ",id," ",eye," ",dir," player ",body.global_position," mass ",prop.mass)
    var target:=eye+dir*world.grab_hold_distance
    prop.global_position=eye+dir*2.0-prop.global_basis*prop.center_of_mass
    prop.linear_velocity=Vector3.ZERO
    prop.angular_velocity=Vector3.ZERO
    var traces:=[]
    var begin:=func(key:int,_prop:RigidBody3D):traces.append(key)
    var end:=func(key:int):traces.append(-key)
    world.body_grabbed.connect(begin)
    world.body_dropped.connect(end)
    var prior:=prop.to_global(prop.center_of_mass).distance_to(target)
    if not world.grab_body(id) or world.grab_body(id):return false
    for i in 22:
        await world.get_tree().physics_frame
        if world.held_body()!=id:return false
    var moving:=world.eye_position()+world.look_direction()*world.grab_hold_distance
    var after:=prop.to_global(prop.center_of_mass).distance_to(moving)
    print("JOLT GRIP ",id," error ",prior," -> ",after," target shift ",moving.distance_to(target)," events ",traces)
    if after>=prior*.7:return false
    if actor:
        if not world.drop_body():return false
    else:
        var graph:=Node.new()
        graph.set_script(load("res://release-test.torch"))
        world.add_child(graph)
        graph.queue_free()
    if world.held_body()!=-1 or world.drop_body() or traces!=[id,-id] or world.get_body(id)!=prop:return false
    var barrier:=StaticBody3D.new()
    var wall:=CollisionShape3D.new()
    var sphere:=SphereShape3D.new()
    sphere.radius=.20
    wall.shape=sphere
    barrier.add_child(wall)
    barrier.collision_layer=world.static_layer
    barrier.collision_mask=0
    world.add_child(barrier)
    barrier.global_position=eye+dir*.65
    prop.global_position=eye+dir*1.8-prop.global_basis*prop.center_of_mass
    prop.linear_velocity=Vector3.ZERO
    await world.get_tree().physics_frame
    if not world.grab_body(id):return false
    await world.get_tree().physics_frame
    print("GRIP BLOCKED ",world.held_body()," events ",traces)
    if world.held_body()!=-1 or world.runtime.player_grip()!=-1 or traces!=[id,-id]:return false
    barrier.queue_free()
    await world.get_tree().physics_frame
    var limit:=world.grab_mass_limit
    world.grab_mass_limit=prop.mass*.5
    if not world.grab_body(id):return false
    await world.get_tree().physics_frame
    if world.held_body()!=-1 or world.runtime.player_grip()!=-1 or traces!=[id,-id]:return false
    world.grab_mass_limit=limit
    prop.global_position=eye+dir*4
    if not world.grab_body(id):return false
    await world.get_tree().physics_frame
    if world.held_body()!=-1 or world.runtime.player_grip()!=-1 or traces!=[id,-id]:return false
    # Release the manually adopted body. A second grab must create its own
    # Jolt body and return it on drop, preserving external ownership above.
    prop.global_position=world.eye_position()+world.look_direction()*1.5-prop.global_basis*prop.center_of_mass
    if not world.release_body(id) or not world.grab_body(id):return false
    for i in 3:await world.get_tree().physics_frame
    print("GRIP AUTO ",world.held_body()," temporary ",world._grip_created," events ",traces)
    if world.held_body()!=id or not world.drop_body() or world.get_body(id)!=null or traces!=[id,-id,id,-id]:return false
    world.body_grabbed.disconnect(begin)
    world.body_dropped.disconnect(end)
    prop=world.adopt_body(id,128,0)
    print("GRIP RECLAIM ",prop!=null," events ",traces)
    if not prop:return false
    prop.global_transform=info.transform
    prop.linear_velocity=info.linear_velocity
    prop.angular_velocity=info.angular_velocity
    return world.release_body(id)

static func check_death(game:GammaR4World,id:int) -> bool:
    var capsule:=game.get_motion(id) as CharacterBody3D
    if not capsule or game.motion_policy!=3:return false
    var center:=capsule.global_position
    var tree:=game.get_tree()
    var old:=capsule.get_instance_id()
    var transitions:Array[int]=[]
    var on_rig:=func(key:int,rig:Node3D):
        if key!=id:return
        var prior:=instance_from_id(old) as CharacterBody3D if is_instance_id_valid(old) else null
        if not prior or prior.collision_layer==0:transitions.append(rig.get_instance_id())
    game.ragdoll_entered.connect(on_rig)
    var command:=game.invoke_lua("local npc=level.object_by_id(%d) if npc and npc:alive() then npc:kill(npc) return 'sent' end"%id)
    print("NPC DEATH ",id," ",command)
    if command.get("text","")!="sent":return false
    var start:=-1
    for i in 240:
        await tree.physics_frame
        var data:=game.read_entity(id)
        if not data or data.alive():continue
        if start<0:start=i
        var rig:=game.get_motion(id)
        if not rig or rig.get_instance_id()==old:continue
        var nodes:=rig.get_children(true)
        var bones:=nodes.filter(func(n):return n is RigidBody3D)
        var joints:=nodes.filter(func(n):return n is Joint3D)
        print("NPC RIG ",id," delay ",i-start," bones ",bones.size()," joints ",joints.size())
        print("NPC RIG EVENTS ",transitions," expected ",rig.get_instance_id()," snapshot ",game.objects.has(id))
        print("NPC NATIVE RIG ",data.has_native_rig()," XR SHELL ",data.has_shell())
        if not data.has_native_rig() or data.has_shell():return false
        if i-start>2 or transitions!=[rig.get_instance_id()]:return false
        if bones.size()<2 or joints.size()!=bones.size()-1:return false
        if is_instance_valid(capsule) and (capsule.collision_layer!=0 or capsule.collision_mask!=0):return false
        for joint:Joint3D in joints:
            var a:=joint.get_node_or_null(joint.node_a)
            var b:=joint.get_node_or_null(joint.node_b)
            if not bones.has(a) or not bones.has(b) or a==b:return false
        var initial:=data.position()
        var root_bone:=bones[0] as RigidBody3D
        if game.rig_bone(id)!=root_bone or game.apply_rig_impulse(id,Vector3(NAN,0,0)) or game.apply_rig_impulse(id,Vector3.UP,65535):return false
        var commands:=[]
        game.rig_impulsed.connect(func(key,bone,delta):commands.append([key,bone,delta]),Object.CONNECT_ONE_SHOT)
        if OS.has_feature("editor"):
            if not game.apply_rig_impulse(id,Vector3(9,14,2),root_bone.get_meta("bone_id")):return false
        else:
            var graph:=Node.new()
            graph.set_script(load("res://rig-impulse-test.torch"))
            game.add_child(graph)
            graph.queue_free()
        print("RIG IMPULSE ",commands)
        if commands!=[[id,root_bone.get_meta("bone_id"),Vector3(9,14,2)]]:return false
        for j in 30:
            await tree.physics_frame
            if not is_instance_valid(rig) or game.get_motion(id)!=rig:
                print("RIG LOST tick ",j," snapshot ",game.objects.has(id)," current ",game.get_motion(id)," shell ",game.inspect_motion(id,true).keys())
                return false
            for bone in bones:
                if not bone.global_position.is_finite() or bone.global_position.distance_to(center)>12:
                    print("RIG DIVERGED ",j," ",bone.global_position)
                    return false
        data=game.read_entity(id)
        if not data or not data.has_native_rig() or data.has_shell() or data.position().distance_to(initial)<.005:return false
        if transitions!=[rig.get_instance_id()] or game._pending_ragdolls.has(id):return false
        game.ragdoll_entered.disconnect(on_rig)
        if not await check_rig_hits(game,id,root_bone,bones):return false
        # Retire only rigs. The player must retain the same Jolt controller.
        var actor:=game.get_motion(0)
        var last:=root_bone.global_position
        var layer:=game.motion_layer
        var mask:=game.motion_mask
        if not game.configure_motion(2,game.motion_limit,game.motion_radius,layer,mask):return false
        for tick in 3:await tree.physics_frame
        data=game.read_entity(id)
        if not data or not data.has_native_rig() or data.has_shell() or game.get_motion(id):return false
        var again:=game.adopt_rig(id,layer,mask|game.static_layer)
        if not again or not game.get_motion(0) or actor!=game.get_motion(0):return false
        var resumed:=again.get_child(0,true) as RigidBody3D
        if not resumed:return false
        var drift:=resumed.global_position.distance_to(last)
        print("NPC RIG RESUME ",id," delta ",drift)
        if drift>.25 or not game.release_motion(id):return false
        return game.configure_motion(3,game.motion_limit,game.motion_radius,layer,mask)
    return false

static func check_rig_hits(game:GammaR4World,id:int,pelvis:RigidBody3D,bones:Array) -> bool:
    var reports:=[]
    var listener:=func(key,bone,impulse,torque,hits):
        if key==id:reports.append([bone,impulse,torque,hits])
    game.rig_hit.connect(listener)
    # Use the actual script_game_object -> GE_HIT -> xrGame handler.
    # These are sent in one Lua invocation so the two head hits share a tick.
    var command:="""local npc=level.object_by_id(%d)
local source=level.object_by_id(0)
if not npc or npc:alive() or not source then return "bad-target" end
local function deliver(name,x,y,z,strength)
    local h=hit()
    h:bone(name)
    h.type=hit.strike
    h.draftsman=source
    h.power=0.01
    h.direction=vector():set(x,y,z)
    h.impulse=strength
    npc:hit(h)
end
deliver("bip01_head",1,0,0,8)
deliver("bip01_head",0,0,1,6)
deliver("bip01_pelvis",0,1,0,72)
return "sent" """%id
    # The previous graph can still be pushing the falling body. Measure
    # the response from rest, including the delay before GE_HIT is handled.
    var settled:=0
    for tick in 240:
        await game.get_tree().physics_frame
        if not is_instance_valid(pelvis):return false
        settled=settled+1 if pelvis.linear_velocity.length()<.16 else 0
        if settled>=6:break
    print("XR RIG BEFORE ",pelvis.global_position," velocity ",pelvis.linear_velocity," settled ",settled)
    if settled<6:return false
    var before:=pelvis.global_position
    var answer:=game.invoke_lua(command)
    print("XR HIT PACKETS ",answer)
    if answer.get("text","")!="sent":return false
    var rise:=0.0
    var up_speed:=0.0
    for i in 45:
        await game.get_tree().physics_frame
        if not is_instance_valid(pelvis):return false
        rise=maxf(rise,(pelvis.global_position-before).dot(game.global_basis.y))
        up_speed=maxf(up_speed,pelvis.linear_velocity.dot(game.global_basis.y))
    print("XR RIG HITS ",reports," rise ",rise," speed ",up_speed)
    if reports.size()!=2 or rise<.01 or up_speed<.2:return false
    var seen_head:=false
    var seen_root:=false
    for report in reports:
        var part:=game.rig_bone(id,report[0])
        var linear:Vector3=game.global_basis.inverse()*report[1]
        var angular:Vector3=report[2]
        if not bones.has(part) or not angular.is_finite():return false
        if part==pelvis:
            seen_root=report[3]==1 and linear.distance_to(Vector3(0,72,0))<1.0
        else:
            seen_head=report[3]==2 and linear.distance_to(Vector3(8,0,-6))<.25 and angular.length()>.001
    if not seen_root or not seen_head:return false
    var service:=GammaR4Gameplay.new()
    service.name="HitService"
    game.add_child(service)
    var accepted:=[]
    var errors:=[]
    service.hit_submitted.connect(func(token,who):accepted.append([token,who]))
    service.command_failed.connect(func(token,action,message):errors.append([token,action,message]))
    if service.submit_rig_hit(0,id,"bad'name",5,Vector3.RIGHT)!=0:return false
    if service.submit_rig_hit(0,id,"bip01_head",5,Vector3.ZERO)!=0:return false
    if errors.size()!=2:return false
    errors.clear()
    var direction:=game.global_basis*Vector3(0,0,1)
    var token:=0
    if OS.has_feature("editor"):
        token=service.submit_rig_hit(0,id,"bip01_pelvis",5,direction)
        if token<=0:return false
    else:
        var graph:=Node.new()
        graph.set_script(load("res://rig-hit-test.torch"))
        game.add_child(graph)
        graph.queue_free()
    for i in 24:await game.get_tree().physics_frame
    game.rig_hit.disconnect(listener)
    service.queue_free()
    print("XR RIG COMMAND ",accepted," errors ",errors," total ",reports.size())
    if accepted.size()!=1 or accepted[0][0]<=0 or accepted[0][1]!=id:return false
    if token and accepted[0][0]!=token:return false
    if not errors.is_empty() or reports.size()!=3:return false
    if reports[2][3]!=1 or reports[2][1].distance_to(direction*5)>.1:return false
    var state:=game.read_entity(id)
    return state!=null and state.has_native_rig() and not state.has_shell()

static func check_navigation(world:GammaR4World,id:int) -> bool:
    var actor:=world.get_motion(0)
    if not actor or not world.get_motion(id):return false
    var policy:=world.motion_policy
    var radius:=world.motion_radius
    var layer:=world.motion_layer
    var mask:=world.motion_mask
    if not world.configure_motion(policy,1,radius,layer,mask):return false
    for i in 5:await world.get_tree().physics_frame
    var data:=world.read_entity(id)
    var kind:=str(world.invoke_lua("return gre_character_backend(%d)"%id).get("text",""))
    print("GRE LIGHTWEIGHT ",id," backend ",kind," capsule ",world.get_motion(id))
    if not data or not data.uses_navigation() or world.get_motion(id) or kind!="navigation":return false
    if world.navigation_step(id,Vector3.UP) or world.navigation_step(id,Vector3.RIGHT) or world.navigation_step(0,Vector3.RIGHT*.1):return false
    var before:=data.position()
    var step:=Vector3(.12,0,0)
    if not world.navigation_step(id,world.global_basis*step):return false
    var moved:=world.read_entity(id)
    if not moved or not moved.uses_navigation():return false
    var delta:=moved.position()-before
    print("GRE NAV STEP ",delta)
    if absf(delta.x-step.x)>.003 or absf(delta.z)>.003 or absf(delta.y)>1.0:return false
    return world.get_motion(0)==actor

static func check_dormant_death(world:GammaR4World,id:int,unload:bool=false) -> bool:
    if id<=0:return false
    var actor:=world.get_motion(0)
    var limit:=maxi(world.motion_limit,4)
    var radius:=world.motion_radius
    var mask:=world.motion_mask
    var layer:=world.motion_layer
    var previous_static:=world.static_collision
    var player_key:=world.persistent_id(0)
    if unload and not world.configure_static_collision(2,world.static_layer):return false
    if not world.configure_motion(1 if unload else 3,1,radius,layer,mask):return false
    for tick in 6:await world.get_tree().physics_frame
    if unload and (world.get_static_collision() or not world.is_player_motion_pending()):return false
    var data:=world.read_entity(id)
    if not data or not data.uses_navigation() or world.get_motion(id):return false
    var command:=world.invoke_lua("local npc=level.object_by_id(%d) if npc and npc:alive() then npc:kill(npc) return 'sent' end"%id)
    if command.get("text","")!="sent":return false
    for tick in 45:
        await world.get_tree().physics_frame
        data=world.read_entity(id)
        if not data or data.has_shell() or world.get_motion(id):return false
    if data.alive() or data.uses_navigation() or not data.has_native_rig():return false
    var saved:=world.inspect_motion(id,true)
    if saved.get("bones",[]).size()<2:return false
    # inspect_motion already converts from level space into world coordinates.
    var where:Vector3=saved.position
    var arrivals:=[]
    world.ragdoll_entered.connect(func(key,holder):
        if key!=id:return
        var bone:=holder.get_child(0,true) as RigidBody3D
        if bone:arrivals.append([bone.global_position.distance_to(where),bone.linear_velocity.length()]))
    if unload:
        if world.get_static_collision() or not world.configure_static_collision(previous_static,world.static_layer):return false
        print("DORMANT WITHOUT CFORM ",id," bones ",saved.bones.size())
    if not world.configure_motion(3,limit,radius,layer,mask):return false
    for tick in 240:
        await world.get_tree().physics_frame
        if not arrivals.is_empty():break
    print("GRE DORMANT RIG ",id," parts ",saved.bones.size()," arrival ",arrivals)
    if arrivals.size()!=1 or arrivals[0][0]>.002 or arrivals[0][1]>.001:return false
    for tick in 10:await world.get_tree().physics_frame
    data=world.read_entity(id)
    if unload:
        if not world.get_motion(0) or player_key<=0 or player_key!=world.persistent_id(0):return false
    elif actor!=world.get_motion(0):return false
    return world.get_motion(id)!=null and data!=null and not data.has_shell() and data.has_native_rig()

static func check_mutants(world:GammaR4World,center:Vector3,sections:PackedStringArray) -> bool:
    if sections.is_empty() or sections.size()>12:return false
    var tree:=world.get_tree()
    var player:=world.get_motion(0)
    var layer:=world.motion_layer
    var mask:=world.motion_mask
    var ok:=true
    for index in sections.size():
        var section:=sections[index]
        if not section.is_valid_ascii_identifier():return false
        var cls:=world.invoke_lua("local i=system_ini() if i:section_exist('%s') then return i:r_string('%s','class') end return 'missing'"%[section,section])
        print("MUTANT SECTION ",section," ",cls)
        if cls.get("text","missing")=="missing":
            ok=false
            continue
        if not world.configure_motion(3,1,1.0,layer,mask):return false
        for tick in 3:await tree.physics_frame
        var marker:=GammaR4Spawn.new()
        marker.auto_spawn=false
        marker.section=section
        marker.position=center+Vector3(2.65,0.0,0).rotated(Vector3.UP,TAU*index/sections.size())
        var rejected:=[]
        marker.failed.connect(func(why):rejected.append(why))
        world.add_child(marker)
        marker.spawn()
        var id:=-1
        for tick in 180:
            await tree.physics_frame
            if not rejected.is_empty():break
            id=marker.spawned_id
            if id>0 and world.read_entity(id):break
        if id<=0 or not rejected.is_empty():
            print("MUTANT SPAWN FAILED ",section," ",rejected)
            ok=false
            continue
        var data:=world.read_entity(id)
        var state:=world.invoke_lua("return gre_character_backend(%d)"%id)
        print("MUTANT NAV ",id," ",state)
        if not data or not data.is_monster() or not data.alive() or not data.uses_navigation() or state.get("text","")!="navigation":return false
        if world.monster_leap(id,marker.global_position,.6):return false
        if not world.navigation_step(id,world.global_basis*Vector3(.06,0,0)):return false
        if not world.configure_motion(3,32,9.0,layer,mask):return false
        for tick in 90:
            await tree.physics_frame
            if world.get_motion(id):break
        var capsule:=world.get_motion(id) as CharacterBody3D
        state=world.invoke_lua("local b,d=gre_character_backend(%d,true) return d and b or 'indirect'"%id)
        print("MUTANT JOLT ",id," ",state," capsule ",capsule)
        if not capsule or state.get("text","")!="jolt" or world.get_motion(0)!=player:return false
        if section=="dog_normal":
            if not await check_leap(world,marker,capsule):return false
            capsule=world.get_motion(id) as CharacterBody3D
            if not capsule or world.get_motion(0)!=player:return false
        var command:=world.invoke_lua("local npc=level.object_by_id(%d) if npc and npc:alive() then npc:kill(npc) return 'sent' end"%id)
        if command.get("text","")!="sent":return false
        for tick in 120:
            await tree.physics_frame
            data=world.read_entity(id)
            if data and not data.alive() and world.get_motion(id) and not (world.get_motion(id) is CharacterBody3D):break
        if not data:return false
        var rig:=world.get_motion(id)
        print("MUTANT DEATH ",section," native ",data.has_native_rig()," shell ",data.has_shell()," holder ",rig)
        if not rig or not data.has_native_rig() or data.has_shell() or data.alive():
            ok=false
            continue
        var parts:=rig.get_children(true).filter(func(child):return child is RigidBody3D)
        var joints:=rig.get_children(true).filter(func(child):return child is Joint3D)
        if parts.size()<2 or joints.size()!=parts.size()-1:return false
        var root:=world.rig_bone(id)
        if not root or not world.apply_rig_impulse(id,Vector3.UP*root.mass):return false
        var origin:=root.global_position
        for tick in 24:
            await tree.physics_frame
            if world.get_motion(id)!=rig:return false
            for body in parts:
                if not is_instance_valid(body) or not body.global_position.is_finite() or body.global_position.distance_to(origin)>10:return false
        print("MUTANT STABLE ",section," root ",root.get_meta("bone_id")," parts ",parts.size()," joints ",joints.size())
    return ok and world.get_motion(0)==player

static func check_leap(world:GammaR4World,marker:GammaR4Spawn,body:CharacterBody3D) -> bool:
    var id:=marker.spawned_id
    var tree:=world.get_tree()
    var link:=GammaR4Object.new()
    link.name="MutantLink"
    if not link.follow_spawn(marker):return false
    world.add_child(link)
    var landing:=Marker3D.new()
    landing.name="Landing"
    world.add_child(landing)
    for tick in 45:
        await tree.physics_frame
        if body.is_on_floor() and link.online:break
    var start:=body.global_position
    var offset:=world.global_basis*Vector3(0,0,1.25)
    landing.global_position=start+offset
    print("LEAP READY ",id," ",start," floor ",body.is_on_floor()," online ",link.online," gravity ",body.get_gravity())
    if not body.is_on_floor() or not link.online or link.is_leaping():return false
    if world.monster_leap(0,start,.6) or world.monster_leap(id,start+offset*27,.6) or link.leap_to(landing,0.0):return false
    if OS.has_feature("editor"):
        if not link.leap_to(landing,.6):return false
    else:
        var graph:=Node.new()
        graph.set_script(load("res://leap-test.torch"))
        world.add_child(graph)
        graph.queue_free()
    if not link.is_leaping() or link.leap_to(landing,.6):return false
    var peak:=0.0
    var ticks:=0
    for tick in 90:
        await tree.physics_frame
        if world.get_motion(id)!=body:return false
        var delta:=body.global_position-start
        if not delta.is_finite() or delta.length()>2.0:return false
        peak=maxf(peak,delta.dot(world.global_basis.y))
        ticks+=1
        if not link.is_leaping():break
    var miss:=(body.global_position-landing.global_position).slide(world.global_basis.y).length()
    print("LEAP LANDED ",id," ticks ",ticks," peak ",peak," horizontal error ",miss," floor ",body.is_on_floor())
    if link.is_leaping() or not body.is_on_floor() or peak<.27 or miss>.24:return false
    # Shrink the budget on the return jump. A real landing must precede retirement.
    landing.global_position=start
    if not link.leap_to(landing,.6):return false
    for tick in 6:await tree.physics_frame
    if not world.configure_motion(3,1,1.0,world.motion_layer,world.motion_mask):return false
    var retained:=0
    for tick in 80:
        await tree.physics_frame
        if not world.get_motion(id):break
        if world.get_motion(id)!=body:return false
        retained+=1
    var data:=world.read_entity(id)
    print("LEAP RETIRE ",id," retained ",retained," navigation ",data!=null and data.uses_navigation())
    if retained<12 or world.get_motion(id) or not data or not data.uses_navigation() or link.is_leaping():return false
    if not world.configure_motion(3,32,9.0,world.motion_layer,world.motion_mask):return false
    for tick in 45:
        await tree.physics_frame
        if world.get_motion(id):break
    var resumed:=world.get_motion(id) as CharacterBody3D
    if not resumed or resumed.global_position.distance_to(start)>.4:return false
    # A GRE-only obstacle does not exist in xrGame's level collision database.
    # The capsule must hit it and land on the starting side.
    var obstacle:=StaticBody3D.new()
    obstacle.collision_layer=world.static_layer
    var collider:=CollisionShape3D.new()
    var box:=BoxShape3D.new()
    box.size=Vector3(2.0,3.0,.1)
    collider.shape=box
    obstacle.add_child(collider)
    obstacle.position=world.to_local(start)+Vector3(0,1,1.1)
    world.add_child(obstacle)
    for tick in 20:
        await tree.physics_frame
        if resumed.is_on_floor():break
    landing.global_position=start+offset*1.8
    if not link.leap_to(landing,.6):return false
    var contact:=false
    var distance:=0.0
    for tick in 90:
        await tree.physics_frame
        if world.get_motion(id)!=resumed:return false
        distance=maxf(distance,(resumed.global_position-start).dot(world.global_basis.z))
        for i in resumed.get_slide_collision_count():
            if resumed.get_slide_collision(i).get_collider()==obstacle:contact=true
        if not link.is_leaping():break
    print("LEAP OBSTACLE ",id," contact ",contact," farthest ",distance," floor ",resumed.is_on_floor())
    obstacle.queue_free()
    link.queue_free()
    landing.queue_free()
    return contact and distance<1.1 and resumed.is_on_floor() and not world.monster_leaping(id)

static func check_assembly(game:GammaR4World) -> bool:
    var id:=-1
    var config:Dictionary={}
    var bucket:=-1
    for key in game.objects:
        if not game.has_native_assembly(key):continue
        var info:=game.inspect_motion(key,true)
        if info.is_empty():continue
        print("ASSEMBLY ",key," ",game.objects[key].section," bones ",info.bones," fixed ",info.fixed_bones," joints ",info.joints," limits ",info.joint_lower," -> ",info.joint_upper)
        if not info.native_prop or game.read_entity(key).has_shell():return false
        if info.joints.size()!=1 or info.joints[0]!=1:continue
        if game.objects[key].section=="vedro_01":bucket=key
        if game.objects[key].section=="freezer":
            id=key
            config=info
    if id<0 or bucket<0:return false
    var pail:=game.adopt_rig(bucket,0,0)
    if not pail:return false
    var shell:=game.rig_bone(bucket,0)
    if not shell or shell.get_child_count()!=3 or not game.rig_bone(bucket,4):return false
    for collider in shell.get_children():
        if not collider.shape is CylinderShape3D:return false
    print("SHAPELESS ROOT ",bucket," colliders ",shell.get_child_count()," mass ",shell.mass)
    if not game.release_motion(bucket) or game.read_entity(bucket).has_shell():return false
    var link:=GammaR4Object.new()
    link.name="AssemblyLink"
    link.object_id=id
    game.add_child(link)
    for tick in 10:
        await game.get_tree().physics_frame
        if link.online:break
    if not link.has_native_assembly():return false
    var rig:=link.adopt_rig(0,0)
    if not rig or not rig.get_meta(&"native_prop",false):return false
    for bone_id in config.bones:
        var part:=link.rig_bone(bone_id)
        if not part or part.freeze!=config.fixed_bones.has(bone_id):return false
        part.gravity_scale=0
        if not part.freeze:part.sleeping=false
    if not link.joint_state(1).is_empty() or link.drive_joint(0,1,1,1):return false
    var before:=link.joint_state(0)
    if not before.has("angle") or absf(before.angle)>.01:return false
    if OS.has_feature("editor"):
        if not link.drive_joint(0,0,1.0,60.0):return false
    else:
        var graph:=Node.new()
        graph.set_script(load("res://drive-hinge-test.torch"))
        game.add_child(graph)
        graph.queue_free()
    for tick in 16:await game.get_tree().physics_frame
    var after:=link.joint_state(0)
    if not after.has("angle"):return false
    var drift:float=after.anchor_a.distance_to(after.anchor_b)
    print("JOLT HINGE ",id," ",before.angle," -> ",after.angle," drift ",drift," load ",after.force," torque ",after.torque)
    if after.angle<.025 or after.angle>after.upper+.02 or drift>.02:return false
    if not link.release_motion() or not link.joint_state(0).is_empty():return false
    var again:=link.adopt_rig(0,0)
    if not again or again==rig:return false
    var resumed:=link.joint_state(0)
    if not resumed.has("angle"):return false
    if resumed.get("motor_speeds")!=Vector3.RIGHT or resumed.get("motor_limits")!=Vector3(60,0,0):return false
    print("HINGE RESUMED ",id," ",resumed.angle," limits ",resumed.lower," ",resumed.upper)
    if absf(resumed.angle-after.angle)>.003 or resumed.lower!=before.lower or resumed.upper!=before.upper:return false
    for bone_id in config.bones:link.rig_bone(bone_id).gravity_scale=0
    if not link.drive_joint(0,0,-1.0,60.0):return false
    for tick in 12:await game.get_tree().physics_frame
    var reversed:=link.joint_state(0)
    if not reversed.has("angle") or reversed.angle>=resumed.angle-.01 or reversed.angle<reversed.lower-.02:return false
    print("HINGE REVERSED ",id," ",reversed.angle)
    if not link.drive_joint(0,0,0.0,0.0):return false
    var service:=GammaR4Gameplay.new()
    game.add_child(service)
    var deliveries:=[]
    var receive:=func(key,bone,impulse,_torque,hits):
        if key==id:deliveries.append([bone,impulse,hits])
    game.rig_hit.connect(receive)
    if service.submit_rig_hit(0,id,"door",5.0,Vector3.RIGHT)<=0:return false
    for tick in 20:await game.get_tree().physics_frame
    game.rig_hit.disconnect(receive)
    service.queue_free()
    print("HINGE HIT ",id," ",deliveries)
    if deliveries.size()!=1 or deliveries[0][0]!=2 or deliveries[0][2]!=1 or deliveries[0][1].distance_to(Vector3.RIGHT*5)>.1:return false
    if not link.release_motion() or game.read_entity(id).has_shell():return false
    link.queue_free()
    return true

static func cycle_world(world:GammaR4World) -> bool:
    var tree:=world.get_tree()
    var core=world.runtime
    var old_id:=world.persistent_id(0)
    var actor:=world.get_motion(0)
    var old_cycle:int=world.last_step.load_cycle
    var old_frame:int=world.last_step.frame
    var old_direct:int=world.last_step.direct_passes
    var old_legacy:int=world.last_step.legacy_passes
    var old_thread:int=world.last_step.thread
    var stops:=[]
    var starts:=[]
    var late:=[]
    if old_id<=0 or not actor or world.new_game():return false
    var signal_stop:=func():stops.append(1)
    var signal_start:=func():starts.append(1)
    var token:=world.execute_lua("return 'old-world'")
    var on_reply:=func(id,result):
        if id==token:late.append(result)
    world.reply.connect(on_reply)
    world.menu_entered.connect(signal_stop)
    world.world_ready.connect(signal_start)
    print("LEAVE WORLD ",old_cycle," ",old_frame," ",old_id," thread ",old_thread)
    if token<=0 or not world.return_to_menu() or world.return_to_menu():return false
    for n in 8:await tree.physics_frame
    print("MENU ",world.in_menu()," old actor ",is_instance_valid(actor)," callbacks ",stops," late ",late)
    if not world.in_menu() or is_instance_valid(actor) or stops.size()!=1 or not late.is_empty():return false
    if world.runtime!=core or world.resolve_id(old_id)!=-1 or world.get_motion(0) or not world.objects.is_empty():return false
    if world.get_static_collision() or not world.current.is_empty() or not core.snapshot(true).is_empty():return false
    if world.execute_lua("return 3") or not world.new_game() or world.new_game():return false
    var until:=Time.get_ticks_msec()+60000
    while Time.get_ticks_msec()<until and world.runtime and (starts.is_empty() or not world.get_motion(0)):
        await tree.process_frame
    if not world.runtime or world.last_step.is_empty():return false
    world.reply.disconnect(on_reply)
    world.menu_entered.disconnect(signal_stop)
    world.world_ready.disconnect(signal_start)
    var new_id:=world.persistent_id(0)
    if old_direct>0:
        print("RESTART RENDER ",old_direct," -> ",world.last_step.direct_passes," legacy ",old_legacy," -> ",world.last_step.legacy_passes)
        if world.last_step.direct_passes<=old_direct or world.last_step.legacy_passes!=old_legacy:return false
    print("NEW WORLD ",world.last_step.load_cycle," ",world.last_step.frame," ",new_id," thread ",world.last_step.thread," starts ",starts)
    return core==world.runtime and not world.in_menu() and starts.size()==1 and late.is_empty() and world.last_step.thread==old_thread and world.last_step.load_cycle>old_cycle and world.last_step.frame>old_frame and new_id>0 and new_id!=old_id and world.resolve_id(old_id)==-1 and world.resolve_id(new_id)==0 and world.get_motion(0) is CharacterBody3D and world.get_static_collision()!=null

static func start_menu(world:GammaR4World) -> bool:
    var tree:=world.get_tree()
    var start:=Time.get_ticks_msec()
    while not world.in_menu() and world.runtime and Time.get_ticks_msec()-start<30000:
        await tree.process_frame
    if not world.in_menu() or not world.current.is_empty() or world.persistent_id(0) or world.get_motion(0):return false
    var core=world.runtime
    for n in 6:await tree.physics_frame
    print("INITIAL MENU empty ",core.snapshot(true).is_empty()," mounted ",core.active())
    return core.active() and core.snapshot(true).is_empty() and not world.return_to_menu() and world.new_game()

static func pause_game(world:GammaR4World) -> bool:
    var tree:=world.get_tree()
    var body:=RigidBody3D.new()
    body.gravity_scale=0
    body.collision_layer=0
    body.collision_mask=0
    body.linear_velocity=Vector3(3,0,0)
    world.add_child(body)
    for n in 4:await tree.process_frame
    var frame:int=world.last_step.frame
    var pos:=body.global_position
    var events:=[]
    var callback:=func(paused):events.append(paused)
    world.pause_changed.connect(callback)
    var ok:=world.set_game_paused(true) and world.is_game_paused() and tree.paused
    for n in 8:await tree.process_frame
    ok=ok and world.last_step.frame==frame and body.global_position==pos and not world.execute_lua("return 1")
    print("PAUSE ",frame," -> ",world.last_step.frame," body drift ",body.global_position.distance_to(pos))
    if not world.set_game_paused(false):return false
    for n in 4:await tree.physics_frame
    print("UNPAUSE ",world.last_step.frame," motion ",body.global_position.distance_to(pos)," events ",events)
    world.pause_changed.disconnect(callback)
    ok=ok and events==[true,false] and world.last_step.frame>frame and body.global_position.x>pos.x
    body.queue_free()
    return ok

static func checkpoint_menu(world:GammaR4World,saves:GammaR4Save,marker:GammaR4Spawn,section:String="sim_default_stalker_1") -> bool:
    var tree:=world.get_tree()
    var core=world.runtime
    var original:=world.persistent_id(0)
    var item:=marker.spawned_identity
    var cycle:int=world.last_step.load_cycle
    var replies:=[]
    var cb:=func(slot):replies.append(slot)
    var left:=[]
    var born:=func():left.append("new")
    var spawned:=func(_id):left.append("spawn")
    var failed:=[]
    var fail:=func(_slot,reason):failed.append(reason)
    world.world_ready.connect(born)
    marker.spawned.connect(spawned)
    world.world_restored.connect(cb)
    saves.operation_failed.connect(fail)
    if not await prepare_prop_save(world,saves.progress,section):return false
    var regions:=await prepare_regions(world)
    if regions.is_empty() or not saves.save_world(47):return false
    while saves.is_busy():await tree.process_frame
    var unchanged:GammaR4Save.RegionArchive
    if not failed.is_empty() or not saves.save_world(47):return false
    while saves.is_busy():
        if saves._archive:unchanged=saves._archive
        await tree.process_frame
    if not unchanged or not unchanged.created.is_empty() or not unchanged.obsolete.is_empty():return false
    print("REGION NO CHANGE writes ",unchanged.created.size())
    var prior:=saves.progress._read_slot(47)
    if not failed.is_empty() or not saves._read_regions(47,prior) or not prior.has("region_sha256"):return false
    var prior_path:=saves._archive_path(47,prior.world_tag)
    var storage:=GammaR4Save.RegionArchive
    if not regions.a.has_deferred_page() or regions.b.has_deferred_page():return false
    var old_index:=storage.read(prior_path,prior.world_tag,prior.region_sha256)
    if old_index.is_empty():return false
    var west_path:String=storage.location(old_index.entries[&"west"].page)
    var east_path:String=storage.location(old_index.entries[&"east"].page)
    var stamp:=FileAccess.get_modified_time(west_path)
    # Only the active eastern scene changes. A failed manifest may neither
    # replace its committed data nor leave an orphan page.
    regions.b.get_content().get_node("Point6199").position=Vector3(1,2,3)
    # An oversized graph must not replace the paired native/region generation.
    for index in 9000:
        saves.progress.set_flag(str(index)+"q".repeat(117),true)
    if not saves.save_world(47):return false
    while saves.is_busy():await tree.process_frame
    for index in 9000:
        saves.progress._flags.erase(str(index)+"q".repeat(117))
    if failed!=["Failed to commit checkpoint"] or FileAccess.get_sha256(prior_path)!=prior.region_sha256:return false
    var retained:=saves.progress._read_slot(47)
    if retained.get("world_tag")!=prior.world_tag or not saves._read_regions(47,retained):return false
    if FileAccess.file_exists(saves._archive_path(47,"1" if prior.world_tag.begins_with("0") else "0")):return false
    if not FileAccess.file_exists(east_path) or DirAccess.get_files_at(storage.directory(prior_path)).size()!=2:return false
    print("REGION ROLLBACK generation ",prior.world_tag.left(1))
    failed.clear()
    if not arm_fall(world,saves):return false
    saves.progress.add_to_counter("visits",9)
    if original<=0 or item<=0 or not saves.save_world(47):return false
    var batch:GammaR4Save.RegionArchive
    while saves.is_busy():
        if saves._archive:batch=saves._archive
        await tree.process_frame
    if not batch or batch.created.size()!=1 or FileAccess.file_exists(east_path) or stamp!=FileAccess.get_modified_time(west_path):return false
    if not failed.is_empty() or not saves.checkpoint_slots().has(47):
        print("SAVE REJECTED ",failed)
        return false
    if not check_fall_checkpoint(world,saves,47):return false
    var slot_meta:=saves.progress._read_slot(47)
    if slot_meta.has("regions") or not slot_meta.has("region_sha256") or not saves._read_regions(47,slot_meta):return false
    var frozen:Dictionary=slot_meta.regions
    var west:Dictionary=frozen.entries[&"west"]
    var east:Dictionary=frozen.entries[&"east"]
    if west.has("objects") or not west.has("page") or not east.has("objects") or east.has("page"):return false
    if storage.location(west.page)!=west_path or not regions.a.has_deferred_page():return false
    var entries:Dictionary=bytes_to_var(east.objects)
    if not entries[NodePath(".")].sleeping or entries.size()!=6201:return false
    var raw_bytes:int=west.page.raw+east.objects.size()
    var pack_path:=saves._archive_path(47,slot_meta.world_tag)
    if pack_path==prior_path or FileAccess.file_exists(prior_path):return false
    var packed:=FileAccess.get_file_as_bytes(pack_path)
    print("REGION ARCHIVE raw ",raw_bytes," index ",packed.size()," writes ",batch.created.size()," deferred ",west.page.raw)
    if raw_bytes<=GammaProgress.MAX_BYTES or packed.is_empty() or packed.size()>1024 or DirAccess.get_files_at(storage.directory(pack_path)).size()!=2:return false
    regions.west_path=west_path
    regions.shared.reset_regions()
    if not regions.b.get_content().position.is_zero_approx():return false
    saves.progress.add_to_counter("visits",2)
    if not world.set_game_paused(true) or not world.return_to_menu():return false
    for n in 6:await tree.physics_frame
    if not world.in_menu() or world.is_game_paused() or tree.paused:return false
    if saves.load_world(100) or not world.in_menu() or failed.size()!=1:return false
    failed.clear()
    var archive:=FileAccess.open(pack_path,FileAccess.READ_WRITE)
    if not archive:return false
    archive.seek_end(-1)
    archive.store_8(packed[-1]^1)
    archive.close()
    if saves.load_world(47) or failed!=["Region checkpoint missing, altered or incompatible"] or not world.in_menu():return false
    print("REGION CORRUPTION REJECTED")
    failed.clear()
    archive=FileAccess.open(pack_path,FileAccess.READ_WRITE)
    archive.seek_end(-1)
    archive.store_8(packed[-1])
    archive.close()
    var data:=saves.progress._read_slot(47)
    var digest:String=data.world_sha256
    data.world_sha256="bad"
    if not saves.progress._write_slot(47,data,data.world_tag):return false
    var rejected:=not saves.load_world(47) and failed==["Native checkpoint missing or altered"] and world.in_menu()
    data.world_sha256=digest
    if not saves.progress._write_slot(47,data,data.world_tag) or not rejected:
        print("DAMAGED CHECKPOINT ",failed)
        return false
    failed.clear()
    if not saves.load_world(47):
        print("MENU LOAD REJECTED ",failed)
        return false
    var deadline:=Time.get_ticks_msec()+70000
    while failed.is_empty() and world.runtime and (not replies.size() or not world.get_motion(0)) and Time.get_ticks_msec()<deadline:
        await tree.process_frame
    print("CHECKPOINT ",replies," errors ",failed," new events ",left," visits ",saves.progress.counter("visits")," actor ",original," -> ",world.persistent_id(0)," marker ",item," -> ",marker.spawned_identity)
    if replies!=[47] or not failed.is_empty() or not left.is_empty() or saves.progress.counter("visits")!=9 or world.persistent_id(0)!=original or marker.spawned_identity!=item or world.last_step.load_cycle!=cycle+1:return false
    if not await check_prop_save(world,saves.progress):return false
    if not world.get_motion(0) is CharacterBody3D:return false
    # This item didn't exist at checkpoint time. Loading must retire its
    # subscription while the player's watch resumes against the saved key.
    var service:=GammaR4Gameplay.new()
    world.add_child(service)
    var gifts:=[]
    service.item_given.connect(func(_t,_s,id):gifts.append(id))
    if not service.give_item("bandage"):return false
    for tick in 120:
        if gifts:break
        await tree.physics_frame
    service.queue_free()
    if gifts.size()!=1:return false
    var later:=world.persistent_id(gifts[0])
    var changes:=[]
    var losses:=[]
    var collect:=func(_slot,data):
        if data.identity==original or data.identity==later:
            if not changes.has(data.identity):changes.append(data.identity)
    var lost:=func(key,slot):losses.append([key,slot])
    world.resident_changed.connect(collect)
    world.resident_retired.connect(lost)
    if not world.watch_resident(original) or not world.watch_resident(later):return false
    for tick in 30:
        if changes.size()==2:break
        await tree.physics_frame
    if changes.size()!=2 or losses:return false
    changes.clear()
    var retired:=world.get_motion(0).get_instance_id()
    var menu_events:=[]
    var stops:=[]
    var menu_cb:=func():menu_events.append(1)
    var stop_cb:=func():stops.append(1)
    world.menu_entered.connect(menu_cb)
    world.stopped.connect(stop_cb)
    saves.progress.add_to_counter("visits",3)
    regions.shared.reset_regions()
    if not saves.load_world(47):return false
    if world.execute_lua("return 'stale'") or world.query_alife(0):return false
    deadline=Time.get_ticks_msec()+70000
    while failed.is_empty() and world.runtime and (replies.size()<2 or not world.get_motion(0)) and Time.get_ticks_msec()<deadline:
        await tree.process_frame
    world.menu_entered.disconnect(menu_cb)
    world.stopped.disconnect(stop_cb)
    world.world_ready.disconnect(born)
    marker.spawned.disconnect(spawned)
    world.world_restored.disconnect(cb)
    saves.operation_failed.disconnect(fail)
    for tick in 30:
        if changes and losses:break
        await tree.physics_frame
    world.resident_changed.disconnect(collect)
    world.resident_retired.disconnect(lost)
    print("RESTORED WATCH ",changes," RETIRED ",losses)
    if changes!=[original] or losses!=[[later,gifts[0]]] or world.watch_resident(later) or not world.watch_resident(original,false):return false
    print("LIVE CHECKPOINT ",replies," errors ",failed," starts ",left," stops ",stops," menus ",menu_events," retired ",not is_instance_id_valid(retired))
    if not menu_events.is_empty() or stops!=[1] or is_instance_id_valid(retired) or not failed.is_empty():return false
    if not await check_prop_save(world,saves.progress):return false
    if not await verify_regions(regions):return false
    return world.runtime==core and replies==[47,47] and left.is_empty() and saves.progress.counter("visits")==9 and world.persistent_id(0)==original and marker.spawned_identity==item and marker.spawned_id>0 and world.get_motion(0) is CharacterBody3D and world.last_step.load_cycle==cycle+2

# Keep the active solver window out of the comparison. Release commits the
# exact settled and moving poses at the boundary, before the native save.
static func prepare_prop_save(world:GammaR4World,progress:GammaProgress,section:String="sim_default_stalker_1") -> bool:
    if not world.configure_scene_bodies(0,8,2,2):return false
    if not await prepare_dead_save(world,progress,section):return false
    var door:=-1
    var prop:=-1
    var pail:=-1
    for slot in world.objects:
        if pail<0 and world.objects[slot].section=="vedro_01" and world.has_native_assembly(slot):pail=slot
        if door<0 and world.objects[slot].section=="freezer" and world.has_native_assembly(slot):door=slot
        if prop<0 and world.inspect_body(slot).get("native_prop",false):prop=slot
        if door>=0 and prop>=0 and pail>=0:break
    print("JOLT SAVE SELECTION ",door," ",prop," ",pail)
    if pail<1 or not world.adopt_rig(pail,0,0):return false
    for part_id in [0,4]:world.rig_bone(pail,part_id).sleeping=true
    if world.drive_joint(pail,0,1,1.0,1.0) or world.drive_joint(pail,0,0,0.0,-1.0):return false
    if not world.drive_joint(pail,0,0,-.85,42.5):return false
    if not world.release_motion(pail):return false
    var drive:=world.inspect_motion(pail,true)
    if drive.is_empty() or not drive.motor_speeds[0].is_equal_approx(Vector3(-.85,0,0)) or drive.motor_limits[0]!=Vector3(42.5,0,0):return false
    progress.add_to_counter("pail_slot",pail)
    if door<1 or prop<1 or not world.adopt_rig(door,0,0):return false
    var leaf:=world.rig_bone(door,2)
    if not leaf:return false
    leaf.gravity_scale=0
    leaf.sleeping=false
    if not world.drive_joint(door,0,0,1.0,60.0):return false
    for n in 16:await world.get_tree().physics_frame
    if not world.drive_joint(door,0,0,0.0,0.0):return false
    leaf.linear_velocity=Vector3.ZERO
    leaf.angular_velocity=Vector3.ZERO
    leaf.sleeping=true
    var angle:float=world.joint_state(door,0).get("angle",0.0)
    if angle<.04 or not world.release_motion(door):return false
    var moving:=world.adopt_body(prop,0,0)
    if not moving:return false
    moving.sleeping=false
    moving.linear_velocity=Vector3(.61,.22,-.73)
    moving.angular_velocity=Vector3(.36,-1.12,.59)
    if not world.release_body(prop):return false
    progress.add_to_counter("rig_angle",roundi(angle*1000000))
    for slot in [door,prop,pail]:
        var key:=world.persistent_id(slot)
        if key<=0 or not progress.set_flag("prop_%016x"%key,true):return false
    progress.add_to_counter("rig_slot",door)
    progress.add_to_counter("moving_slot",prop)
    print("JOLT SAVE ANGLE ",angle," velocity ",world.inspect_body(prop).get("linear_velocity"))
    return true

static func check_prop_save(world:GammaR4World,progress:GammaProgress) -> bool:
    if not await check_dead_save(world,progress):return false
    var door:=progress.counter("rig_slot")
    var prop:=progress.counter("moving_slot")
    var pail:=progress.counter("pail_slot")
    for slot in [door,prop,pail]:
        if not progress.flag("prop_%016x"%world.persistent_id(slot)):return false
    var info:=world.inspect_body(prop)
    print("JOLT RESTORED VELOCITIES ",info.get("linear_velocity")," ",info.get("angular_velocity")," sleeping ",info.get("sleeping"))
    if not info.get("native_prop",false) or info.sleeping or info.linear_velocity.distance_to(Vector3(.61,.22,-.73))>.0001 or info.angular_velocity.distance_to(Vector3(.36,-1.12,.59))>.0001:return false
    if not world.adopt_rig(door,0,0):return false
    var state:=world.joint_state(door,0)
    var leaf:=world.rig_bone(door,2)
    if not leaf or not state.has("angle"):return false
    var drift:float=state.anchor_a.distance_to(state.anchor_b)
    var diff:=absf(state.angle-progress.counter("rig_angle")*.000001)
    print("JOLT RESTORED HINGE ",state.angle," error ",diff," drift ",drift," sleeping ",leaf.sleeping)
    if not leaf.sleeping or diff>=.0001 or drift>=.02 or state.get("motor_limits")!=Vector3.ZERO or not world.release_motion(door):return false
    if not world.adopt_rig(pail,0,0):return false
    var before:=world.joint_state(pail,0)
    if not before.has("angle") or not before.has("motor_speeds"):return false
    print("JOLT RESTORED DRIVE ",before.motor_speeds," effort ",before.motor_limits)
    if not before.motor_speeds.is_equal_approx(Vector3(-.85,0,0)) or before.motor_limits!=Vector3(42.5,0,0):return false
    for part_id in [0,4]:
        var body:=world.rig_bone(pail,part_id)
        if not body:return false
        body.gravity_scale=0
        if body.sleeping:return false
    # Let the restored actuator run without a fresh graph command.
    for n in 14:await world.get_tree().physics_frame
    var after:=world.joint_state(pail,0)
    if not after.has("angle"):return false
    print("JOLT DRIVE TRAVEL ",before.angle," -> ",after.angle)
    if after.angle>=before.angle-.02 or not world.drive_joint(pail,0,0,0,0):return false
    if not world.release_motion(pail) or not world.adopt_rig(pail,0,0):return false
    var off:=world.joint_state(pail,0)
    print("JOLT DISENGAGED ",off.get("motor_speeds")," effort ",off.get("motor_limits"))
    return off.get("motor_limits")==Vector3.ZERO and off.get("motor_speeds")==Vector3.ZERO and world.release_motion(pail)

# Hash the complete dormant snapshot through the graph API. Only the digest
# travels through GammaProgress. The bone data must come back from xrGame.
static func rig_fingerprint(state:Dictionary) -> String:
    var digest:=HashingContext.new()
    digest.start(HashingContext.HASH_SHA256)
    for field in ["bones","joint_parents","joint_children","joint_lower","joint_upper","motor_speeds","motor_limits","sleeping_bones","bone_poses","bone_linear_velocities","bone_angular_velocities"]:
        if not state.has(field):return ""
        digest.update(var_to_bytes(state[field]))
    return digest.finish().hex_encode()

static func prepare_dead_save(world:GammaR4World,progress:GammaProgress,section:String) -> bool:
    var tree:=world.get_tree()
    var limit:=world.motion_limit
    var radius:=world.motion_radius
    var layer:=world.motion_layer
    var mask:=world.motion_mask
    if not world.configure_motion(3,1,1.0,layer,mask):return false
    for tick in 5:await tree.physics_frame
    var mark:=GammaR4Spawn.new()
    mark.auto_spawn=false
    mark.section=section
    mark.position=Vector3(253.8,20.01,-550.824)
    world.add_child(mark)
    mark.spawn()
    var id:=-1
    for tick in 150:
        await tree.physics_frame
        id=mark.spawned_id
        if id>0 and world.read_entity(id):break
    var data:=world.read_entity(id)
    print("CHECKPOINT NPC ",id," ",section," navigation ",data!=null and data.uses_navigation())
    if id<=0 or not data or not data.alive() or not data.uses_navigation():return false
    var key:=world.persistent_id(id)
    mark.queue_free()
    var command:=world.invoke_lua("local npc=level.object_by_id(%d) if npc and npc:alive() then npc:kill(npc) return 'sent' end"%id)
    if command.get("text","")!="sent":return false
    for tick in 60:
        await tree.physics_frame
        data=world.read_entity(id)
        if data and not data.alive() and data.has_native_rig():break
    if not data or data.alive() or not data.has_native_rig() or data.has_shell():return false
    if not world.configure_motion(1,limit,radius,layer,mask):return false
    var initial:=world.inspect_motion(id,true)
    if not initial.get("native_ragdoll",false) or initial.bones.size()<3:return false
    var holder:=world.adopt_rig(id,0,0)
    if not holder or not holder.get_meta("native_ragdoll",false):return false
    var root:=world.rig_bone(id)
    if not root:return false
    root.sleeping=false
    root.linear_velocity=Vector3(.75,.4,.1)
    for tick in 9:await tree.physics_frame
    if not is_instance_valid(root):return false
    root.linear_velocity=Vector3(.27,-.54,.73)
    root.angular_velocity=Vector3(-.3,1.03,.83)
    if not world.release_motion(id):return false
    var saved:=world.inspect_motion(id,true)
    if saved.is_empty() or saved.position.distance_to(initial.position)<.001:return false
    var hash_key:=rig_fingerprint(saved)
    print("RIG SAVE ",id," bones ",saved.bones.size()," digest ",hash_key," velocity ",saved.bone_linear_velocities[0])
    if hash_key.is_empty() or saved.bone_linear_velocities[0].distance_to(Vector3(.27,-.54,.73))>.0001:return false
    return progress.add_to_counter("corpse",id) and progress.set_flag("ragdoll_%016x_"%key+hash_key,true)

static func check_dead_save(world:GammaR4World,progress:GammaProgress) -> bool:
    var id:=progress.counter("corpse")
    var data:=world.read_entity(id)
    var key:=world.persistent_id(id)
    print("RIG LOAD ",id," key ",key," entity ",data!=null," native ",data!=null and data.has_native_rig()," shell ",data!=null and data.has_shell())
    if not data or data.alive() or not data.has_native_rig() or data.has_shell() or world.get_motion(id):return false
    var link:=GammaR4Object.new()
    world.add_child(link)
    if not link.follow_identity(key):return false
    for tick in 30:
        if link.online:break
        await world.get_tree().physics_frame
    var saved:=link.inspect_rig()
    if not saved.get("native_ragdoll",false):return false
    var hash_key:=rig_fingerprint(saved)
    print("RIG RESTORED ",saved.bones.size()," digest ",hash_key)
    if saved.active or hash_key.is_empty() or not progress.flag("fall_%016x_"%key+hash_key):return false
    if progress.flag("ragdoll_%016x_"%key+hash_key) or progress.counter("capture_tick")<=0:return false
    if not link.adopt_rig(0,0):return false
    for i in saved.bones.size():
        var part:=link.rig_bone(saved.bones[i])
        if not part or not part.global_transform.is_equal_approx(saved.bone_poses[i]):return false
        if not part.linear_velocity.is_equal_approx(saved.bone_linear_velocities[i]) or not part.angular_velocity.is_equal_approx(saved.bone_angular_velocities[i]):return false
        if part.sleeping!=saved.sleeping_bones.has(saved.bones[i]):return false
    var initial_height:float=saved.position.y
    var worst:=0.0
    for tick in 6:
        await world.get_tree().physics_frame
        for j in saved.joints.size():
            var pair:=link.joint_state(j)
            if pair.is_empty():return false
            worst=maxf(worst,pair.anchor_a.distance_to(pair.anchor_b))
    print("RIG REACTIVATED ",id," joints ",saved.joints.size()," max separation ",worst)
    var released:=link.release_motion()
    link.queue_free()
    var fallen:float=initial_height-world.inspect_motion(id,true).position.y
    print("RESTORED DROP ",fallen)
    return released and worst<.08 and fallen>.02

# The digest is computed on the receipt tick while the rig is still owned
# by Jolt. Neither a pre-request pose nor the later world_saved pose may match.
static func arm_fall(world:GammaR4World,saves:GammaR4Save) -> bool:
    var progress:=saves.progress
    var id:=progress.counter("corpse")
    var key:=world.persistent_id(id)
    var initial:=world.inspect_motion(id,true)
    if not initial.get("native_ragdoll",false) or initial.active:return false
    var holder:=world.adopt_rig(id,world.motion_layer,world.static_layer)
    if not holder:return false
    for bone_id in initial.bones:
        var part:=world.rig_bone(id,bone_id)
        if not part:return false
        part.global_position+=Vector3.UP*3.0
        part.sleeping=false
        part.linear_velocity=Vector3(.27,-1.5,.73)
        part.angular_velocity=Vector3.ZERO
    var requested:=Engine.get_physics_frames()
    var record:=func(slot:int,tick:int,frame:int):
        var current:=world.inspect_motion(id,true)
        if not current.get("active",false) or world.get_motion(id)!=holder:return
        if world.adopt_rig(id,0,0):return
        var digest:=rig_fingerprint(current)
        var drop:float=current.position.y-initial.position.y
        print("ACTIVE CAPTURE slot ",slot," tick ",requested," -> ",tick," frame ",frame," above ",drop," velocity ",current.bone_linear_velocities[0]," digest ",digest)
        if digest.is_empty() or tick<=requested or drop<.25 or current.bone_linear_velocities[0].y>-.5:return
        progress.set_flag("fall_%016x_"%key+digest,true)
        progress.add_to_counter("capture_tick",tick)
        progress.add_to_counter("capture_frame",frame)
    saves.checkpoint_capturing.connect(record,Object.CONNECT_ONE_SHOT)
    return true

static func check_fall_checkpoint(world:GammaR4World,saves:GammaR4Save,slot:int) -> bool:
    var manifest:=saves.progress._read_slot(slot)
    var id:=saves.progress.counter("corpse")
    var state:=world.inspect_motion(id,true)
    if not state.get("active",false) or not manifest.has("world_tick"):return false
    if manifest.world_tick!=saves.progress.counter("capture_tick") or manifest.world_frame!=saves.progress.counter("capture_frame"):return false
    var later:="fall_%016x_"%world.persistent_id(id)+rig_fingerprint(state)
    print("ACTIVE SAVE COMPLETE ",manifest.world_tick," -> ",Engine.get_physics_frames()," later matches ",saves.progress.flag(later))
    return not saves.progress.flag(later)

# Real streamed PackedScene shared by two region IDs. The lab workspace owns
# user:// and removes its content after the process exits.
static func wait_region_pair(nearby:GammaRegion3D,away:GammaRegion3D) -> bool:
    for n in 90:
        await nearby.get_tree().physics_frame
        if nearby.get_content() and not away.get_content():return true
    return false

static func prepare_regions(world:GammaR4World) -> Dictionary:
    var shared:=world._world_root
    if not is_instance_valid(shared):return {}
    var prefab:=PackedScene.new()
    var body:=RigidBody3D.new()
    body.name="RegionBody"
    body.collision_layer=0
    body.collision_mask=0
    body.gravity_scale=0
    body.sleeping=true
    body.add_to_group("gamma_persistent",true)
    var shape:=CollisionShape3D.new()
    shape.shape=SphereShape3D.new()
    body.add_child(shape)
    shape.owner=body
    for index in 6200:
        var point:=Node3D.new()
        point.name="Point%d"%index
        point.position=Vector3(index%90,0,index/90.0)
        point.add_to_group("gamma_persistent",true)
        body.add_child(point)
        point.owner=body
    var err:=prefab.pack(body)
    body.free()
    var path:="user://gre_region_body.tscn"
    if err!=OK or ResourceSaver.save(prefab,path)!=OK:return {}
    var focus:=Node3D.new()
    var start:=shared.get_observer().global_position
    var old:=shared.observer_path
    var ahead:=shared.lookahead
    shared.add_child(focus)
    shared.lookahead=0.0
    shared.observer_path=shared.get_path_to(focus)
    focus.global_position=start
    if not check_stream_groups(shared):return {}
    if not await check_region_limits(shared,focus):return {}
    if not await check_resident_unload(world):return {}
    var a:=GammaRegion3D.new()
    var b:=GammaRegion3D.new()
    a.region_id=&"west"
    b.region_id=&"east"
    for area in [a,b]:
        area.scene_path=path
        area.radius=0
        area.retention=0
        area.bounds=AABB(-Vector3.ONE*.5,Vector3.ONE)
        shared.add_child(area)
    a.global_position=start
    b.global_position=start+Vector3.RIGHT*2
    if not await wait_region_pair(a,b):return {}
    var one:=a.get_content() as RigidBody3D
    one.position=Vector3(.13,.15,-.22)
    one.get_node("Point6199").position=Vector3(4,5,6)
    one.force_update_transform()
    one.sleeping=true
    focus.global_position=b.global_position
    if not await wait_region_pair(b,a):return {}
    var two:=b.get_content() as RigidBody3D
    two.position=Vector3(-.4,.1,.2)
    two.get_node("Point6199").position=Vector3(7,8,9)
    two.force_update_transform()
    two.sleeping=true
    for tick in 3:await world.get_tree().physics_frame
    if not two.sleeping:return {}
    var damaged:=shared.snapshot_regions()
    damaged.entries[&"east"].objects[NodePath(".")].transform=Transform3D.IDENTITY
    damaged.entries[&"west"].path="user://missing.tscn"
    if shared.restore_regions(damaged) or two.position.is_zero_approx():return {}
    print("REGIONS CAPTURE ",a.get_content()==null," and ",two.position)
    return {"shared":shared,"a":a,"b":b,"focus":focus,"old":old,"ahead":ahead}

static func verify_regions(state:Dictionary) -> bool:
    var a:GammaRegion3D=state.a
    var b:GammaRegion3D=state.b
    var two:=b.get_content() as RigidBody3D
    print("REGION EAST ",two.position if two else null," sleep ",two.sleeping if two else null)
    if a.get_content() or not two or not two.sleeping or not two.position.is_equal_approx(Vector3(-.4,.1,.2)):return false
    if two.get_node("Point6199").position!=Vector3(1,2,3):return false
    var pos:=two.position
    if not a.has_deferred_page() or a.is_page_loading():return false
    var failed:=[]
    a.load_failed.connect(func(path):failed.append(path))
    var page:=FileAccess.open(state.west_path,FileAccess.READ_WRITE)
    if not page:return false
    page.seek_end(-1)
    var last:=page.get_8()
    page.seek_end(-1)
    page.store_8(last^1)
    page.close()
    state.focus.global_position=a.global_position
    for tick in 120:
        if failed or a.get_content():break
        await a.get_tree().physics_frame
    page=FileAccess.open(state.west_path,FileAccess.READ_WRITE)
    if not page:return false
    page.seek_end(-1)
    page.store_8(last)
    page.close()
    if failed!=[a.scene_path] or a.get_content() or not a.has_deferred_page():return false
    print("DEFERRED REGION REJECTED ",failed)
    a.retry()
    if not await wait_region_pair(a,b):return false
    var one:=a.get_content() as RigidBody3D
    for tick in 3:await a.get_tree().physics_frame
    print("REGION WEST ",one.position if one else null," sleep ",one.sleeping if one else null)
    if not one or not one.sleeping or not one.position.is_equal_approx(Vector3(.13,.15,-.22)):return false
    if one.get_node("Point6199").position!=Vector3(4,5,6) or a.has_deferred_page() or a.is_page_loading():return false
    print("REGIONS RESTORED resident ",pos," unloaded ",one.position," sleeping ",one.sleeping)
    if not await stress_region_turns(state):return false
    if not await check_aborted_turn(state):return false
    state.shared.observer_path=state.old
    state.shared.lookahead=state.ahead
    state.focus.queue_free()
    a.queue_free()
    b.queue_free()
    return true

static func check_stream_groups(shared:GammaWorld3D) -> bool:
    var tree:=shared.get_tree()
    var group:=&"gre_region_order"
    var parent:=Node.new()
    var first:=Node.new()
    var second:=Node.new()
    parent.add_child(first)
    parent.add_child(second)
    first.add_to_group(group,true)
    second.add_to_group(group,true)
    shared.add_child(parent)
    var last:=Node.new()
    shared.add_child(last)
    last.add_to_group(group)
    first.add_to_group(group)
    var original:=tree.get_nodes_in_group(group)
    var ok:=original==[first,second,last]
    first.remove_from_group(group)
    ok=ok and tree.get_nodes_in_group(group)==[second,last]
    first.add_to_group(group)
    parent.move_child(second,0)
    ok=ok and tree.get_nodes_in_group(group)==[second,first,last]
    shared.remove_child(parent)
    ok=ok and tree.get_nodes_in_group(group)==[last]
    shared.add_child(parent)
    ok=ok and tree.get_nodes_in_group(group)==[last,second,first] and original==[first,second,last]
    parent.free()
    last.free()
    return ok and not tree.has_group(group)

static func check_region_limits(shared:GammaWorld3D,focus:Node3D) -> bool:
    var path:="user://gre_limits.tscn"
    var prefab:=PackedScene.new()
    var node:=Node3D.new()
    var err:=prefab.pack(node)
    node.free()
    if err!=OK or ResourceSaver.save(prefab,path)!=OK:return false
    var start:=focus.global_position
    var limits:=[shared.activation_budget,shared.retirement_budget,shared.streaming_limit]
    shared.activation_budget=1
    shared.retirement_budget=1
    shared.streaming_limit=1
    var opened:=[]
    var closed:=[]
    var opened_at:=[]
    var closed_at:=[]
    var areas:Array[GammaRegion3D]=[]
    for offset in [5,2,0]:
        var area:=GammaRegion3D.new()
        area.region_id=StringName("strip%d"%offset)
        area.scene_path=path
        area.bounds=AABB(-Vector3.ONE*.5,Vector3.ONE)
        area.radius=8
        area.retention=0
        shared.add_child(area)
        area.global_position=start+Vector3.RIGHT*offset
        areas.append(area)
        area.loaded.connect(func(_root):
            opened.append(offset)
            opened_at.append(Engine.get_physics_frames()))
        area.unloaded.connect(func():
            closed.append(offset)
            closed_at.append(Engine.get_physics_frames()))
    for tick in 90:
        await shared.get_tree().physics_frame
        if opened.size()==3:break
    if opened!=[0,2,5] or opened_at[0]>=opened_at[1] or opened_at[1]>=opened_at[2]:return false
    focus.global_position=start+Vector3.RIGHT*20
    for tick in 5:
        await shared.get_tree().physics_frame
        if closed.size()==3:break
    if closed!=[0,2,5] or closed_at[0]>=closed_at[1] or closed_at[1]>=closed_at[2]:return false
    # Allow three retirements by count. A one-microsecond time slice
    # must split them while still allowing the first commit to progress.
    var previous_budget:=shared.streaming_budget_ms
    shared.set_streaming_budget_ms(.001)
    shared.retirement_budget=3
    shared.activation_budget=3
    shared.streaming_limit=3
    var before:=shared.get_streaming_stats()
    opened_at.clear()
    closed_at.clear()
    focus.global_position=start
    for tick in 90:
        await shared.get_tree().physics_frame
        if opened_at.size()==3:break
    if opened_at.size()!=3:return false
    focus.global_position=start+Vector3.RIGHT*20
    for tick in 12:
        await shared.get_tree().physics_frame
        if closed_at.size()==3:break
    var after:=shared.get_streaming_stats()
    print("REGION BUDGET ",opened_at," ",closed_at," stats ",after)
    if closed_at.size()!=3 or closed_at[0]>=closed_at[1] or closed_at[1]>=closed_at[2]:return false
    if after.installs-before.installs!=3 or after.retirements-before.retirements!=3 or after.deferrals-before.deferrals<2:return false
    shared.streaming_budget_ms=previous_budget
    shared.retirement_budget=1
    shared.activation_budget=1
    shared.streaming_limit=1
    # Both forecast endpoints miss this narrow region.
    for area in areas:area.radius=0
    focus.global_position=start+Vector3.LEFT*4
    shared.lookahead=1.0
    await shared.get_tree().physics_frame
    for tick in 16:
        focus.global_position+=Vector3.RIGHT*.15
        await shared.get_tree().physics_frame
        if areas[2].get_content():break
    if not areas[2].get_content() or focus.global_position.distance_to(start)<1.0:return false
    print("REGION SCHEDULE ",opened_at," retire ",closed_at," predicted ",focus.global_position.distance_to(start))
    shared.activation_budget=limits[0]
    shared.retirement_budget=limits[1]
    shared.streaming_limit=limits[2]
    shared.lookahead=0
    focus.global_position=start
    for area in areas:area.queue_free()
    await shared.get_tree().physics_frame
    return true

static func check_aborted_turn(state:Dictionary) -> bool:
    var shared:GammaWorld3D=state.shared
    var tree:=shared.get_tree()
    var a:GammaRegion3D=state.a
    var b:GammaRegion3D=state.b
    var old_budget:=shared.streaming_budget_ms
    var captured:=[]
    a.unloaded.connect(func():
        if a.is_page_encoding():captured.append(a.snapshot_region()),CONNECT_ONE_SHOT)
    shared.streaming_budget_ms=.001
    state.focus.global_position=b.global_position
    for tick in 90:
        await tree.physics_frame
        if b.is_preparing():break
    if not b.is_preparing() or b.get_content() or shared.get_entity(b.region_id):return false
    if captured.size()!=1 or captured[0].objects[NodePath("Point6199")].transform.origin!=Vector3(4,5,6):return false
    var saved:=b.snapshot_region()
    var point:=NodePath("Point6199")
    if saved.objects[point].transform.origin!=Vector3(1,2,3):return false
    state.focus.global_position=a.global_position
    if not await wait_region_pair(a,b) or b.is_stream_pending():return false
    if a.get_content().get_node(point).position!=Vector3(4,5,6):return false
    state.focus.global_position=b.global_position
    for tick in 90:
        await tree.physics_frame
        if b.is_preparing():break
    if not b.is_preparing():return false
    saved.objects[point].transform=Transform3D(Basis.IDENTITY,Vector3(9,8,7))
    if not b.restore_region(saved) or b.is_preparing():return false
    shared.streaming_budget_ms=old_budget
    if not await wait_region_pair(b,a):return false
    print("REGION CANCEL snapshot during encode, reversal and staged restore ",b.get_content().get_node(point).position)
    return b.get_content().get_node(point).position==Vector3(9,8,7)

static func stress_region_turns(state:Dictionary) -> bool:
    var shared:GammaWorld3D=state.shared
    var tree:=shared.get_tree()
    var count:=tree.get_node_count_in_group(&"gamma_persistent")
    var begin:=Time.get_ticks_usec()
    var before:=shared.get_streaming_stats()
    var reads:=0
    var writes:=0
    var costs:Dictionary={}
    var samples:=PackedInt64Array()
    for turn in 16:
        var near_area:GammaRegion3D=state.b if turn%2==0 else state.a
        var far_area:GammaRegion3D=state.a if turn%2==0 else state.b
        var outgoing:=far_area.get_content().get_instance_id()
        state.focus.global_position=near_area.global_position
        var reading:=false
        var encoding:=false
        for frame in 90:
            await tree.physics_frame
            samples.append(shared.get_streaming_stats().last_us)
            reading=reading or near_area.is_page_loading()
            encoding=encoding or far_area.is_page_encoding()
            if near_area.get_content() and not far_area.get_content():break
        if reading:reads+=1
        if encoding:writes+=1
        var phases:=near_area.get_streaming_costs()
        var retired:=far_area.get_streaming_costs()
        for phase in ["capture_us","detach_us","worker_encode_us"]:
            phases[phase]=retired[phase]
        for phase in phases:
            costs[phase]=int(costs.get(phase,0))+int(phases[phase])
        if not near_area.get_content() or far_area.get_content():return false
        await tree.physics_frame
        var body:=near_area.get_content() as RigidBody3D
        if not body or not body.sleeping or is_instance_id_valid(outgoing):return false
        if tree.get_node_count_in_group(&"gamma_persistent")!=count or count<6201:return false
        if shared.get_entity(far_area.region_id) or shared.get_entity(near_area.region_id)!=body:return false
        var tail:=body.get_node("Point6199") as Node3D
        if shared.identify(tail)!=near_area.region_id:return false
        if tail.position!=(Vector3(1,2,3) if turn%2==0 else Vector3(4,5,6)):return false
        if not body.position.is_equal_approx(Vector3(-.4,.1,.2) if turn%2==0 else Vector3(.13,.15,-.22)):return false
    var stats:=shared.get_streaming_stats()
    samples.sort()
    for phase in costs:costs[phase]=roundi(float(costs[phase])/16.0)
    print("REGION COSTS mean ",costs)
    print("REGION TURNS 16 persistent ",count," wall ms ",(Time.get_ticks_usec()-begin)/1000," worker reads ",reads," writes ",writes,
        " scheduler us p95 ",samples[ceili(samples.size()*.95)-1]," max ",samples[-1]," over budget ",stats.overruns-before.overruns)
    return reads==16 and writes==16 and stats.installs-before.installs==16 and stats.retirements-before.retirements==16

static func check_resident_unload(world:GammaR4World) -> bool:
    var shared:=world._world_root
    var stream:GammaALife3D
    for child in world.get_children():
        if child is GammaALife3D:
            stream=child
            break
    var created:=not is_instance_valid(stream)
    if created:
        stream=GammaALife3D.new()
        stream.radius=1024
        stream.scan_budget=256
        stream.activation_budget=2
        world.add_child(stream)
    var old_cap:=stream.max_active
    stream.max_active=64
    for i in 60:
        if not stream.resident_ids().is_empty():break
        await world.get_tree().physics_frame
    if stream.resident_ids().is_empty():return false
    var id:=stream.resident_ids()[0]
    var key:=world.persistent_id(id)
    var resident:=stream.get_resident(id)
    var before:=resident.get_instance_id()
    var label:=shared.identify(resident)
    var gate:=GammaRegion3D.new()
    gate.region_id=&"resident_area"
    gate.scene_path="user://gre_limits.tscn"
    gate.bounds=AABB(-Vector3.ONE*5,Vector3.ONE*10)
    gate.radius=4096
    gate.position=shared.to_local(resident.global_position)
    gate.process_mode=Node.PROCESS_MODE_DISABLED
    shared.add_child(gate)
    for i in 6:await world.get_tree().physics_frame
    if stream.get_persistent_resident(key) or shared.get_entity(label) or is_instance_id_valid(before):return false
    if not key or world.persistent_id(id)!=key:return false
    gate.process_mode=Node.PROCESS_MODE_INHERIT
    stream.rescan()
    for i in 160:
        await world.get_tree().physics_frame
        if stream.get_persistent_resident(key):break
    resident=stream.get_persistent_resident(key)
    if not gate.get_content() or not resident or shared.get_entity(label)!=resident or stream.get_resident(id)!=resident:return false
    print("REGION ALIFE RETURN ",id," key ",key," node ",before," -> ",resident.get_instance_id())
    stream.max_active=old_cap
    if created:stream.queue_free()
    gate.queue_free()
    await world.get_tree().physics_frame
    return true
