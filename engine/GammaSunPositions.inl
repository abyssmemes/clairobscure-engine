// Atmospherics shares a single clock across weather cycles and WFX.
// Reload on every environment creation, including a second GRE Play session.
namespace GammaSunPositions {
    static Fvector2 hours[24];
    static bool active;

    static void load() {
        active = FS.path_exist("$gre_gamma$");
        if (!active) return;
        string_path path;
        CInifile positions(FS.update_path(path, "$game_config$", "environment\\sun_positions.ltx"), TRUE, TRUE, FALSE);
        for (unsigned h = 0; h < 24; ++h) {
            char section[16];
            xr_sprintf(section, "%02u:00:00", h);
            hours[h].set(positions.r_float(section, "sun_altitude"), positions.r_float(section, "sun_longitude"));
            R_ASSERT2(_valid(hours[h].x) && _valid(hours[h].y), section);
        }
        Msg("* GRE GAMMA sun: 24 hourly positions loaded");
    }
}

bool GammaApplySunPosition(float seconds, Fvector& dir) {
    if (!GammaSunPositions::active) return false;
    const float time = seconds / 3600.f;
    const float hour = floorf(time);
    const unsigned i = unsigned((int(hour) % 24 + 24) % 24);
    const Fvector2& a = GammaSunPositions::hours[i];
    const Fvector2& b = GammaSunPositions::hours[(i + 1) % 24];
    const float weight = time - hour;
    dir.setHP(deg2rad(a.x + (b.x - a.x) * weight), deg2rad(a.y + (b.y - a.y) * weight));
    return true;
}
