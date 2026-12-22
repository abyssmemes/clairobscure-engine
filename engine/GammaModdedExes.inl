// Lua functions the active GAMMA profile takes from Modded Exes (Monolith).
// Included in xrServerEntities/script_ini_file_script.cpp.

// Monolith returns its build date. Scripts compare it with the date a feature
// appeared, so report the audited Monolith revision this API is matched to
// (4770d972, 8 July 2025, the version recorded in the installed GAMMA log).
static int GammaModdedExesVersion() { return 20250708; }

static void GammaRegisterModdedExes(lua_State* L)
{
    if (!FS.path_exist("$gre_gamma$")) return;
    luabind::module(L)[
        luabind::def("get_modded_exes_version", &GammaModdedExesVersion)
    ];
}
