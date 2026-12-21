extends Node

var game:=GammaR4World.new()
var scene:=GammaWorld3D.new()
var observer:=Node3D.new()
var player:=GammaR4Object.new()
var changes:=[]

func _ready():
    run.call_deferred()

func run():
    game.filesystem=OS.get_cmdline_user_args()[0]
    game.take_input=false
    game.motion_policy=1
    game.scene_body_limit=0
    scene.position=Vector3(50,5,-20)
    observer.name="Observer"
    observer.position=Vector3(256.24,20.01,-550.824)
    scene.add_child(observer)
    scene.observer_path=NodePath("Observer")
    player.name="Player"
    player.object_id=0
    game.add_child(player)
    game.water_state_changed.connect(func(id):changes.append(id))
    scene.add_child(game)
    add_child(scene)
    var ok:=await exercise()
    print("WATER ",ok," standalone ",not OS.has_feature("editor"))
    game.shutdown()
    scene.queue_free()
    await get_tree().process_frame
    get_tree().quit(0 if ok else 3)

func exercise() -> bool:
    var until:=Time.get_ticks_msec()+65000
    while Time.get_ticks_msec()<until and not game.get_motion(0):await get_tree().physics_frame
    if not game.get_motion(0):return false
    if not game.configure_motion(0,1,6.0,4,7):return false
    var actor:=game.adopt_character(0)
    if not actor or game.water_material()!=-1:return false
    for tick in 12:await get_tree().physics_frame
    if not await moving_support(actor):return false
    if not await hazards(actor):return false
    if not await npc_hazard("sim_default_stalker_1"):return false
    if not await npc_hazard("dog_normal"):return false
    var start:=game.to_global(Vector3(-141,-7.22,-398))
    var sample:=game.water_column(start)
    print("COLUMN ",sample)
    if not sample.has("bed") or sample.surface.y-sample.bed.y<.12:return false
    var target:Vector3=sample.surface+Vector3.UP*.55
    observer.global_position=target
    for i in 240:
        await get_tree().physics_frame
        if game.get_static_collision().gamma_collision_ready(target):break
    if not game.get_static_collision().gamma_collision_ready(target):return false
    var local:=game.to_local(target)
    var result:=game.invoke_lua("db.actor:set_actor_position(vector():set(%f,%f,%f)) return true"%[local.x,local.y,-local.z])
    await get_tree().physics_frame
    print("ENTRY ",actor.global_position," target ",target," ",result)
    if actor.global_position.distance_to(target)>.1:return false
    for i in 55:
        await get_tree().physics_frame
        if i%30==0:print("DEPTH ",player.immersion_depth()," pos ",actor.global_position," ground ",actor.is_on_floor()," events ",changes)
    if player.water_state()!=1 or changes!=[1] or not actor.is_on_floor():return false
    if player.water_material()!=sample.material or player.immersion_depth()<.12:return false
    if not await buoyancy(sample):return false
    # Flood the existing bank with an authored Jolt volume. The box must
    # never act as a floor, and releasing it must expose the level water.
    var area:=GammaWater3D.new()
    var bounds:=CollisionShape3D.new()
    var box:=BoxShape3D.new()
    box.size=Vector3(8,4,8)
    bounds.shape=box
    area.add_child(bounds)
    area.material_index=23
    scene.add_child(area)
    area.global_position=sample.surface-Vector3.UP*.4-Vector3.RIGHT*4.8
    area.rotation.y=.2
    for i in 58:
        if not player.drive_character(Vector3.LEFT*2.6):return false
        await get_tree().physics_frame
    for i in 100:await get_tree().physics_frame
    if actor.global_position.x>target.x-1.0:return false
    var col:=game.water_column(actor.global_position)
    var error:=actor.global_position.distance_to(game.alife_record(0).position)
    print("FLOAT ",actor.global_position," depth ",player.immersion_depth()," ",col," A-Life error ",error," events ",changes)
    if not col.has("base") or player.water_material()!=23 or error>.02:return false
    if player.water_state()!=2 or actor.is_on_floor() or changes!=[1,2]:return false
    if absf(player.immersion_depth()-1.37)>.04 or absf(actor.velocity.y)>.05:return false
    if game.invoke_lua("return gre_swimming() and 'yes' or 'no'").get("text")!="yes":return false
    var before:=actor.global_position
    var key:=InputEventKey.new()
    key.physical_keycode=KEY_W
    key.pressed=true
    game.take_input=true
    game._focused=true
    game.capture_mouse=false
    game._input(key)
    for i in 30:await get_tree().physics_frame
    game.set_player_input(false,false)
    var travel:=actor.global_position.distance_to(before)
    print("XR SWIM ",travel," velocity ",actor.velocity)
    if travel<.15 or travel>1.2:return false
    var expected:=player.immersion_depth()
    var graph:=Node.new()
    graph.set_script(load("res://swim-test.torch"))
    game.add_child(graph)
    graph.queue_free()
    print("SWIM GRAPH ",expected," -> ",game.swim_speed)
    if absf(game.swim_speed-expected)>.001 or game.set_swim_speed(NAN):return false
    game.swim_speed=NAN
    for i in 45:
        if not player.drive_character(Vector3.RIGHT*4.0):return false
        await get_tree().physics_frame
    print("LIMIT ",actor.velocity)
    if absf(actor.velocity.x-expected)>.02 or player.water_state()!=2:return false
    for i in 150:
        if not player.drive_character(Vector3.RIGHT*2.0):return false
        await get_tree().physics_frame
        if player.water_state()==1 and actor.is_on_floor():break
    area.queue_free()
    for i in 6:await get_tree().physics_frame
    print("RETURN ",actor.global_position," events ",changes," floor ",actor.is_on_floor())
    if not actor.is_on_floor() or player.water_state()!=1 or player.water_material()!=sample.material:return false
    if changes.count(2)!=1 or changes.count(1)!=2:return false
    if game.invoke_lua("return gre_swimming() and 'yes' or 'no'").get("text")!="no":return false
    var faces:={}
    var mesh:=game.get_static_collision()
    for i in 205:
        if not player.drive_character(Vector3.RIGHT*3.0):return false
        await get_tree().physics_frame
        if actor.is_on_floor():
            var at:=actor.global_position
            var ray:=PhysicsRayQueryParameters3D.create(at+Vector3.UP*.15,at-Vector3.UP*.2,game.static_layer,[actor.get_rid()])
            var hit:=actor.get_world_3d().direct_space_state.intersect_ray(ray)
            if hit.get("collider")==mesh and hit.face_index>=0:
                var material:=mesh.face_material(hit.face_index)
                if material<0 or game.floor_material(0)!=material:return false
                faces[hit.face_index]=material
        if player.water_state()==0 and actor.is_on_floor():break
    print("SHORE CONTACTS ",faces)
    if faces.size()<2:return false
    print("SHORE ",actor.global_position," floor ",actor.is_on_floor()," events ",changes)
    return player.water_state()==0 and actor.is_on_floor() and player.water_material()==-1 and changes.back()==0

func buoyancy(sample:Dictionary) -> bool:
    var id:=-1
    var part:Dictionary
    var volume:=0.0
    var density:=0.0
    for key in game.objects:
        var info:=game.inspect_body(key)
        if not info.get("native_prop",false):continue
        if info.shapes.size()!=1:continue
        part=info.shapes[0]
        if part.shape!="cylinder" or part.size.y<.12 or part.size.length()>2:continue
        volume=PI*.25*part.size.x*part.size.y*part.size.z
        density=info.mass/volume
        if density<3 or density>1000:continue
        id=key
        break
    if id<0:
        print("NO WATER PROP ",game.objects.size())
        return false
    var body:=game.adopt_body(id,128,0)
    if not body or game.configure_buoyancy(NAN,.7,.25) or not game.configure_buoyancy(1,.7,.25):return false
    body.global_transform=Transform3D(Basis.IDENTITY,sample.surface)*part.transform.affine_inverse()
    body.linear_velocity=Vector3.ZERO
    body.angular_velocity=Vector3.ZERO
    body.sleeping=false
    for i in 5:await get_tree().physics_frame
    var wet:=game.body_immersion(id)
    print("PROP ",id," volume ",volume," density ",density," wet ",wet," v ",body.linear_velocity)
    if wet.get("material",-1)!=sample.material or body.linear_velocity.y>=0:return false
    if wet.fraction<.45 or wet.fraction>.95 or absf(wet.volume_m3/volume-wet.fraction)>.01:return false
    var graph:=Node.new()
    graph.set_script(load("res://buoyancy-test.torch"))
    game.add_child(graph)
    graph.queue_free()
    if game.fluid_density!=3000 or not is_equal_approx(game.fluid_linear_drag,.7) or game.fluid_angular_drag!=.25:return false
    body.linear_velocity=Vector3.ZERO
    body.sleeping=true
    for i in 6:await get_tree().physics_frame
    print("FLOAT PROP ",game.body_immersion(id)," v ",body.linear_velocity)
    if body.sleeping or body.linear_velocity.y<=0:return false
    var pool:=GammaWater3D.new()
    var bounds:=CollisionShape3D.new()
    var box:=BoxShape3D.new()
    box.size=Vector3(6,5,6)
    bounds.shape=box
    pool.add_child(bounds)
    pool.material_index=17
    scene.add_child(pool)
    pool.global_position=sample.surface+Vector3(-5,4,0)
    body.global_transform=Transform3D(Basis.IDENTITY,pool.global_position)*part.transform.affine_inverse()
    body.linear_velocity=Vector3.ZERO
    body.angular_velocity=Vector3.ZERO
    for i in 10:await get_tree().physics_frame
    wet=game.body_immersion(id)
    print("POOL ",wet," v ",body.linear_velocity)
    if wet.get("material",-1)!=17 or wet.fraction<.99 or body.linear_velocity.y<=0:return false
    pool.enabled=false
    body.sleeping=true
    for i in 5:await get_tree().physics_frame
    pool.queue_free()
    if not game.body_immersion(id).is_empty() or body.sleeping or body.linear_velocity.y>=0:return false
    if not game.release_body(id) or not game.body_immersion(id).is_empty():return false
    return game.configure_buoyancy(1000,.7,.25)

func hazard_at(point:Vector3) -> GammaHazard3D:
    var area:=GammaHazard3D.new()
    var shape:=CollisionShape3D.new()
    var box:=BoxShape3D.new()
    box.size=Vector3(3,4,3)
    shape.shape=box
    area.add_child(shape)
    area.position=game.to_local(point)
    game.add_child(area)
    return area

func radiation() -> float:
    return float(game.invoke_lua("return tostring(db.actor.radiation)").get("text","-1"))

func hazards(actor:CharacterBody3D) -> bool:
    var floor_hit:=game.invoke_lua("for i=0,16383 do local d=gre_material_radiation(i) if not d then break end if d>0 then return tostring(i) end end return '-1'")
    var index:=int(floor_hit.get("text","-1"))
    print("HAZARD MATERIAL ",floor_hit)
    if index<0:return false
    var initial:=radiation()
    var shape:=CollisionShape3D.new()
    var box:=BoxShape3D.new()
    box.size=Vector3(4,.2,4)
    shape.shape=box
    var floor_body:=StaticBody3D.new()
    floor_body.collision_layer=32
    floor_body.collision_mask=0
    floor_body.add_child(shape)
    var capsule:=actor.get_child(0) as CollisionShape3D
    var height:float=(capsule.shape as CapsuleShape3D).height
    var original:=actor.global_position
    var old_mask:=actor.collision_mask
    scene.add_child(floor_body)
    floor_body.global_position=original+Vector3.UP*(capsule.position.y-height*.5-.1)
    actor.collision_mask=32
    if not game.set_step_material(index,floor_body):return false
    for tick in 12:await get_tree().physics_frame
    var dose:=float(game.invoke_lua("return gre_material_radiation(%d)"%index).text)
    print("CONTACT ",game.floor_material(0)," dose ",dose," exposure ",game.player_exposure())
    if initial<0 or radiation()<=initial:return false
    if game.floor_material(0)!=index or not is_equal_approx(player.player_exposure().x,dose):return false
    if not game.set_step_material(-1,floor_body):return false
    for tick in 3:await get_tree().physics_frame
    if game.player_exposure().x!=0:return false
    var wall:=StaticBody3D.new()
    var wall_shape:=CollisionShape3D.new()
    var wall_box:=BoxShape3D.new()
    wall_box.size=Vector3(.12,5,3)
    wall_shape.shape=wall_box
    wall.add_child(wall_shape)
    wall.collision_layer=32
    wall.collision_mask=0
    scene.add_child(wall)
    wall.global_position=actor.global_position+Vector3.RIGHT*.85
    if not game.set_step_material(index,wall):return false
    for tick in 32:
        if not player.drive_character(Vector3.RIGHT*3):return false
        await get_tree().physics_frame
    print("HAZARD WALL ",game.floor_material(0)," ",player.character_exposure()," ",actor.is_on_wall())
    if game.floor_material(0)!=-1 or not is_equal_approx(game.player_exposure().x,dose):return false
    var rest:=actor.global_position
    var sustained:=0
    for tick in 10:
        if not player.drive_character(Vector3.ZERO):return false
        await get_tree().physics_frame
        if is_equal_approx(game.player_exposure().x,dose):sustained+=1
    print("HAZARD STILL ",sustained," movement ",rest.distance_to(actor.global_position))
    if sustained!=10 or rest.distance_to(actor.global_position)>.001:return false
    wall.global_position+=Vector3.RIGHT*.1
    for tick in 3:await get_tree().physics_frame
    print("HAZARD SEPARATION ",player.character_exposure())
    if not game.player_exposure().is_zero_approx():return false
    for tick in 9:
        if not player.drive_character(Vector3.RIGHT*2):return false
        await get_tree().physics_frame
    if not is_equal_approx(game.player_exposure().x,dose):return false
    for tick in 12:
        if not player.drive_character(Vector3.LEFT*2):return false
        await get_tree().physics_frame
    if not game.player_exposure().is_zero_approx():return false
    wall.rotate_z(PI*.5)
    wall.global_position=actor.global_position+Vector3.UP*(capsule.position.y+height*.5+.3)
    var ceiling:=false
    if not player.drive_character(Vector3.ZERO,true,4.0):return false
    for tick in 50:
        await get_tree().physics_frame
        if actor.is_on_ceiling() and game.floor_material(0)==-1 and is_equal_approx(game.player_exposure().x,dose):ceiling=true
        if ceiling and actor.is_on_floor():break
    print("HAZARD CEILING ",ceiling," floor ",actor.is_on_floor()," rates ",player.character_exposure())
    if not ceiling or not actor.is_on_floor() or not game.player_exposure().is_zero_approx():return false
    wall.queue_free()
    actor.collision_mask=old_mask
    floor_body.queue_free()
    for tick in 6:await get_tree().physics_frame
    var origin:=actor.global_position
    var area:=hazard_at(origin)
    area.name="Hazard"
    var second:=hazard_at(origin)
    second.enabled=false
    if not second.set_exposure(Vector4(.02,.01,.015,.025)):return false
    if second.set_exposure(Vector4(.4,.4,INF,.5)) or not is_equal_approx(second.burn,.015):return false
    for tick in 4:await get_tree().physics_frame
    var before:=radiation()
    var graph:=Node.new()
    graph.set_script(load("res://hazard-test.torch"))
    game.add_child(graph)
    graph.queue_free()
    for tick in 28:await get_tree().physics_frame
    var after:=radiation()
    print("HAZARD GRAPH ",player.player_exposure()," radiation ",before," -> ",after)
    if before<0 or after<=before or not is_equal_approx(game.player_exposure().x,.18):return false
    second.enabled=true
    if not game.player_exposure().is_equal_approx(Vector4(.2,.01,.015,.025)):return false
    area.queue_free()
    for tick in 3:await get_tree().physics_frame
    if not game.player_exposure().is_equal_approx(second.exposure()):return false
    # Check the native ActorCondition path, including the two different
    # burn hit types. Both change health while telepathy changes psy_health.
    for channel in [1,2,3]:
        var property:String="psy_health" if channel==1 else "health"
        var query:="return tostring(db.actor."+property+")"
        var prev:=float(game.invoke_lua(query).get("text","-1"))
        var rates:=Vector4.ZERO
        rates[channel]=.22
        if not second.set_exposure(rates):return false
        for tick in 20:await get_tree().physics_frame
        var actual:=float(game.invoke_lua(query).get("text","-1"))
        print("HAZARD CHANNEL ",channel," ",property," ",prev," -> ",actual)
        if actual<=0 or actual>=prev-.0001:return false
    second.global_position+=Vector3.RIGHT*10
    for tick in 5:await get_tree().physics_frame
    if not game.player_exposure().is_zero_approx():return false
    second.queue_free()
    var released:=radiation()
    for tick in 18:await get_tree().physics_frame
    print("HAZARD EXIT ",player.player_exposure()," radiation ",released," -> ",radiation())
    return radiation()<=released+.001

func moving_support(actor:CharacterBody3D) -> bool:
    var platform:=AnimatableBody3D.new()
    platform.collision_layer=32
    platform.collision_mask=0
    var shape:=CollisionShape3D.new()
    var box:=BoxShape3D.new()
    box.size=Vector3(5,.2,4)
    shape.shape=box
    platform.add_child(shape)
    var capsule:=actor.get_child(0) as CollisionShape3D
    var bottom:float=capsule.position.y-(capsule.shape as CapsuleShape3D).height*.5
    var origin:=actor.global_position
    var old_mask:=actor.collision_mask
    platform.position=scene.to_local(origin+Vector3.UP*(bottom-.1)+Vector3.LEFT)
    scene.add_child(platform)
    actor.collision_mask=32
    if not game.set_step_material(7,platform):return false
    for i in 8:await get_tree().physics_frame
    if not actor.is_on_floor() or game.floor_material(0)!=7:return false
    var relative:=platform.to_local(actor.global_position)
    for i in 45:
        platform.position+=Vector3(.012,.006,0)
        platform.rotate_y(.012)
        await get_tree().physics_frame
    for i in 4:await get_tree().physics_frame
    var distance:=platform.to_global(relative).distance_to(actor.global_position)
    print("PLATFORM error ",distance," travel ",origin.distance_to(actor.global_position)," material ",game.floor_material(0))
    if distance>.05 or not actor.is_on_floor() or game.floor_material(0)!=7:return false
    var impacts:=[]
    var record:=func(id,speed,power,_p,_n):
        if id==0:impacts.append(Vector2(speed,power))
    game.character_impact.connect(record)
    var strength:=0.0
    for scale in [0.0,.2,.4]:
        if not player.set_impact_damage(scale):return false
        var initial:=game.read_entity(0).health()
        if not player.drive_character(Vector3.ZERO,true,4.0):return false
        for i in 7:await get_tree().physics_frame
        if actor.is_on_floor() or game.floor_material(0)!=-1:return false
        impacts.clear()
        actor.velocity=Vector3.DOWN*22
        for i in 25:await get_tree().physics_frame
        var final:=game.read_entity(0).health()
        print("LANDING ",scale," ",initial," -> ",final," impacts ",impacts," actor ",game.invoke_lua("return tostring(db.actor.health)"))
        if impacts.size()!=1 or impacts[0].x<21.9:return false
        if scale==0 and (impacts[0].y!=0 or final<initial-.001):return false
        var reported:=float(game.invoke_lua("return tostring(db.actor.health)").get("text","-1"))
        if absf(reported-final)>.0001:return false
        if scale>0:
            if impacts[0].y<=strength:return false
            strength=impacts[0].y
        if scale==.4 and final>=initial-.005:return false
    game.character_impact.disconnect(record)
    if not player.set_impact_damage(1.0):return false
    actor.collision_mask=old_mask
    platform.queue_free()
    for i in 28:await get_tree().physics_frame
    return actor.is_on_floor() and game.get_motion(0)==actor


func npc_hazard(section:String) -> bool:
    var spawn:=GammaR4Spawn.new()
    spawn.auto_spawn=false
    spawn.section=section
    spawn.position=Vector3(253.8,20.01,-550.824)
    game.add_child(spawn)
    spawn.spawn()
    var id:=-1
    for tick in 160:
        await get_tree().physics_frame
        id=spawn.spawned_id
        if id>0 and game.read_entity(id):break
    spawn.queue_free()
    var data:=game.read_entity(id)
    if id<=0 or not data or not data.alive():return false
    var npc:=GammaR4Object.new()
    npc.object_id=id
    game.add_child(npc)
    var body:=game.adopt_character(id)
    print("HAZARD NPC ",section," ",id," ",body," health ",data.health())
    if not body:return false
    var zone:=hazard_at(body.global_position)
    (zone.get_child(0).shape as BoxShape3D).size=Vector3(12,6,12)
    zone.affect_player=false
    zone.affect_npcs=false
    zone.burn=.45
    for tick in 12:
        if not game.drive_character(id,Vector3.ZERO):return false
        await get_tree().physics_frame
    var before:=game.read_entity(id).health()
    if not zone.overlaps_body(body) or not zone.overlaps_body(game.get_motion(0)):return false
    if not npc.character_exposure().is_zero_approx() or not game.player_exposure().is_zero_approx():return false
    zone.affect_npcs=true
    for tick in 21:
        if not game.drive_character(id,Vector3.ZERO):return false
        await get_tree().physics_frame
    var after:=game.read_entity(id).health()
    print("HAZARD ACTIVE ",section," ",npc.character_exposure()," hp ",before," -> ",after)
    if after<=0 or after>=before or not is_equal_approx(npc.character_exposure().z,.45):return false
    if not game.player_exposure().is_zero_approx() or not game.release_motion(id):return false
    for tick in 4:await get_tree().physics_frame
    if not game.read_entity(id).uses_navigation() or not npc.character_exposure().is_zero_approx():return false
    zone.queue_free()
    await get_tree().physics_frame
    if not game.adopt_character(id):return false
    for tick in 12:
        if not game.drive_character(id,Vector3.ZERO):return false
        await get_tree().physics_frame
    print("HAZARD RETURN ",section," ",npc.character_exposure()," health ",game.read_entity(id).health())
    if not npc.character_exposure().is_zero_approx() or game.read_entity(id).health()<after-.001:return false
    if not game.release_motion(id):return false
    npc.queue_free()
    var remove:=game.invoke_lua("local sim=alife() local npc=sim:object(%d) if npc then sim:release(npc,true) return 'sent' end"%id)
    if remove.get("text","")!="sent":return false
    for tick in 90:
        await get_tree().physics_frame
        if not game.read_entity(id):return true
    return false
