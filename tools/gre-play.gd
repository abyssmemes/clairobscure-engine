extends SceneTree
## Interactive GRE session using the installed engine's local GammaXR mount.
## Run with --rendering-method forward_plus --rendering-driver d3d12.

var game:GammaR4World
var menu:ColorRect
var reported:=false

func _initialize():
    _start.call_deferred()

func _start():
    root.title="Gamma Ray Engine — Зов Припяти"
    var world:=GammaWorld3D.new()
    root.add_child(world)
    game=GammaR4World.new()
    game.post_mode=1
    game.post_quality=3
    game.native_level=true
    game.render_scale_percent=100
    game.native_distance=1500
    game.character_distance=400
    game.ground_cover_distance=56
    game.native_texture_size=3
    game.display_hdr=true
    game.direct12_compute=true
    game.ray_shadows=true
    game.ray_reflections=true
    game.ray_bounce=true
    game.ray_fog=true
    game.second_bounce=true
    game.level_activated.connect(func(level):print("GRE level ",level," window ",root.size))
    game.display_output.connect(func(active,peak):print("GRE display HDR ",active," peak ",peak))
    game.horizon_failed.connect(func(reason):push_error(reason))
    game.horizon_applied.connect(func(revision,mask,size):print("GRE Horizon ",revision," active ",mask," resolution ",size))
    game.lighting_report.connect(_lighting)
    game.stopped.connect(func():quit())
    world.add_child(game)
    if not game.runtime:
        quit(1)
        return
    var canvas:=CanvasLayer.new()
    canvas.process_mode=Node.PROCESS_MODE_ALWAYS
    root.add_child(canvas)
    menu=ColorRect.new()
    menu.color=Color(0.01,0.02,0.02,0.68)
    canvas.add_child(menu)
    menu.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
    menu.hide()
    var center:=CenterContainer.new()
    menu.add_child(center)
    center.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
    var actions:=VBoxContainer.new()
    center.add_child(actions)
    actions.add_theme_constant_override("separation",14)
    for title in ["Продолжить","Выйти из игры"]:
        var button:=Button.new()
        button.text=title
        button.custom_minimum_size=Vector2(300,58)
        button.add_theme_font_size_override("font_size",23)
        actions.add_child(button)
        if actions.get_child_count()==1:button.pressed.connect(_pause)
        else:button.pressed.connect(quit)
    root.window_input.connect(_input_event)

func _lighting(flags:int,triangles:int,builds:int,dispatches:int,error:int):
    if not reported and triangles>0:
        print("GRE lighting ",flags," triangles ",triangles," builds ",builds," dispatches ",dispatches," status ",error)
        reported=true

func _input_event(event:InputEvent):
    if event is InputEventKey and event.keycode==KEY_ESCAPE:
        root.set_input_as_handled()
        if event.pressed and not event.echo:_pause()

func _pause():
    if game.set_game_paused(not game.is_game_paused()):
        menu.visible=game.is_game_paused()

