// The layer flag is scoped to synchronous VFS enumeration on this thread.
// No Anomaly scripts, spawns, graph, collision, configs or binaries.
static thread_local bool gammaVisualMount = false;
static bool GammaVisualAsset(xr_string name)
{
    std::replace(name.begin(), name.end(), '/', '\\');
    xr_strlwr(name.data());
    if (name.empty() || name.find(':') != xr_string::npos || name.find("..") != xr_string::npos)
        return false;
    if (name == "levels\\zaton\\build_details.dds" || name == "levels\\zaton\\level.details")
        return true;
    const auto dot = name.rfind('.');
    if (dot == xr_string::npos) return false;
    const auto ext = name.substr(dot);
    if (name.find("meshes\\anomaly_weapons\\") == 0)
        return ext == ".ogf" || ext == ".omf";
    if (name.find("levels\\zaton\\terrain\\") == 0 && ext == ".dds") return true;
    if (name.find("textures\\") != 0 || (ext != ".dds" && ext != ".thm" && ext != ".seq"))
        return false;
    for (const auto* dir : {"terrain", "detail", "grnd", "trees", "tree", "lfo", "prop",
        "briks", "mtl", "wood", "stone", "crete", "sky", "fx", "anamflares", "lights",
        "wpn\\wpn_spas12"})
        if (name.find(xr_string("textures\\") + dir + "\\") == 0) return true;
    return false;
}
