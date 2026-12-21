@tool
extends RefCounted

# Only the editor holds these RIDs. No level buffers or textures go into PackedScene.
const RADIUS:=112.0
const STEP:=36.0
var _worker:=Thread.new()
var _database:RefCounted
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

func _release():
    for instance in _instances:RenderingServer.free_rid(instance)
    _instances.clear()
    _current.clear()

func close():
    if _worker.is_started():_worker.wait_to_finish()
    _release()
    _materials.clear()
    _next_materials.clear()
    _pending.clear()
    _next.clear()
    _database=null
    _reader=null
    _owner_id=0
    _opened=false
    _collision_ready=false
    _center=Vector3.INF

func open(world:Node3D) -> bool:
    close()
    if not is_instance_valid(world) or not ClassDB.class_has_method(&"GammaXRayLevel",&"open_visuals"):return false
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

func _read_window(center:Vector3,first:bool,cached:Dictionary) -> Dictionary:
    var prefix:="levels/"+_level+"/"
    if first:
        var count:int=_reader.open_visuals(_database.read_file(prefix+"level",128<<20),_database.read_file(prefix+"level.geom",512<<20))
        if count==0:return {}
    var collision:=false
    if first and _database.has_file(prefix+"level.cform"):
        collision=_reader.open_memory(_database.read_file(prefix+"level.cform",512<<20))>0
    var rows:Array=_reader.visual_window(center,RADIUS)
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
    _next.append(mesh)

func tick(root:Node,camera:Camera3D) -> bool:
    if not is_instance_id_valid(_owner_id):return false
    var world:=instance_from_id(_owner_id) as Node3D
    if not root or not world.is_inside_tree() or (world!=root and not root.is_ancestor_of(world)):return false
    if _level!=String(world.get("preview_level")).strip_edges().to_lower():return false
    if not camera:return true
    if _pose!=world.global_transform:
        _pose=world.global_transform
        for instance in _instances:RenderingServer.instance_set_transform(instance,_pose)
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
    var eye:=world.to_local(camera.global_position)
    if not _center.is_finite() or eye.distance_to(_center)>=STEP:
        _center=eye
        var cached:={}
        for id in _materials:cached[id]=true
        return _worker.start(_read_window.bind(eye,not _opened,cached))==OK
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
