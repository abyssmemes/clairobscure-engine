#include "stdafx.h"
#include "GammaPack.h"
#include "../xrCore/rt_compressor.h"
#include <atomic>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <vector>

// Settings, scripts and shaders always go into the game. Models, textures and sounds go when something that is taken names
// them. Names are looked for as any text that matches a file, in settings and inside of models alike, so a new kind of file needs
// no rule of its own. A name that a script puts together ("wpn\\" .. kind) takes everything that begins so.
namespace {
namespace fs = std::filesystem;
using std::string;
using std::string_view;

struct Entry { string name; u32 size = 0, packed = 0; bool own = false; };
std::vector<Entry> all;
std::unordered_map<string, std::vector<u32>> stems; // without the ending
std::vector<std::pair<string, u32>> sorted; // models, textures and sounds in order, for the beginnings
std::unordered_set<string> folders; // first folders of these files
bool lean = false; // a game of its own
const char* const heavy[] = {"textures\\", "meshes\\", "sounds\\", "anims\\"};

string value(const char* name) { char text[1024]{}; GetEnvironmentVariableA(name, text, sizeof(text)); return text; }
bool begins(string_view s, string_view with) { return s.substr(0, with.size()) == with; }
bool ends(string_view s, string_view with) { return s.size() >= with.size() && s.substr(s.size() - with.size()) == with; }
string_view stem(string_view s)
{
	const auto dot = s.rfind('.'), slash = s.rfind('\\');
	return dot == s.npos || (slash != s.npos && dot < slash) ? s : s.substr(0, dot);
}
// Mods leave folders of their installers in gamedata, the engine never looks there
bool strange(string_view s)
{
	const auto at = s.find('\\');
	if (at == s.npos) return false;
	for (auto* k : {"ai", "anims", "configs", "levels", "materials", "meshes", "particles", "scripts", "shaders", "sounds", "spawns", "textures"}) if (s.substr(0, at) == k) return false;
	return true;
}
bool isHeavy(string_view s) { for (auto* h : heavy) if (begins(s, h)) return true; return false; }

// What can name other files
bool speaks(const Entry& e)
{
	const string_view s = e.name;
	for (auto* end : {".ltx", ".xml", ".script", ".ogf", ".thm", ".seq", ".xr", ".spawn", ".ps", ".vs", ".s", ".h", ".txt", ".cfg", ".json", ".pe", ".pg", ".dm", ".scene"}) if (ends(s, end)) return true;
	return begins(s, "levels\\") && (ends(s, "\\level") || ends(s, "level.details") || ends(s, "level.ps_static") || ends(s, "level.snd_static"));
}
// A path is made of these. A space may be a part of a name, so both ways are tried
const struct Letters
{
	bool is[256]{};
	Letters() { for (int c = 1; c < 128; ++c) is[c] = isalnum(c) || strchr("_-\\/.#$~+!()&'@", c); }
} letters;

// Every name is looked for once in the whole game
struct Seen
{
	struct Part { std::mutex lock; std::unordered_set<string> names; } parts[64];
	bool first(const string& s) { auto& p = parts[std::hash<string>()(s) % 64]; std::lock_guard<std::mutex> g(p.lock); return p.names.insert(s).second; }
} everywhere, ofAuthor;

// Shaders of the library shaders.xr
std::unordered_set<string> drawn;
void shaders()
{
	IReader* r = FS.r_open("$game_data$", "shaders.xr");
	if (!r) return;
	const char *p = static_cast<const char*>(r->pointer()), *end = p + r->length();
	for (const char* from = p; p < end; ++p) if (!*p) { if (p - from > 4 && p - from < 100) { string s(from, p); xr_strlwr(s.data()); drawn.insert(std::move(s)); } from = p + 1; }
	FS.r_close(r);
}

struct Found { std::vector<u32> files; std::vector<string> missing; };

void look(string t, bool own, Found& out, bool guess = true)
{
	if (const auto at = t.find("gamedata\\"); at != t.npos) t.erase(0, at + 9);
	while (!t.empty() && strchr("\\.' (", t.front())) t.erase(0, 1);
	const bool open = !t.empty() && t.back() == '\\';
	while (!t.empty() && strchr(".' )", t.back())) t.pop_back();
	if (t.size() < 3 || t.size() > 200) return;
	const auto slash = t.find('\\');
	string bare(stem(t));
	const auto ending = string_view(t).substr(bare.size());
	const bool known = ending == ".ogf" || ending == ".dds" || ending == ".ogg" || ending == ".omf" || ending == ".thm" || ending == ".anm" || ending == ".seq" || ending == ".ogm" || ending == ".tga" || ending == ".anms";
	if (!known) bare = t;
	bool any = false;
	auto take = [&](const string& s) { if (const auto it = stems.find(s); it != stems.end()) { any = true; out.files.insert(out.files.end(), it->second.begin(), it->second.end()); } };
	auto beginning = [&](const string& s, bool parts)
	{
		for (auto it = std::lower_bound(sorted.begin(), sorted.end(), std::make_pair(s, 0u)); it != sorted.end() && begins(it->first, s); ++it)
		{
			if (parts && it->first.size() > s.size() && !strchr("_#.0123456789", it->first[s.size()])) continue;
			any = true;
			out.files.push_back(it->second);
		}
	};
	take(bare);
	if (ends(t, ".ltx")) take("configs\\" + string(stem(t)));
	for (auto* h : heavy)
	{
		const string full = h + bare;
		take(full);
		// name_bump, name#, name_mask, name1, name2: companions that the engine finds by itself
		if (slash != t.npos && !open) beginning(full, true);
	}
	if (any || slash == t.npos) return;
	const string first = t.substr(0, slash + 1);
	if (!guess || (!folders.count(first) && !isHeavy(t))) return;
	for (auto* h : heavy) if (t.size() > slash + 2 || open) beginning(isHeavy(t) ? t : h + t, false);
	// "effects\\sun" may be a shader: effects_sun.s
	string shader = t;
	std::replace(shader.begin(), shader.end(), '\\', '_');
	if (stems.count("shaders\\r3\\" + shader) || drawn.count(t)) return;
	if (!any && own && !open && t.find('$') == t.npos && t.find(' ') == t.npos && t.find("\\\\") == t.npos) out.missing.push_back(t);
}

void read(const Entry& e, const unsigned char* p, size_t n, Found& out)
{
	const bool engine = ends(e.name, ".exe");
	const bool words = ends(e.name, ".ltx") || ends(e.name, ".script") || ends(e.name, ".xml");
	const bool lua = ends(e.name, ".script"), binary = engine || ends(e.name, ".ogf") || ends(e.name, ".scene") || begins(e.name, "levels\\");
	string token;
	std::unordered_set<string> seen;
	auto put = [&](const string& s) { if (s.size() < 3 || !seen.insert(s).second) return;
		if (e.own ? ofAuthor.first(e.name + s) : everywhere.first(s)) look(s, e.own, out, !engine); };
	auto flush = [&]
	{
		// The numbers of a model look like short words
		if (token.size() > (binary ? 5 : 2))
		{
			string t;
			for (char c : token) { c = c == '/' ? '\\' : char(tolower((unsigned char)c)); if (c == '\\' && !t.empty() && t.back() == '\\') continue; t += c; }
			while (!t.empty() && t.back() == ' ') t.pop_back();
			while (!t.empty() && t.front() == ' ') t.erase(0, 1);
			if (t.find(' ') != t.npos)
			{
				if (t.size() < 120 && everywhere.first(t)) look(t, false, out, !engine);
				size_t from = 0;
				while (from < t.size()) { auto to = t.find(' ', from); if (to == t.npos) to = t.size(); put(t.substr(from, to - from)); from = to + 1; }
			}
			else put(t);
		}
		token.clear();
	};
	for (size_t i = 0; i < n; ++i)
	{
		const auto c = p[i];
		if (token.empty() && !letters.is[c] && c != ';') continue;
		// A remark names nothing
		if (words && ((c == ';' && !lua) || (lua && c == '-' && i + 1 < n && p[i + 1] == '-')) && !ends(e.name, ".xml")) { flush(); while (i < n && p[i] != '\n') ++i; continue; }
		// "barrel =" in a list tells about a barrel if there is one, it does not ask for it
		if (lean && c == '=' && ends(e.name, ".ltx")) { size_t k = i + 1; while (k < n && (p[k] == ' ' || p[k] == '\t')) ++k; if (k >= n || p[k] == '\r' || p[k] == '\n') { token.clear(); continue; } }
		// A level writes "shader/texture"
		if (binary && c == '/') { flush(); continue; }
		if (letters.is[c] || (c == ' ' && !token.empty())) { token += char(c); if (token.size() > 400) flush(); }
		else flush();
	}
	flush();
}
void read(const Entry& e, Found& out)
{
	IReader* r = FS.r_open("$game_data$", e.name.c_str());
	if (!r) return;
	read(e, static_cast<const unsigned char*>(r->pointer()), r->length(), out);
	// #include "name.ltx" is counted from the folder of the file itself
	if (ends(e.name, ".ltx"))
	{
		const string_view text(static_cast<const char*>(r->pointer()), r->length());
		const string folder = e.name.substr(0, e.name.rfind('\\') + 1);
		for (size_t at = 0; (at = text.find("#include", at)) != text.npos;)
		{
			at += 8;
			const auto from = text.find('"', at), to = from == text.npos ? from : text.find('"', from + 1);
			if (to == text.npos || text.substr(at, to - at).find('\n') != text.npos) continue;
			string t(text.substr(from + 1, to - from - 1));
			for (char& c : t) c = c == '/' ? '\\' : char(tolower((unsigned char)c));
			if (const auto it = stems.find(folder + string(stem(t))); it != stems.end()) out.files.insert(out.files.end(), it->second.begin(), it->second.end());
		}
	}
	FS.r_close(r);
}
// The program names some files by itself: drops of rain, noise, hands
void engine(Found& out)
{
	char path[MAX_PATH]{};
	GetModuleFileNameA(nullptr, path, MAX_PATH);
	std::ifstream in(path, std::ios::binary);
	const string text((std::istreambuf_iterator<char>(in)), {});
	Entry e;
	e.name = "engine.exe";
	read(e, reinterpret_cast<const unsigned char*>(text.data()), text.size(), out);
}

template <class Work> void each(size_t count, Work work)
{
	const unsigned n = std::max(1u, std::min(6u, std::thread::hardware_concurrency() / 2));
	std::atomic<size_t> next{0};
	std::vector<std::thread> crew;
	for (unsigned k = 0; k < n; ++k) crew.emplace_back([&] { SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL); for (size_t i; (i = next++) < count;) work(i); });
	for (auto& t : crew) t.join();
}

fs::path place;
void tell(int percent, const string& what) { std::ofstream(place / "progress.txt", std::ios::trunc) << percent << ' ' << what; }

// The archive that the engine reads: 666 - where it belongs, 0 - files, 1 - their list
class Archive
{
	std::ofstream out;
	int number = 0;
	u64 at = 0, body = 0;
	struct Row { string name; u32 real, packed, crc, ptr; };
	std::vector<Row> rows;
	void put(const void* d, size_t n) { out.write(static_cast<const char*>(d), n); at += n; }
	void word(u32 v) { put(&v, 4); }
	void open()
	{
		out.open(place / "db" / ("data" + std::to_string(number++) + ".db"), std::ios::binary | std::ios::trunc);
		at = 0;
		const string head = "[header]\r\nauto_load = true\r\nentry_point = gamedata\r\n";
		word(666); word(u32(head.size())); put(head.data(), head.size());
		word(0);
		body = at;
		word(0);
	}
public:
	u64 total = 0;
	bool good = true;
	// A smaller game leaves no archives of the bigger one
	void clean() { std::error_code ec; for (int i = number; fs::remove(place / "db" / ("data" + std::to_string(i) + ".db"), ec); ++i); }
	void close()
	{
		if (!out.is_open()) return;
		const u32 size = u32(at - body - 4);
		string list;
		for (auto& r : rows)
		{
			const u16 n = u16(r.name.size() + 16);
			list.append(reinterpret_cast<const char*>(&n), 2);
			for (u32 v : {r.real, r.packed, r.crc}) list.append(reinterpret_cast<const char*>(&v), 4);
			list += r.name;
			list.append(reinterpret_cast<const char*>(&r.ptr), 4);
		}
		word(1); word(u32(list.size())); put(list.data(), list.size());
		out.seekp(body);
		out.write(reinterpret_cast<const char*>(&size), 4);
		total += at;
		out.close();
		good = good && !out.fail();
		rows.clear();
	}
	void add(const string& name, u32 real, const std::vector<u8>& data, u32 crc)
	{
		if (out.is_open() && at + data.size() > 1900000000ull) close();
		if (!out.is_open()) open();
		rows.push_back({name, real, u32(data.size()), crc, u32(at)});
		put(data.data(), data.size());
	}
};
}

bool GammaPack::run()
{
	const string target = value("GRE_PACK");
	if (target.empty()) return false;
	std::error_code ec;
	place = target;
	fs::create_directories(place / "db", ec);
	const bool check = !value("GRE_PACK_CHECK").empty();
	lean = !value("GRE_PACK_LEAN").empty();
	string own = value("GRE_PACK_OWN"), levels = value("GRE_PACK_LEVELS");
	xr_strlwr(own.data());
	if (!own.empty() && own.back() != '\\') own += '\\';
	std::unordered_set<string> kept;
	for (size_t from = 0; from < levels.size();) { auto to = levels.find(',', from); if (to == levels.npos) to = levels.size(); kept.insert(levels.substr(from, to - from)); from = to + 1; }
	tell(0, "files");
	u64 whole = 0;
	{
		FS_FileSet set;
		FS.file_list(set, "$game_data$", FS_ListFiles);
		string_path base;
		FS.update_path(base, "$game_data$", "");
		all.reserve(set.size());
		for (auto& f : set)
		{
			Entry e;
			e.name = f.name.c_str();
			const auto* file = FS.exist((string(base) + e.name).c_str());
			if (!file) continue;
			e.size = file->size_real;
			// Pictures on the disk get about a third smaller
			e.packed = file->vfs != u32(-1) ? file->size_compressed : ends(e.name, ".dds") ? e.size / 10 * 7 : e.size;
			e.own = !own.empty() && file->real && begins(file->real, own);
			whole += e.size;
			if (!e.own && strange(e.name)) continue;
			all.push_back(std::move(e));
		}
	}
	std::vector<char> taken(all.size(), 0);
	std::vector<u32> wave;
	auto keep = [&](u32 i) { if (!taken[i]) { taken[i] = 1; wave.push_back(i); } };
	auto level = [&](string_view s) { const auto end = s.find('\\', 7); return string(end == s.npos ? s.substr(7) : s.substr(7, end - 7)); };
	std::unordered_set<string> gone;
	for (u32 i = 0; i < all.size(); ++i)
	{
		const string_view s = all[i].name;
		if (begins(s, "levels\\") && !kept.empty() && !kept.count(level(s))) { gone.insert(level(s)); continue; }
		stems[string(stem(s))].push_back(i);
		if (!isHeavy(s)) continue;
		sorted.emplace_back(string(s), i);
		const auto a = s.find('\\'), b = s.find('\\', a + 1);
		if (b != s.npos) folders.insert(string(s.substr(a + 1, b - a)));
	}
	std::sort(sorted.begin(), sorted.end());
	std::vector<std::pair<string, string>> missing;
	xrCriticalSection guard;
	std::ofstream why;
	if (!value("GRE_PACK_WHY").empty()) why.open(place / "why.txt", std::ios::trunc);
	shaders();
	auto follow = [&](bool deeper)
	{
		size_t done = 0;
		while (!wave.empty())
		{
			std::vector<u32> now;
			now.swap(wave);
			std::vector<Found> found(now.size());
			each(now.size(), [&](size_t k) { if (speaks(all[now[k]])) read(all[now[k]], found[k]); });
			for (size_t k = 0; k < now.size(); ++k)
			{
				for (auto& m : found[k].missing) missing.emplace_back(all[now[k]].name, m);
				if (deeper) for (u32 i : found[k].files) { if (why.is_open() && !taken[i]) why << all[i].name << '\t' << all[now[k]].name << '\n'; keep(i); }
			}
			done += now.size();
			tell(std::min(30, 5 + int(done * 25 / all.size())), "references");
		}
	};
	if (check) { for (u32 i = 0; i < all.size(); ++i) if (all[i].own) keep(i); }
	else for (u32 i = 0; i < all.size(); ++i)
	{
		const string_view s = all[i].name;
		if (begins(s, "levels\\") && !kept.empty() && !kept.count(level(s))) continue;
		// Settings of a model go with the model
		if (lean && !all[i].own && begins(s, "configs\\models\\")) continue;
		if (all[i].own || !isHeavy(s)) keep(i);
		// The engine and its shaders ask for these by names of their own
		else if ((!lean && begins(s, "textures\\ui\\")) || begins(s, "textures\\internal\\") || begins(s, "textures\\shaders\\") || std::count(s.begin(), s.end(), '\\') == 1) keep(i);
	}
	if (!check)
	{
		Found found;
		engine(found);
		for (u32 i : found.files) { if (why.is_open() && !taken[i]) why << all[i].name << "\tengine\n"; keep(i); }
	}
	follow(!check);
	{
		std::ofstream out(place / "missing.txt", std::ios::trunc);
		std::sort(missing.begin(), missing.end());
		missing.erase(std::unique(missing.begin(), missing.end()), missing.end());
		for (auto& [file, name] : missing) out << file << '\t' << name << '\n';
	}
	if (check) { tell(100, "done"); Msg("GRE pack: %u references lead nowhere", u32(missing.size())); return true; }
	std::vector<u32> order;
	u64 bytes = 0, needed = 0;
	for (u32 i = 0; i < all.size(); ++i) if (taken[i]) { order.push_back(i); bytes += all[i].size; needed += all[i].packed; }
	ULARGE_INTEGER room{};
	GetDiskFreeSpaceExW(place.c_str(), &room, nullptr, nullptr);
	std::unordered_map<string, std::pair<u32, u64>> kinds;
	for (u32 i : order) { auto& k = kinds[all[i].name.substr(0, all[i].name.find('\\'))]; ++k.first; k.second += all[i].packed; }
	for (auto& [k, v] : kinds) if (v.second > 1 << 20) Msg("GRE pack: %s %u files %u MB", k.c_str(), v.first, u32(v.second >> 20));
	Msg("GRE pack: %u of %u files, %u of %u MB, about %u MB packed", u32(order.size()), u32(all.size()), u32(bytes >> 20), u32(whole >> 20), u32(needed >> 20));
	FlushLog();
	if (room.QuadPart < needed + (2ull << 30)) { tell(-1, "Not enough room on the disk: " + std::to_string((needed >> 30) + 2) + " GB are needed"); return true; }
	Archive archive;
	u64 written = 0;
	constexpr size_t batch = 256;
	for (size_t from = 0; from < order.size();)
	{
		size_t to = from;
		u64 weight = 0;
		while (to < order.size() && to - from < batch && weight < 192ull << 20) weight += all[order[to++]].size;
		std::vector<std::vector<u8>> data(to - from);
		std::vector<u32> sums(to - from);
		each(to - from, [&](size_t k)
		{
			const auto& e = all[order[from + k]];
			IReader* r = FS.r_open("$game_data$", e.name.c_str());
			if (!r) return;
			const auto* p = static_cast<const u8*>(r->pointer());
			const u32 n = u32(r->length());
			sums[k] = crc32(p, n);
			// Sounds and films are packed by themselves already, the geometry of a level is read piece by piece
			if (n > 256 && !ends(e.name, ".ogg") && !ends(e.name, ".ogm") && !ends(e.name, ".geom") && !ends(e.name, ".geomx"))
			{
				data[k].resize(rtc_csize(n));
				const u32 packed = rtc_compress(data[k].data(), u32(data[k].size()), p, n);
				if (packed && packed < n - n / 10) data[k].resize(packed); else data[k].clear();
			}
			if (data[k].empty()) data[k].assign(p, p + n);
			FS.r_close(r);
		});
		for (size_t k = 0; k < data.size(); ++k) { archive.add(all[order[from + k]].name, all[order[from + k]].size, data[k], sums[k]); written += all[order[from + k]].size; }
		from = to;
		tell(30 + int(written * 69 / std::max<u64>(1, bytes)), "packing");
	}
	archive.close();
	archive.clean();
	if (!archive.good) { tell(-1, "The archives were not written"); return true; }
	{
		std::ofstream out(place / "levels.txt", std::ios::trunc);
		for (auto& g : gone) out << g << '\n';
	}
	Msg("GRE pack: %u MB written", u32(archive.total >> 20));
	FlushLog();
	tell(100, "done");
	return true;
}
