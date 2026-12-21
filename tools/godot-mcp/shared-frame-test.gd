extends RefCounted

static func capture(world:GammaR4World) -> Image:
    # Physics can catch up several steps before a single GPU submission.
    # Retire all three buffered frames after editing a material or pose.
    var count:=4 if DisplayServer.get_name()=="headless" else 1
    var pixels:Array[Image]=[]
    for n in count:
        if not world.request_world_frame():return null
        world.world_frame_captured.connect(func(frame:Image):pixels.append(frame),CONNECT_ONE_SHOT)
        for i in 60:
            if pixels.size()>n:break
            await world.get_tree().process_frame
        if pixels.size()<=n or not pixels[n] or pixels[n].is_empty():return null
    return pixels.back()

static func sample(world:GammaR4World, label:String) -> Color:
    var image:Image
    if DisplayServer.get_name()=="headless":
        for i in 2:await world.get_tree().physics_frame
        image=await capture(world)
        if not image:
            push_error("Missing Frame12 image for "+label)
            return Color.BLACK
    else:
        for i in 8:await RenderingServer.frame_post_draw
        image=world.get_viewport().get_texture().get_image()
        if not OS.has_feature("template"):
            image.save_png("res://"+label+".png")
    # Avoid UI crosshairs in the middle of the image.
    return image.get_pixel(int(image.get_width()*0.509),image.get_height()>>1)

static func frame_id(world:GammaR4World) -> int:
    var frames:=[]
    var collect:=func(n,_solid,_alpha,_triangles,_textures,_sent,_error):frames.append(n)
    world.native_frame.connect(collect)
    for i in 60:
        world.request_horizon_state()
        await world.get_tree().process_frame
        if not frames.is_empty():break
    world.native_frame.disconnect(collect)
    return -1 if frames.is_empty() else frames.back()

static func check_dispatch(world:GammaR4World, direct:bool,initial:bool=true) -> bool:
    # Sample both endpoints before _physics_process, including when called from a render timer.
    await world.get_tree().physics_frame
    var first:=world.last_step
    if direct and initial:
        print("R4 PRECACHE native=",first.direct_precache," legacy=",first.legacy_precache," total legacy passes=",first.legacy_passes)
        if not first.render_ready or first.direct_precache<60 or first.legacy_precache!=0 or first.legacy_passes!=0:return false
        if not world.runtime.horizon_options(PackedInt32Array([1])).is_empty():return false
        if not world.runtime.horizon_options(PackedInt32Array([1,1,1,1])).is_empty():return false
        var report:PackedInt32Array=world.runtime.horizon_options(PackedInt32Array())
        if report.size()!=33 or report[6]!=3 or report[22]<1:return false
    if not first.has("direct_passes") or not first.has("legacy_passes"):return false
    for i in 16:
        await world.get_tree().physics_frame
    var last:=world.last_step
    if not last.has("direct_passes") or not last.has("legacy_passes"):return false
    var native:int=last.direct_passes-first.direct_passes
    var raster:int=last.legacy_passes-first.legacy_passes
    print("R4 DISPATCH expected direct=",direct," ticks=",last.tick-first.tick," native=",native," legacy=",raster)
    if last.tick-first.tick!=16 or last.frame-first.frame!=16:return false
    return (native==16 and raster==0) if direct else (native==0 and raster>=16)

static func check(world:GammaR4World, check_depth:=false, authored:GammaR4Geometry3D=null) -> bool:
    if not await check_dispatch(world,true):return false
    var post_mode:=world.post_mode
    var initial:PackedInt32Array=world.runtime.horizon_options(PackedInt32Array())
    if initial.size()!=33:return false
    world.use_environment_post(false)
    var confirmed:=false
    for n in 120:
        world.request_horizon_state()
        await world.get_tree().physics_frame
        var status:PackedInt32Array=world.runtime.horizon_options(PackedInt32Array())
        if status.size()==33 and status[1]>initial[1] and status[2]==0 and status[6]==3:
            confirmed=true
            break
    if not confirmed or not await check_dispatch(world,true,false):return false
    print("POST OFF native with geometry")
    world.post_mode=post_mode
    world.request_horizon_state()
    var before:=await frame_id(world)
    if before<1:return false
    var layer:=authored if authored else GammaR4Geometry3D.new()
    var rules:=layer.get_node_or_null("GammaMaterialsRules")
    if authored and (not rules or not rules.has_method("apply_albedo")):return false
    layer.game_world=world
    layer.auto_start=false
    var box:=MeshInstance3D.new()
    box.mesh=BoxMesh.new()
    box.layers=5
    var material:=StandardMaterial3D.new()
    material.albedo_color=Color(1,0.005,0.03)
    box.material_override=material
    world.add_child(box)
    box.global_position=world.eye_position()+world.look_direction()*2.3
    layer.source=box
    if not authored:world.add_child(layer)
    layer.failed.connect(func(reason):print("ATTACH FAILED ",reason))
    if not layer.rebuild():return false
    var start:=Time.get_ticks_msec()
    while not layer.is_active() and Time.get_ticks_msec()-start<16000:
        await world.get_tree().process_frame
    if not layer.is_active() or box.layers!=0:return false
    var busy:=GammaR4Geometry3D.new()
    busy.auto_start=false
    busy.game_world=world
    busy.source=box
    world.add_child(busy)
    if busy.rebuild():return false
    busy.queue_free()
    var front:=await sample(world,"shared-r4")
    if check_depth:
        # The editor lab faces an opaque tree canopy. Move along the same ray.
        var rays:=[]
        var count:=func(_parts,_hands,_bones,triangles):rays.append(triangles)
        world.native_skins.connect(count)
        for i in 12:
            world.request_horizon_state()
            await world.get_tree().create_timer(0.1).timeout
            if rays.has(12):break
        world.native_skins.disconnect(count)
        box.global_position=world.eye_position()+world.look_direction()*18.0
        var behind:=await sample(world,"shared-behind")
        print("SHARED DEPTH ",behind," DXR ",rays)
        if not rays.has(12) or behind.r>behind.g+0.08:return false
    box.position+=Vector3.UP*12.0
    var away:=await sample(world,"shared-moved")
    print("SHARED R4 ",front," -> ",away)
    if not layer.is_active() or box.layers!=0:
        print("LOST GEOMETRY ",layer.is_active()," ",box.layers," revision ",world._geometry_revision)
        return false
    box.global_position=world.eye_position()+world.look_direction()*2.3
    # Edit faster than the three frame slots can be retired as a group.
    var revision:=world._geometry_revision
    if not revision or layer.refresh_material(box,1):return false
    if world.runtime.replace_level_albedo(revision+1,false,0,PackedByteArray([1,2,3,4]),Vector2i.ONE):return false
    material.transparency=BaseMaterial3D.TRANSPARENCY_ALPHA
    if layer.refresh_material(box):return false
    material.transparency=BaseMaterial3D.TRANSPARENCY_DISABLED
    var tex:=Image.create(16,32,false,Image.FORMAT_RGBA8)
    tex.fill(Color.WHITE)
    material.albedo_texture=ImageTexture.create_from_image(tex)
    for i in 7:
        material.albedo_color=Color.GREEN if i%2==0 else Color.BLUE
        if authored:
            if not rules.call("apply_albedo",box,0):return false
        elif not layer.refresh_material(box):return false
        await world.get_tree().physics_frame
        if world._geometry_revision!=revision or not layer.is_active() or box.layers!=0:return false
    print("LIVE MATERIAL rigid revision ",revision," graph ",authored!=null)
    var replaced:=await sample(world,"shared-replaced")
    print("REPLACEMENT SAMPLE ",replaced)
    if replaced.g<replaced.r+0.10:return false
    layer.stop()
    var restored:bool=box.layers==5 and not layer.is_active() and world.runtime.active()
    if not authored:layer.queue_free()
    box.queue_free()
    var after:=await frame_id(world)
    print("SHARED REPLACEMENT ",replaced," frames ",before," -> ",after)
    if not (after>before and restored and front.r>front.g+0.10 and front.r-front.g>away.r-away.g+0.08):return false
    return await check_skinned_submission(world)

static func check_skinned_submission(world:GammaR4World) -> bool:
    var layer:=GammaR4Geometry3D.new()
    layer.game_world=world
    layer.auto_start=false
    var rig:=Skeleton3D.new()
    rig.add_bone("root")
    rig.add_bone("arm")
    rig.set_bone_parent(1,0)
    rig.reset_bone_poses()
    var mesh:=ArrayMesh.new()
    var source:=BoxMesh.new().get_mesh_arrays()
    var joints:=PackedInt32Array()
    var weights:=PackedFloat32Array()
    for i in source[Mesh.ARRAY_VERTEX].size():
        joints.append_array(PackedInt32Array([0,1,0,0]))
        weights.append_array(PackedFloat32Array([.25,.75,0,0]))
    source[Mesh.ARRAY_BONES]=joints
    source[Mesh.ARRAY_WEIGHTS]=weights
    mesh.add_surface_from_arrays(Mesh.PRIMITIVE_TRIANGLES,source)
    var skin:=MeshInstance3D.new()
    skin.mesh=mesh
    skin.skin=rig.create_skin_from_rest_transforms()
    skin.skeleton=NodePath("..")
    skin.layers=3
    var material:=StandardMaterial3D.new()
    material.albedo_color=Color.RED
    skin.material_override=material
    rig.add_child(skin)
    world.add_child(rig)
    var eye:=world.eye_position()
    var forward:=world.look_direction()
    rig.global_position=eye+forward*2.3
    layer.source=rig
    world.add_child(layer)
    layer.failed.connect(func(reason):print("SHARED SKIN FAILURE ",reason))
    if not layer.rebuild():return false
    var front:=await sample(world,"skin-shared")
    if not layer.is_active() or skin.layers!=0:return false
    rig.set_bone_pose_position(1,Vector3.UP*3.0)
    var moved:=await sample(world,"skin-posed")
    rig.set_bone_pose_position(1,Vector3.ZERO)
    skin.hide()
    var hidden:=await sample(world,"skin-hidden")
    skin.show()
    var restored:=await sample(world,"skin-restored")
    print("SHARED SKIN front ",front," pose ",moved," hidden ",hidden," restored ",restored)
    if front.r-front.g<.08 or restored.r-restored.g<.08:return false
    if front.r-front.g<moved.r-moved.g+.07 or front.r-front.g<hidden.r-hidden.g+.07:return false
    # Replace a skinned-only revision with a mix of rigid and skinned surfaces.
    var fixed:=MeshInstance3D.new()
    fixed.mesh=BoxMesh.new()
    fixed.position=Vector3.UP*5.0
    rig.add_child(fixed)
    if not layer.rebuild():return false
    for j in 90:
        await world.get_tree().process_frame
        if layer.is_active():break
    var revision:=world._geometry_revision
    if not revision or not layer.is_active():return false
    for i in 5:
        material.albedo_color=Color.GREEN if i%2==0 else Color.BLUE
        if not layer.refresh_material(skin):return false
        await world.get_tree().physics_frame
        if world._geometry_revision!=revision or not layer.is_active() or fixed.layers!=0 or skin.layers!=0:return false
    print("LIVE MATERIAL skin revision ",revision)
    var replaced:=await sample(world,"skin-replaced")
    rig.global_position=eye-forward*8.0
    var behind:=await sample(world,"skin-behind")
    print("SHARED SKIN replacement ",replaced," behind ",behind)
    layer.stop()
    var ok:=skin.layers==3 and fixed.layers==1 and replaced.g-replaced.r>.08 and replaced.g-replaced.r>behind.g-behind.r+.06
    layer.queue_free()
    rig.queue_free()
    return ok

static func skin_report(world:GammaR4World) -> Array:
    var reports:=[]
    var collect:=func(parts,hands,bones,triangles):reports.append([parts,hands,bones,triangles])
    world.native_skins.connect(collect)
    for i in 40:
        world.request_horizon_state()
        await world.get_tree().process_frame
        if reports.size()>2:break
    world.native_skins.disconnect(collect)
    return [] if reports.is_empty() else reports.back()

static func check_animated_actor(world:GammaR4World) -> bool:
    var db:=GammaXRayDatabase.new()
    if not db.mount(world.filesystem.get_base_dir()):return false
    var settings:=GammaSettings.new()
    if not settings.load_archive(db):return false
    var model:=GammaSkeletalModel3D.new()
    model.auto_start=false
    world.add_child(model)
    model.initial_clip="norm_walk_fwd_1"
    if not model.load_section(db,settings,"actor"):return false
    var layer:=GammaR4Geometry3D.new()
    layer.game_world=world
    layer.source=model
    layer.auto_start=false
    world.add_child(layer)
    var eye:=world.eye_position()
    var forward:=world.look_direction()
    model.global_position=eye+forward*3.0-Vector3.UP
    if not layer.rebuild():return false
    for i in 12:await RenderingServer.frame_post_draw
    if not layer.is_active():return false
    var near:=await skin_report(world)
    model.global_position=eye+forward*22.0-Vector3.UP
    for i in 8:await RenderingServer.frame_post_draw
    var far:=await skin_report(world)
    model.global_position=eye+forward*3.0-Vector3.UP
    for i in 8:await RenderingServer.frame_post_draw
    var back:=await skin_report(world)
    print("SHARED ACTOR near ",near," far ",far," back ",back)
    layer.stop()
    layer.queue_free()
    model.queue_free()
    if near.size()!=4 or far.size()!=4 or back.size()!=4:return false
    for visible in [near,back]:
        if visible[0]-far[0]!=2 or visible[2]-far[2]!=94 or visible[3]-far[3]!=6352:return false
    return true

static func average_rgb(world:GammaR4World) -> Vector3:
    for i in 6:await world.get_tree().physics_frame
    var image:=await capture(world)
    if not image:return Vector3(-1,-1,-1)
    var sum:=Vector3.ZERO
    for y in range(1,8):
        for x in range(1,12):
            var rgb:=image.get_pixel(image.get_width()*x/12,image.get_height()*y/8)
            sum+=Vector3(rgb.r,rgb.g,rgb.b)
    return sum/77.0

static func check_gradient(world:GammaR4World) -> bool:
    var ramp:=Gradient.new()
    ramp.colors=PackedColorArray([Color(.65,0,0),Color(1,0,0)])
    if world.set_color_grade(null,.7) or world.set_gradient_strength(1.2):return false
    if not world.set_color_grade(ramp,0):return false
    if OS.has_feature("editor"):
        if not world.set_gradient_strength(1):return false
    else:
        var graph:=Node.new()
        graph.set_script(load("res://grade-test.torch"))
        world.add_child(graph)
        graph.queue_free()
    var red:=await average_rgb(world)
    ramp.colors=PackedColorArray([Color(0,0,.65),Color(0,0,1)])
    var blue:=await average_rgb(world)
    if not world.set_color_grade(null,0):return false
    var original:=await average_rgb(world)
    print("D3D12 GRADIENT ",red," -> ",blue," -> ",original)
    return red.x>.28 and absf(red.y)+absf(red.z)<.03 and blue.z>.28 and absf(blue.x)+absf(blue.y)<.03 and original.y>.002
