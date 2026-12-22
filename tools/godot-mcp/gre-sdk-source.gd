extends SceneTree

# Read exactly the CoP inputs used by the offline scene importer. The GRE mount
# resolves patch precedence, compression and checksums just as in the viewport.
func _initialize() -> void:
    quit(0 if extract(OS.get_cmdline_user_args()) else 1)

func extract(args: PackedStringArray) -> bool:
    if args.size() not in [3, 4, 5] or not args[1].is_valid_ascii_identifier() or not args[2].is_absolute_path():
        return false
    var db := GammaXRayDatabase.new()
    if not db.mount(args[0]):
        push_error("Cannot mount X-Ray archives")
        return false
    if args.size() >= 4:
        if not textures(db, args[2], args[3], args[1]):
            return false
        return args.size() == 4 or preserve_details(db, args[1], args[3].get_base_dir(), args[4])
    var base := "levels/" + args[1] + "/"
    var required := ["gamemtl.xr", "shaders_xrlc.xr", "spawns/all.spawn",
        base + "level", base + "level.geom", base + "level.cform", base + "level.ai"]
    var files := required.duplicate()
    files.append_array(["shaders.xr", "game.graph", "configs/game_levels.ltx", "configs/game_maps_single.ltx"])
    for name in ["build.lights", "level.geomx", "level.ltx", "level.game", "level.spawn",
            "level.details", "level.env_mod", "level.fog_vol", "level.hom", "level.som",
            "level.ps_static", "level.snd_env", "level.snd_static", "level.wallmarks",
            "level_lods.dds", "level_lods_nm.dds", "build_details.dds", "level.graph", "level.gct"]:
        files.append(base + name)
    for key in files:
        if not db.has_file(key):
            if key in required:
                push_error("Missing required X-Ray input " + key)
                return false
            continue
        var path := args[2].path_join(key)
        if FileAccess.file_exists(path) or DirAccess.make_dir_recursive_absolute(path.get_base_dir()) != OK:
            return false
        var bytes: PackedByteArray = db.read_file(key, 512 << 20)
        var file := FileAccess.open(path, FileAccess.WRITE)
        if bytes.is_empty() or not file or not file.store_buffer(bytes):
            push_error("Cannot stage " + key)
            return false
        file.close()
        print(key, " ", bytes.size())
    return true

func preserve_details(db: GammaXRayDatabase, level: String, output: String, report: String) -> bool:
    var doc = JSON.parse_string(FileAccess.get_file_as_string(report))
    if not doc is Dictionary or doc.get("level") != level:
        return false
    var wanted := {}
    for item in doc.get("sources", []):
        if item.file in ["level.details", "build_details.dds"]:
            wanted[item.file] = item.sha256
    if not wanted.has("level.details"):
        return true
    if wanted.size() != 2:
        return false
    var layer := {}
    for key in wanted:
        var bytes: PackedByteArray = db.read_file("levels/" + level + "/" + key, 128 << 20)
        var digest := HashingContext.new()
        digest.start(HashingContext.HASH_SHA256)
        if bytes.is_empty() or digest.update(bytes) != OK or digest.finish().hex_encode() != wanted[key]:
            return false
        layer[key] = bytes
    for key in layer:
        var path := output.path_join(key)
        if FileAccess.file_exists(path):
            if FileAccess.get_sha256(path) != wanted[key]:
                return false
            continue
        var file := FileAccess.open(path, FileAccess.WRITE)
        if not file or not file.store_buffer(layer[key]):
            return false
        file.close()
    print("Retained compiled ground cover")
    return true

# SDK 0.7 build.prj EB_Textures. Only read the names, never load the geometry here.
func textures(db: GammaXRayDatabase, dest: String, project: String, level: String) -> bool:
    var input := FileAccess.open(project, FileAccess.READ)
    if not input:
        return false
    while input.get_position() + 8 <= input.get_length():
        var chunk := input.get_32()
        var size := input.get_32()
        if size > input.get_length() - input.get_position():
            return false
        if chunk != 7:
            input.seek(input.get_position() + size)
            continue
        if size == 0 or size % 144 or size > 144 * 65536:
            return false
        var names := {}
        for i in range(size / 144):
            var record := input.get_buffer(144)
            var end := record.find(0)
            if end <= 0 or end >= 128:
                return false
            var name := record.slice(0, end).get_string_from_ascii().replace("\\", "/").to_lower()
            if name == "level_lods" or names.has(name):
                continue
            for part in name.split("/"):
                if part.is_empty() or part in [".", ".."] or not part.is_valid_filename():
                    return false
            names[name] = true
            for ext in [".dds", ".thm"]:
                var key: String = "textures/" + name + ext
                var local: String = "levels/" + level + "/" + name + ext
                var entry: String = local if db.has_file(local) else key
                if not db.has_file(entry):
                    print("Missing ", key)
                    continue
                var file := dest.path_join(key)
                if FileAccess.file_exists(file):
                    if FileAccess.get_file_as_bytes(file) != db.read_file(entry, 256 << 20):
                        return false
                    continue
                if DirAccess.make_dir_recursive_absolute(file.get_base_dir()) != OK:
                    return false
                var bytes: PackedByteArray = db.read_file(entry, 256 << 20)
                var output := FileAccess.open(file, FileAccess.WRITE)
                if bytes.is_empty() or not output or not output.store_buffer(bytes):
                    return false
                output.close()
        print("Textures ", names.size())
        return true
    return false
