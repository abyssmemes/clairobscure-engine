// Included in xrServerEntities/specific_character.cpp for xrGame. Monolith's
// rank and reputation ranges, and the Lua callbacks GAMMA uses to change a
// character profile and its dialogs before the first use.
#include "ai_space.h"
#include "script_engine.h"
#include "pch_script.h"

static void GammaReadRange(CUIXml& xml, LPCSTR tag, int none, SSpecificCharacterData::GammaRange& range, int& single, const shared_str& id)
{
    const int from = xml.ReadAttribInt(tag, 0, "min", none), to = xml.ReadAttribInt(tag, 0, "max", none);
    if (from != none && to != none) {
        // A range has no single value to compare with a requested one.
        range.min = _min(from, to);
        range.max = _max(from, to);
        single = none;
        return;
    }
    single = xml.ReadInt(tag, 0, none);
    if (single == none) Debug.fatal(DEBUG_INFO, "'%s' field not fulfiled for specific character %s", tag, *id);
    range.min = range.max = single;
}
static LPCSTR GammaText(const luabind::object& table, LPCSTR key)
{
    const luabind::object value = table[key];
    return value.type() == LUA_TSTRING ? luabind::object_cast<LPCSTR>(value) : "";
}
static bool GammaCallback(LPCSTR name, luabind::functor<luabind::object>& callback)
{
    return FS.path_exist("$gre_gamma$") && ai().script_engine().functor(name, callback);
}
static void GammaCharacterDialogs(const shared_str& id, DIALOG_ID_VECTOR& dialogs)
{
    luabind::functor<luabind::object> callback;
    if (!GammaCallback("_G.CSpecificCharacterDialogList", callback)) return;
    luabind::object list = luabind::newtable(ai().script_engine().lua());
    int n = 0;
    for (const shared_str& dialog : dialogs) list[++n] = dialog.c_str();
    const luabind::object result = callback(id.c_str(), list);
    if (result.type() != LUA_TTABLE) return;
    dialogs.clear();
    for (luabind::object::iterator i = result.begin(); i != result.end(); ++i) {
        const luabind::object dialog = *i;
        if (dialog.type() == LUA_TSTRING) dialogs.push_back(luabind::object_cast<LPCSTR>(dialog));
    }
}
static void GammaCharacterInit(const shared_str& id, SSpecificCharacterData& data)
{
    luabind::functor<luabind::object> callback;
    if (!GammaCallback("_G.CSpecificCharacterInit", callback)) return;
    luabind::object t = luabind::newtable(ai().script_engine().lua());
    const auto text = [](const shared_str& s) { return s.size() ? s.c_str() : ""; };
    t["name"] = data.m_sGameName.c_str();
    t["bio"] = text(data.m_sBioText);
    t["community"] = text(data.m_Community.id());
    t["icon"] = text(data.m_icon_name);
    if (data.m_StartDialog.size()) t["start_dialog"] = data.m_StartDialog.c_str();
    t["panic_threshold"] = data.m_fPanic_threshold;
    t["hit_probability_factor"] = data.m_fHitProbabilityFactor;
    t["crouch_type"] = data.m_crouch_type;
    t["mechanic_mode"] = data.m_upgrade_mechanic;
    t["critical_wound_weights"] = data.m_critical_wound_weights.c_str();
    t["supplies"] = data.m_sSupplySpawn.c_str();
    t["visual"] = data.m_sVisual.c_str();
    t["npc_config"] = data.m_sNpcConfigSect.c_str();
    t["snd_config"] = data.m_sound_voice_prefix.c_str();
    t["terrain_sect"] = text(data.m_terrain_sect);
    t["rank_min"] = data.gammaRank.min;
    t["rank_max"] = data.gammaRank.max;
    t["reputation_min"] = data.gammaReputation.min;
    t["reputation_max"] = data.gammaReputation.max;
    t["money_min"] = data.money_def.min_money;
    t["money_max"] = data.money_def.max_money;
    t["money_infinitive"] = data.money_def.inf_money;
    const luabind::object r = callback(id.c_str(), t);
    if (r.type() != LUA_TTABLE) return;

    data.m_sGameName = GammaText(r, "name");
    data.m_sBioText = CStringTable().translate(GammaText(r, "bio"));
    data.m_Community.set(GammaText(r, "community"));
    if (data.m_Community.index() == NO_COMMUNITY_INDEX)
        Debug.fatal(DEBUG_INFO, "wrong 'community' '%s' in specific character %s", GammaText(r, "community"), *id);
    data.m_icon_name = GammaText(r, "icon");
    const LPCSTR start = GammaText(r, "start_dialog");
    data.m_StartDialog = *start ? start : nullptr;
    data.m_fPanic_threshold = luabind::object_cast<float>(r["panic_threshold"]);
    data.m_fHitProbabilityFactor = luabind::object_cast<float>(r["hit_probability_factor"]);
    data.m_crouch_type = luabind::object_cast<int>(r["crouch_type"]);
    data.m_upgrade_mechanic = luabind::object_cast<bool>(r["mechanic_mode"]);
    data.m_critical_wound_weights = GammaText(r, "critical_wound_weights");
    data.m_sVisual = GammaText(r, "visual");
    data.m_sNpcConfigSect = GammaText(r, "npc_config");
    data.m_sound_voice_prefix = GammaText(r, "snd_config");
    data.m_terrain_sect = GammaText(r, "terrain_sect");
    data.m_sSupplySpawn = GammaText(r, "supplies");
    for (xr_string::size_type at = data.m_sSupplySpawn.find("\\n"); at != xr_string::npos; at = data.m_sSupplySpawn.find("\\n", at + 1))
        data.m_sSupplySpawn.replace(at, 2, "\n");
    const auto range = [&r](LPCSTR from, LPCSTR to, SSpecificCharacterData::GammaRange& out, int& single) {
        const int a = luabind::object_cast<int>(r[from]), b = luabind::object_cast<int>(r[to]);
        // Keep the single value unless the script changed the range.
        if (out.min == _min(a, b) && out.max == _max(a, b)) return;
        out.min = _min(a, b);
        out.max = _max(a, b);
        if (a == b) single = a;
    };
    range("rank_min", "rank_max", data.gammaRank, data.m_Rank);
    range("reputation_min", "reputation_max", data.gammaReputation, data.m_Reputation);
    const int low = luabind::object_cast<int>(r["money_min"]), high = luabind::object_cast<int>(r["money_max"]);
    data.money_def.min_money = _max(0, _min(low, high));
    data.money_def.max_money = _max(0, _max(low, high));
    data.money_def.inf_money = luabind::object_cast<bool>(r["money_infinitive"]);
}
