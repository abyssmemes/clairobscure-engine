extends SceneTree

func _initialize():
    run.call_deferred()

func run():
    var game := GammaR4World.new()
    game.filesystem = OS.get_cmdline_user_args()[0]
    game.take_input = false
    game.static_collision = 1
    game.motion_policy = 1
    root.add_child(game)
    # Simulate loss of the collision window between reservation and acquisition.
    game.static_collision = 2
    var start := Time.get_ticks_msec()
    var pending := false
    var recovered := false
    var last_tick := -1
    while Time.get_ticks_msec()-start < 60000 and game.runtime:
        await physics_frame
        if not game.last_step.get("ready",false) or game.last_step.tick==last_tick:continue
        last_tick=game.last_step.tick
        var owner := str(game.invoke_lua("return gre_character_backend(0)").get("text",""))
        if owner=="pending":
            pending=true
        elif owner=="ode":
            recovered=pending and game.get_motion(0)==null
            break
        elif owner in ["jolt","conflict"]:
            break
    game.shutdown()
    game.queue_free()
    await process_frame
    print("SPAWN FALLBACK ",pending," -> ",recovered)
    quit(0 if recovered else 3)
