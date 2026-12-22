@tool
extends RefCounted

# Only the editor holds these RIDs. No level buffers or textures go into PackedScene.
const RADIUS:=112.0
const STEP:=36.0
var _worker:=Thread.new()
var _database:RefCounted
var _loose:=false

# Same key layout as GammaXRayDatabase. Never resolve texture names outside
# the two directories chosen for this compiled SDK scene.
class SdkFiles extends RefCounted:
    var folder:String
    var textures:String
    var prefix:String

    func path(key:String) -> String:
        var local:=key.begins_with(prefix)
        if not local and (textures.is_empty() or not key.begins_with("textures/")):return ""
        var name:=key.trim_prefix(prefix if local else "textures/")
        for part in name.split("/"):
            if part.is_empty() or part in [".",".."] or not part.is_valid_filename():return ""
        return (folder if local else textures).path_join(name)

    func has_file(key:String) -> bool:
        var file:=path(key)
        return not file.is_empty() and FileAccess.file_exists(file)

    func read_file(key:String,limit:int) -> PackedByteArray:
        var file:=path(key)
        if file.is_empty():return PackedByteArray()
        var stream:=FileAccess.open(file,FileAccess.READ)
        if not stream or stream.get_length()>limit:return PackedByteArray()
        return stream.get_buffer(stream.get_length())

var _reader:RefCounted
var _level:=""
var _owner_id:=0
var _center:=Vector3.INF
var _opened:=false
var _collision_ready:=false
var _current:Array[ArrayMesh]=[]
var _instances:Array[RID]=[]
var _pending:Array=[]
var _next:Array[ArrayMesh]=[]
var _materials:Dictionary={}
var _next_materials:Dictionary={}
var _pose:=Transform3D.IDENTITY
var _separate:Dictionary={}
var _split:Dictionary={}

func _release():
    for instance in _instances:RenderingServer.free_rid(instance)
    _instances.clear()
    _split.clear()
    _current.clear()

func close():
    if _worker.is_started():_worker.wait_to_finish()
    _release()
    _materials.clear()
    _next_materials.clear()
    _pending.clear()
    _next.clear()
    _database=null
    _loose=false
    _reader=null
    _owner_id=0
    _separate.clear()
    _opened=false
    _collision_ready=false
    _center=Vector3.INF

func open(world:Node3D) -> bool:
    close()
    if not is_instance_valid(world) or not ClassDB.class_has_method(&"GammaXRayLevel",&"open_visuals"):return false
    if world.get_script()==load("res://addons/gamma_core/r4_geometry.gd"):
        var files:=SdkFiles.new()
        files.folder=String(world.get("level_directory")).replace("\\","/").trim_suffix("/")
        files.textures=String(world.get("texture_directory")).replace("\\","/").trim_suffix("/")
        _level=files.folder.get_file()
        if not _level.is_valid_ascii_identifier():return false
        files.prefix="levels/"+_level+"/"
        for file in ["level","level.geom","level.cform"]:
            if not files.has_file(files.prefix+file):return false
        _database=files
        _reader=ClassDB.instantiate(&"GammaXRayLevel")
        _owner_id=world.get_instance_id()
        _loose=true
        return true
    _level=String(world.get("preview_level")).strip_edges().to_lower()
    if not _level.is_valid_ascii_identifier():return false
    var fs:String=world.get("filesystem")
    if fs.is_empty():
        var local:=OS.get_executable_path().get_base_dir().path_join("GammaXR/local.txt")
        if not FileAccess.file_exists(local):return false
        fs=FileAccess.get_file_as_string(local).strip_edges()
    if not FileAccess.file_exists(fs):return false
    var db:RefCounted=ClassDB.instantiate(&"GammaXRayDatabase")
    if not db.mount(ProjectSettings.globalize_path(fs).get_base_dir()) or not db.has_file("levels/"+_level+"/level.geom"):return false
    _database=db
    _reader=ClassDB.instantiate(&"GammaXRayLevel")
    _owner_id=world.get_instance_id()
    return true

static func _cutout(key:String) -> bool:
    return "flora" in key or "tree" in key or "aref" in key or "fence" in key or "leaf" in key or "grass" in key

func _read_window(center:Vector3,first:bool,cached:Dictionary,separate:Dictionary) -> Dictionary:
    var prefix:="levels/"+_level+"/"
    if first:
        var count:int=_reader.open_visuals(_database.read_file(prefix+"level",128<<20),_database.read_file(prefix+"level.geom",512<<20))
        if count==0:return {}
    var collision:=false
    if first and _database.has_file(prefix+"level.cform"):
        collision=_reader.open_memory(_database.read_file(prefix+"level.cform",512<<20))>0
    var rows:Array=_reader.visual_window(center,RADIUS,separate)
    var images:Dictionary={}
    for row in rows:
        if cached.has(row.material):continue
        var name:String=row.texture.replace("\\","/").to_lower().trim_suffix(".dds")
        if name.is_empty() or images.has(name):continue
        var file:=name+".dds"
        var path:=prefix+file if _database.has_file(prefix+file) else "textures/"+file
        var bytes:PackedByteArray=_database.read_file(path,32<<20)
        if bytes.is_empty():continue
        var image:=Image.new()
        if image.load_dds_from_buffer(bytes)!=OK:continue
        var mip:=0
        var limit:=4096 if name.begins_with("terrain/") else 512
        while mip<image.get_mipmap_count() and (maxi(image.get_width(),image.get_height())>>mip)>limit:mip+=1
        if mip:
            var data:=image.get_data().slice(image.get_mipmap_offset(mip))
            image=Image.create_from_data(maxi(1,image.get_width()>>mip),maxi(1,image.get_height()>>mip),mip<image.get_mipmap_count(),image.get_format(),data)
        # GRE's RenderingDevice maps DXT1 to BC1 RGB with alpha forced to one.
        # Restore the one-bit mask before uploading foliage to the editor.
        if image.get_format()==Image.FORMAT_DXT1 and _cutout((row.shader+" "+name).to_lower()):
            if image.decompress()!=OK:continue
        images[name]=image
    for row in rows:
        row.image=images.get(row.texture.replace("\\","/").to_lower().trim_suffix(".dds"))
    return {"rows":rows,"collision":collision}

func _append(row:Dictionary):
    var material:StandardMaterial3D=_materials.get(row.material)
    if not material:
        material=StandardMaterial3D.new()
        material.resource_name=row.texture
        material.cull_mode=BaseMaterial3D.CULL_DISABLED
        if row.image:material.albedo_texture=ImageTexture.create_from_image(row.image)
        # Frame12 classifies coverage using both shader and texture names.
        var key:String=(row.shader+" "+row.texture).to_lower()
        if "terrain" not in key:
            if "water" in row.shader or "glass" in key or "blend" in key or "translucent" in key:
                material.transparency=BaseMaterial3D.TRANSPARENCY_ALPHA
            elif _cutout(key):
                material.transparency=BaseMaterial3D.TRANSPARENCY_ALPHA_SCISSOR
                material.alpha_scissor_threshold=0.38
    _next_materials[row.material]=material
    var arrays:=[]
    arrays.resize(Mesh.ARRAY_MAX)
    arrays[Mesh.ARRAY_VERTEX]=row.vertices
    arrays[Mesh.ARRAY_NORMAL]=row.normals
    arrays[Mesh.ARRAY_TEX_UV]=row.uv
    arrays[Mesh.ARRAY_INDEX]=row.indices
    var mesh:=ArrayMesh.new()
    mesh.add_surface_from_arrays(Mesh.PRIMITIVE_TRIANGLES,arrays)
    mesh.surface_set_material(0,material)
    if row.visual>=0:
        mesh.set_meta(&"visual",row.visual)
        mesh.set_meta(&"pivot",row.pivot)
    _next.append(mesh)

func tick(root:Node,camera:Camera3D) -> bool:
    if not is_instance_id_valid(_owner_id):return false
    var world:=instance_from_id(_owner_id) as Node3D
    if not root or not world.is_inside_tree() or (world!=root and not root.is_ancestor_of(world)):return false
    if _loose:
        if String(world.get("level_directory")).replace("\\","/").trim_suffix("/")!=_database.folder or String(world.get("texture_directory")).replace("\\","/").trim_suffix("/")!=_database.textures:return false
    elif _level!=String(world.get("preview_level")).strip_edges().to_lower():return false
    if not camera:return true
    if _pose!=world.global_transform:
        _pose=world.global_transform
        for instance in _instances:RenderingServer.instance_set_transform(instance,_pose)
    var edits:Dictionary={} if _loose else _edits(world)
    _sync(edits,world)
    if _worker.is_started():
        if _worker.is_alive():return true
        var result:Dictionary=_worker.wait_to_finish()
        if result.is_empty():return false
        if not _opened:_collision_ready=result.collision
        _opened=true
        _pending=result.rows
        if _pending.is_empty():
            _release()
            _materials.clear()
    if not _pending.is_empty():
        var deadline:=Time.get_ticks_usec()+2200
        while not _pending.is_empty() and Time.get_ticks_usec()<deadline:
            _append(_pending.pop_back())
        if not _pending.is_empty():return true
        _release()
        _current=_next
        _next=[]
        _materials=_next_materials
        _next_materials={}
        for mesh in _current:
            var instance:=RenderingServer.instance_create2(mesh.get_rid(),world.get_world_3d().scenario)
            RenderingServer.instance_set_transform(instance,_pose)
            _instances.append(instance)
            if mesh.has_meta(&"visual"):
                _split[mesh.get_meta(&"visual")]={"rid":instance,"pivot":mesh.get_meta(&"pivot")}
        _sync(edits,world)
    var eye:=world.to_local(camera.global_position)
    var separate:={}
    var moving:=not _center.is_finite() or eye.distance_to(_center)>=STEP
    var center:=eye if moving else _center
    for id in edits:
        var part:GammaR4Visual3D=edits[id]
        var in_range:=center.distance_to(part.position)<=RADIUS+part.source_radius*absf(part.scale.x)
        separate[id]=[part.source_stamp,part.material_stamp,in_range]
    if moving or separate!=_separate:
        _separate=separate
        _center=eye
        var cached:={}
        for id in _materials:cached[id]=true
        return _worker.start(_read_window.bind(eye,not _opened,cached,separate))==OK
    return true

func snap_to_ground(nodes:Array,history:EditorUndoRedoManager) -> int:
    if not _collision_ready or not is_instance_id_valid(_owner_id):return 0
    var world:=instance_from_id(_owner_id) as Node3D
    var root:=EditorInterface.get_edited_scene_root()
    if not root or not world.is_inside_tree() or not world.is_visible_in_tree():return 0
    var inverse:=world.global_transform.affine_inverse()
    var changes:={}
    for node in nodes:
        if not node is MeshInstance3D or not node.mesh or node.owner!=root or not world.is_ancestor_of(node):continue
        var bounds:AABB=(inverse*node.global_transform)*node.get_aabb()
        var start:=bounds.get_center()
        var hit:Dictionary=_reader.intersect_level(start,start+Vector3.DOWN*512.0)
        if hit.is_empty():continue
        var offset:float=hit.position.y-bounds.position.y
        if absf(offset)<0.0001:continue
        changes[node]=node.global_position+world.global_basis.y*offset
    if changes.is_empty():return 0
    history.create_action("Поставить на поверхность R4",UndoRedo.MERGE_DISABLE,root)
    for node in changes:
        history.add_do_property(node,"global_position",changes[node])
        history.add_undo_property(node,"global_position",node.global_position)
    history.commit_action()
    return changes.size()

func _edits(world:Node3D) -> Dictionary:
    var result:={}
    for child in world.get_children():
        if child is GammaR4Visual3D and child.level_name==_level:
            result[child.visual_id]=child
    return result

func _sync(edits:Dictionary,world:Node3D):
    for id in _split:
        var selected:GammaR4Visual3D=edits.get(id)
        var part:Dictionary=_split[id]
        var pose:=_pose
        if selected and selected.valid_pose():
            pose=selected.global_transform*Transform3D(Basis.IDENTITY,-part.pivot)
        RenderingServer.instance_set_transform(part.rid,pose)
        RenderingServer.instance_set_visible(part.rid,selected.is_visible_in_tree() if selected else world.is_visible_in_tree())

func select_visual(origin:Vector3,direction:Vector3,history:EditorUndoRedoManager,target:GammaR4Visual3D=null) -> bool:
    if not _opened or _worker.is_started() or not _pending.is_empty() or not is_instance_id_valid(_owner_id):return false
    var world:=instance_from_id(_owner_id) as Node3D
    var root:=EditorInterface.get_edited_scene_root()
    if not root or not world.is_inside_tree() or not world.is_visible_in_tree() or (root!=world and not root.is_ancestor_of(world)):return false
    var edits:=_edits(world)
    var poses:={}
    for id in _split:
        var item:GammaR4Visual3D=edits.get(id)
        if not item:continue
        if not item.visible:poses[id]=null
        elif item.valid_pose():poses[id]=item.transform*Transform3D(Basis.IDENTITY,-_split[id].pivot)
    var local:=world.global_transform.affine_inverse()
    var hit:Dictionary=_reader.pick_visual(local*origin,local.basis*direction,_center,RADIUS,poses)
    if hit.is_empty():return false
    var node:GammaR4Visual3D=edits.get(hit.id)
    if target:
        if target.get_parent()!=world or not _split.has(target.visual_id):return false
        var material:int=hit.material
        if node and _split.has(hit.id) and node.material_stamp:material=node.material_stamp
        return apply_material(target,material,history)
    if not node:
        node=GammaR4Visual3D.new()
        node.name="Surface"
        node.level_name=_level
        node.visual_id=hit.id
        node.source_stamp=hit.stamp
        node.source_pivot=hit.pivot
        node.source_radius=hit.radius
        node.source_material=hit.material
        node.position=hit.pivot
        history.create_action("Выбрать поверхность R4",UndoRedo.MERGE_DISABLE,root)
        history.add_do_method(world,"add_child",node,true)
        history.add_do_method(node,"set_owner",root)
        history.add_do_reference(node)
        history.add_undo_method(world,"remove_child",node)
        history.commit_action()
    elif node.source_stamp!=hit.stamp:
        push_error("R4 visual has changed in the source archive")
        return false
    var selection:=EditorInterface.get_selection()
    selection.clear()
    selection.add_node(node)
    EditorInterface.inspect_object(node)
    return true

func apply_material(target:GammaR4Visual3D,material:int,history:EditorUndoRedoManager) -> bool:
    if not is_instance_id_valid(_owner_id) or target.get_parent()!=instance_from_id(_owner_id) or target.level_name!=_level:return false
    if material==target.source_material:material=0
    if material==target.material_stamp:return true
    history.create_action("Назначить материал R4",UndoRedo.MERGE_DISABLE,target)
    history.add_do_property(target,"material_stamp",material)
    history.add_undo_property(target,"material_stamp",target.material_stamp)
    history.commit_action()
    return true
