// Included inside LocatorAPI::_initialize. Paths come from the isolated GRE
// profile. AXR still owns archive decoding, file priority and all file reads.
if (!xr_strcmp(id, "$gre_visual_db$")) {
    gammaVisualMount = true;
    for (const auto* pack : {
        "textures\\textures.db0", "textures\\textures.db1", "textures\\textures.db2",
        "textures\\textures.db3", "textures\\textures.db4", "textures\\textures_detail.db0",
        "textures\\textures_concrete.db0", "textures\\textures_concrete.db1",
        "textures\\textures_metal.db0", "textures\\textures_metal.db1",
        "textures\\textures_stone.db0", "textures\\textures_sky.db0", "levels\\level_zaton.db0"
    }) {
        string_path fileName;
        strconcat(fileName, P->m_Path, pack);
        ProcessArchive(fileName);
    }
    gammaVisualMount = false;
} else
if (!strncmp(id, "$gre_visual_", 12)) {
    addon_base_path = P->m_Path;
    target_base_path = get_path("$fs_root$")->m_Path;
    target_base_path += "gamedata\\";
    m_Flags.set(flLoadingAddons, TRUE);
    gammaVisualMount = true;
    const bool loaded = Recurse(P->m_Path, false);
    gammaVisualMount = false;
    m_Flags.set(flLoadingAddons, FALSE);
    addon_base_path = "";
    target_base_path = "";
    CHECK_OR_EXIT(loaded, "Missing GRE visual layer");
    Msg("* GRE visual layer %s mounted", id);
} else
