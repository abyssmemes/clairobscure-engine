extends Area3D
class_name GammaWater3D

## Physical water volume for the GRE player. Add one or more CollisionShape3D
## children with upright BoxShape3D shapes. The upper face is the surface.
## The water mesh and its rendering material are authored separately.
@export_range(0,16383,1) var material_index:=0
@export var enabled:=true

func _init():
    collision_layer=1<<30
    collision_mask=0
    monitoring=false

func _enter_tree():
    add_to_group(&"gamma_water_volumes")

func _exit_tree():
    remove_from_group(&"gamma_water_volumes")

func sample_column(point:Vector3,up:Vector3,index:int) -> Dictionary:
    if not enabled or not is_inside_tree() or is_queued_for_deletion():return {}
    var owner_id:=shape_find_owner(index)
    var collider:=shape_owner_get_owner(owner_id) as CollisionShape3D
    if not collider or collider.disabled or not collider.shape is BoxShape3D:return {}
    var basis:=collider.global_basis
    if not basis.is_finite() or basis.y.normalized().dot(up)<.99999:return {}
    if absf(basis.x.normalized().dot(up))>.0001 or absf(basis.z.normalized().dot(up))>.0001:return {}
    var half_height:float=(collider.shape as BoxShape3D).size.y*.5*basis.y.length()
    var plane:=up.dot(collider.global_position-point)
    if absf(plane)>half_height+.001:return {}
    return {"surface":point+up*(plane+half_height),"base":point+up*(plane-half_height),
        "material":clampi(material_index,0,16383)}
