extends RefCounted

static func check(stage:Node) -> bool:
    var world:=stage.get_node("Streaming") as GammaWorld3D
    var rules:=world.get_node("GammaStreamingRules")
    rules.call("configure_streaming",7,3,1)
    if world.streaming_limit!=7 or world.activation_budget!=3 or world.retirement_budget!=1:return false
    var a:=Vector3(-3,0,0)
    var b:=Vector3(3,0,0)
    if rules.call("can_cross",a,b)!=true:return false
    var region:=GammaRegion3D.new()
    region.region_id=&"crossing"
    region.bounds=AABB(Vector3(-.1,-1,-1),Vector3(.2,2,2))
    region.scene_path="res://author.tscn"
    region.process_mode=Node.PROCESS_MODE_DISABLED
    world.add_child(region)
    var blocked:bool=rules.call("can_cross",a,b)==false
    var clear:bool=rules.call("can_cross",a,a)==true and rules.call("can_cross",b,b)==true
    var p:=Vector3(-.32,0,0)
    var side:bool=rules.call("can_cross",p,p)==true and rules.call("can_walk",p,p,.3,1.8)==false
    var fits:bool=rules.call("can_walk",p,p,.12,1.8)==true
    if not side or not fits or rules.call("can_walk",a,b,.12,1.8)!=false:return false
    region.free()
    print("STREAM GRAPH 7/3/1 blocked ",blocked," endpoints ",clear)
    return blocked and clear and rules.call("can_cross",a,b)==true and rules.call("can_walk",a,b,.3,1.8)==true
