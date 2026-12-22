// Included in xrGame/console_registrator_script.cpp. Matches Monolith: an
// unknown or unbounded command returns an empty table.
static luabind::object GammaConsoleBounds(CConsole* console, LPCSTR name)
{
    luabind::object result = luabind::newtable(ai().script_engine().lua());
    IConsole_Command* command = console->GetCommand(name);
    if (!command) return result;
    if (auto* value = smart_cast<CCC_Float*>(command)) {
        float low, high;
        value->GetBounds(low, high);
        result["min"] = low;
        result["max"] = high;
    } else if (auto* number = smart_cast<CCC_Integer*>(command)) {
        int low, high;
        number->GetBounds(low, high);
        result["min"] = low;
        result["max"] = high;
    }
    return result;
}
