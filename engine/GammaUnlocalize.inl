// Included in xrServerEntities/script_storage.cpp.
// Monolith's configs/unlocalizers/*.ltx lists file-level locals that other
// mods need. Rewrite only those declarations before compiling the script.
#include <map>
#include <set>
#include <string>
#include <vector>
namespace GammaUnlocalize {
typedef std::map<std::string, std::set<std::string>> Table;
static std::string lower(std::string s) { for (char& c : s) c = char(tolower((unsigned char)c)); return s; }
static std::string trimmed(const std::string& s)
{
    const size_t a = s.find_first_not_of(" \t\r\n");
    return a == std::string::npos ? "" : s.substr(a, s.find_last_not_of(" \t\r\n") - a + 1);
}
static const Table& table()
{
    static Table names;
    static bool loaded = false;
    if (loaded) return names;
    loaded = true;
    FS_FileSet files;
    FS.file_list(files, "$game_config$", FS_ListFiles, "unlocalizers\\*.ltx");
    for (const auto& file : files) {
        string_path path;
        FS.update_path(path, "$game_config$", file.name.c_str());
        CInifile config(path);
        for (const auto* section : config.sections())
            for (const auto& item : section->Data)
                names[lower(section->Name.c_str())].insert(item.first.c_str());
    }
    Msg("* GRE GAMMA unlocalizers: files=%u scripts=%u", u32(files.size()), u32(names.size()));
    return names;
}
static bool blank(char c) { return c == ' ' || c == '\t'; }
// Returns false when the script needs no change.
static bool apply(LPCSTR space, const char* text, size_t length, std::string& result)
{
    if (!space || !FS.path_exist("$gre_gamma$")) return false;
    const auto found = table().find(lower(space));
    if (found == table().end()) return false;
    const auto& names = found->second;
    u32 changed = 0;
    result.clear();
    for (size_t at = 0; at < length;) {
        size_t end = at;
        while (end < length && text[end] != '\n') ++end;
        std::string line(text + at, end - at);
        if (!line.empty() && line.back() == '\r') line.pop_back();
        // Column zero only: an indented local belongs to a nested block.
        if (line.size() > 6 && !line.compare(0, 5, "local") && blank(line[5])) {
            const std::string body = line.substr(line.find_first_not_of(" \t", 5) == std::string::npos ?
                line.size() : line.find_first_not_of(" \t", 5));
            if (!body.compare(0, 8, "function") && body.size() > 9 && blank(body[8])) {
                const size_t open = body.find('(');
                if (open != std::string::npos && names.count(trimmed(body.substr(8, open - 8)))) {
                    line = body;
                    ++changed;
                }
            } else {
                const size_t comment = body.find("--");
                const std::string code = body.substr(0, comment);
                const size_t equals = code.find('=');
                const std::string left = code.substr(0, equals);
                bool listed = false;
                for (size_t from = 0; from <= left.size();) {
                    const size_t comma = left.find(',', from);
                    listed |= names.count(trimmed(left.substr(from, comma == std::string::npos ? comma : comma - from))) != 0;
                    if (comma == std::string::npos) break;
                    from = comma + 1;
                }
                if (listed) {
                    line = equals == std::string::npos
                        ? code + " = nil " + (comment == std::string::npos ? "" : body.substr(comment)) : body;
                    ++changed;
                }
            }
        }
        // Keep every line so Lua errors still report the original numbers.
        result += line;
        if (end < length) result += '\n';
        at = end + 1;
    }
    if (changed) Msg("* GRE GAMMA unlocalized %s: %u declarations", space, changed);
    return changed != 0;
}
}
