extends Area3D
class_name GammaWater3D

## Physical water volume for players, props and rigs. Add one or more CollisionShape3D
## children with upright BoxShape3D shapes. The upper face is the surface.
## The water mesh and its rendering material are authored separately.
@export_range(0,16383,1) var material_index:=0:
    set(value):
        material_index=clampi(value,0,16383)
        set_meta(&"gamma_water_material",material_index)
@export var enabled:=true:
    set(value):
        enabled=value
        set_meta(&"gamma_water_enabled",enabled)

func _init():
    collision_layer=1<<30
    collision_mask=0
    monitoring=false

func _enter_tree():
    add_to_group(&"gamma_water_volumes")

func _exit_tree():
    remove_from_group(&"gamma_water_volumes")
