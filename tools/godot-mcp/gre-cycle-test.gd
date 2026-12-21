extends Node

func _ready():
    run.call_deferred()

func run():
    var shared:=GammaWorld3D.new()
    var observer:=Node3D.new()
    observer.position=Vector3(256.24,20,-550.82)
    observer.name="Eye"
    shared.add_child(observer)
    shared.observer_path=NodePath("Eye")
    var game:=GammaR4World.new()
    game.filesystem=OS.get_cmdline_user_args()[0]
    game.take_input=false
    game.motion_policy=1
    game.start_in_menu=true
    var marker:=GammaR4Spawn.new()
    marker.position=observer.position
    game.add_child(marker)
    var progress:=GammaProgress.new()
    progress.campaign="gre_cycle"
    var saves:=GammaR4Save.new()
    saves.progress=progress
    game.add_child(progress)
    game.add_child(saves)
    shared.add_child(game)
    add_child(shared)
    if not await preload("res://step-test.gd").start_menu(game):
        game.shutdown()
        get_tree().quit(3)
        return
    await game.world_ready
    await marker.activated
    while not game.get_motion(0):await get_tree().physics_frame
    var prior:=marker.spawned_identity
    progress.add_to_counter("visits",5)
    var ok:=await preload("res://step-test.gd").pause_game(game)
    if ok:ok=await preload("res://step-test.gd").cycle_world(game)
    for n in 120:
        if marker.spawned_id>0:break
        await get_tree().physics_frame
    print("MARKER ",prior," to ",marker.spawned_identity," progress ",progress.counter("visits"))
    ok=ok and prior>0 and marker.spawned_identity>0 and marker.spawned_identity!=prior and progress.counter("visits")==0
    if ok:ok=await preload("res://step-test.gd").checkpoint_menu(game,saves,marker,"dog_normal")
    if ok:
        ok=game.return_to_menu()
        for n in 4:await get_tree().physics_frame
        ok=ok and game.in_menu()
    game.shutdown()
    print("WORLD CYCLE ",ok," standalone ",not OS.has_feature("editor"))
    get_tree().quit(0 if ok else 3)
