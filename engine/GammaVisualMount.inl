// Included inside LocatorAPI::_initialize. Paths come from the isolated GRE
// profile. AXR still owns archive decoding, file priority and all file reads.
// Full MO2 profile entries are mount instructions. Do not expose the
// installation as writable FS aliases. The marker points at the project.
if (!strncmp(id,"$gre_pack_",10)) {
    ProcessArchive(root);
    xr_delete(P);
    continue;
}
const bool gammaSettings = !xr_strcmp(id,"$gre_axr_settings$");
if (gammaSettings || !strncmp(id,"$gre_layer_",11)) {
    addon_base_path = P->m_Path;
    target_base_path = get_path("$fs_root$")->m_Path;
    target_base_path += "gamedata\\";
    m_Flags.set(flLoadingAddons, TRUE);
    bool loaded = true;
    if (gammaSettings) {
        // Only AXR's own engine switches and their includes, before MO2.
        xr_string dir=addon_base_path+"configs\\";
        for (const auto* item : {"advancedxray.ltx","mfs_team"}) {
            _finddata_t data;
            const intptr_t handle=_findfirst((dir+item).c_str(),&data);
            if (handle==-1) { loaded=false; break; }
            _findclose(handle);
            ProcessOne(dir.c_str(),&data,false);
        }
        // AXR shaders keep their own folder. See GammaShaderFamily.h.
        addon_base_path+="shaders\\";
        target_base_path+="shaders\\gre_axr\\";
        for (const auto* item : {"r3","shared"}) {
            _finddata_t data;
            const intptr_t handle=_findfirst((addon_base_path+item).c_str(),&data);
            if (handle==-1) { loaded=false; break; }
            _findclose(handle);
            ProcessOne(addon_base_path.c_str(),&data,false);
        }
        // The passes AXR adds name their own lookup textures. MO2 layers come
        // later and still replace any file of the same name.
        addon_base_path=P->m_Path;
        target_base_path=get_path("$fs_root$")->m_Path;
        target_base_path+="gamedata\\";
        dir=addon_base_path+"textures\\";
        _finddata_t data;
        const intptr_t handle=_findfirst((dir+"shaders").c_str(),&data);
        if (handle==-1) loaded=false;
        else { _findclose(handle); ProcessOne(dir.c_str(),&data,false); }
    } else loaded=Recurse(P->m_Path,false);
    m_Flags.set(flLoadingAddons, FALSE);
    addon_base_path = "";
    target_base_path = "";
    CHECK_OR_EXIT(loaded, "Missing GAMMA profile layer");
    xr_delete(P);
    continue;
}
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
