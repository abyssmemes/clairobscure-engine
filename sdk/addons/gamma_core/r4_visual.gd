@tool
class_name GammaR4Visual3D
extends Node3D

# A local override of one compiled visual. The level archive owns the vertex data.
@export_storage var level_name: String
@export_storage var visual_id: int = -1
@export_storage var source_stamp: int
@export_storage var source_pivot: Vector3
@export_storage var source_radius: float
@export_storage var source_material: int
@export_storage var material_stamp: int

static func _valid(value:Transform3D) -> bool:
    var size:=value.basis.x.length()
    return value.is_finite() and size>=0.01 and size<=100.0 and (value.basis*(1.0/size)).is_conformal() and value.basis.determinant()>0.0

func valid_pose() -> bool:
    return _valid(transform)

func _can_configure() -> bool:
    var world:=get_parent()
    return not Engine.is_editor_hint() and world!=null and world.get_script()==load("res://addons/gamma_core/r4_world.gd") and not world.is_node_ready() and not world.get("runtime")

## R4 snapshots the scene once, at world startup. Never accept a late edit.
func configure_surface(pose:Transform3D,enabled:bool) -> bool:
    if not _can_configure() or not _valid(pose):return false
    transform=pose
    visible=enabled
    return true

func sample_material(source:GammaR4Visual3D) -> bool:
    if not _can_configure():return false
    if source!=null and (not is_instance_valid(source) or source.get_parent()!=get_parent() or source.level_name!=level_name):return false
    var key:=0
    if source:key=source.material_stamp if source.material_stamp else source.source_material
    material_stamp=key if key!=source_material else 0
    return true

func edit() -> Dictionary:
    return {"level":level_name,"id":visual_id,"stamp":source_stamp,"pose":transform,"hidden":not visible,"material":material_stamp}
