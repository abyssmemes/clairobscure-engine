#pragma once
// GAMMA overrides the engine's shaders. AXR passes which GAMMA does not ship
// use AXR files from shaders\gre_axr, together with AXR's own headers.
// Compilation runs on one thread, as the skinning and MSAA state already does.
namespace GammaShaderFamily {
inline bool profile() { static const bool value = !!FS.path_exist("$gre_gamma$"); return value; }
inline bool& engine() { static bool value = false; return value; }
inline void own(string_path& path, LPCSTR name, LPCSTR ext)
{
    strconcat(sizeof(path), path, "gre_axr\\", ::Render->getShaderPath(), name, ext);
    FS.update_path(path, "$game_shaders$", path);
}
// Called with the regular path already resolved.
inline void locate(string_path& path, LPCSTR name, LPCSTR ext)
{
    engine() = false;
    if (!profile() || FS.exist(path)) return;
    string_path fallback;
    own(fallback, name, ext);
    if (!FS.exist(fallback)) return;
    xr_strcpy(path, fallback);
    engine() = true;
}
inline IReader* include(LPCSTR name)
{
    if (!engine()) return nullptr;
    string_path path;
    own(path, name, "");
    if (FS.exist(path)) return FS.r_open(path);
    strconcat(sizeof(path), path, "gre_axr\\", name);
    FS.update_path(path, "$game_shaders$", path);
    return FS.exist(path) ? FS.r_open(path) : nullptr;
}
// GRE_SHADER_SURVEY lists every shader that fails in one run. A stub keeps
// the process alive. The check script still rejects such a run.
inline bool survey(HRESULT& result, LPCSTR name, LPCSTR ext, string_path& path)
{
    static const bool active = GetEnvironmentVariableA("GRE_SHADER_SURVEY", nullptr, 0) != 0;
    if (!active || SUCCEEDED(result)) return false;
    Msg("! GRE shader failed: %s%s", name, ext);
    strconcat(sizeof(path), path, ::Render->getShaderPath(), "stub_default", ext);
    FS.update_path(path, "$game_shaders$", path);
    return true;
}
// Scripts for passes the engine creates by name. Other AXR scripts must not
// replace a GAMMA material that has the same name in shaders.xr.
inline bool script(LPCSTR file)
{
    for (LPCSTR name : {"effects_lensflare.s", "effects_rain_screen_space.s", "effects_snow.s", "raindrops.s",
             "ssfx_dumb.s", "effects_dlaa.s", "effects_dlaa_msaa.s", "editor_ai_node.s"})
        if (!stricmp(file, name)) return true;
    return false;
}
}
