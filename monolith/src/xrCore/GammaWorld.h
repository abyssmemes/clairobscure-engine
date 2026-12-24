#pragma once
// One seamless world made of the ordinary locations. levels\<level>\world.ltx lists them with their
// places; the files of each location are read from its own folder and stay as they are.
namespace GammaWorld
{
struct Location
{
	shared_str name;
	Fvector offset; // where the location stands
	Fbox bounds; // of everything solid, in world coordinates
	Fbox2 walk; // where people go, in world coordinates
	u32 vertices, triangles, sectors, outdoor;
	u32 firstVertex, firstTriangle, firstSector;
	bool land; // a piece of the land between locations
	bool room = false; // a laboratory far from the rest, entered through a door
	shared_str above; // the location with the door of the room
	Fvector2 door = {0, 0}; // from the place in the room to the place near its door above
	xr_vector<u8> hidden; // a bit for each visual and each triangle that is not part of the world
	u32 visuals = 0;

	bool visual(u32 own) const { return own >= visuals || !(hidden[own >> 3] >> (own & 7) & 1); }
	bool triangle(u32 own) const
	{
		return !visuals || !(hidden[((visuals + 7) >> 3) + (own >> 3)] >> (own & 7) & 1);
	}

	// The open air of all locations is sector 0.
	u32 sector(u32 own) const
	{
		return own == outdoor ? 0 : firstSector + own - (own > outdoor ? 1 : 0);
	}

	// Metres in plan from the place where people go.
	float distance(const Fvector& p) const
	{
		const float x = _max(_max(walk.min.x - p.x, p.x - walk.max.x), 0.f);
		const float z = _max(_max(walk.min.y - p.z, p.z - walk.max.y), 0.f);
		return _sqrt(x * x + z * z);
	}
};

XRCORE_API extern xr_vector<Location> locations; // empty in an ordinary level
XRCORE_API extern Fvector shift; // place of the location being loaded, zero otherwise
XRCORE_API extern const Location* loading; // whose visuals are being read
XRCORE_API extern bool land; // the land is there
XRCORE_API extern Fvector start; // where the player appears

XRCORE_API void open(); // call once the level folder is known
XRCORE_API void close();
XRCORE_API const xr_vector<Location>& places(LPCSTR level); // of a level that may not be loaded: only names and places
XRCORE_API int owner(LPCSTR level, u32 game_vertex); // number of the old location of a game vertex, -1 if the level is not a joined one
XRCORE_API Fvector2 onMap(const Fvector2& place); // a room is shown where its door is
inline bool active() { return !locations.empty(); }

XRCORE_API IReader* read(const Location& location, LPCSTR file); // null without such a file
XRCORE_API LPCSTR path(string_path& result, const Location& location, LPCSTR file); // inside $game_levels$
XRCORE_API bool texture(string_path& file, LPCSTR name); // textures of the locations
XRCORE_API void rename(LPSTR textures, u32 size, const Location& location); // names that repeat get a folder

// Calls f(reader) for the file of the level, or of every location with its shift set.
template <typename F>
void each(LPCSTR file, F f)
{
	if (!active())
	{
		string_path name;
		if (!FS.exist(name, "$level$", file)) return;
		IReader* r = FS.r_open(name);
		f(*r);
		FS.r_close(r);
		return;
	}
	for (const auto& l : locations)
	{
		IReader* r = read(l, file);
		if (!r) continue;
		shift = l.offset;
		f(*r);
		FS.r_close(r);
	}
	shift.set(0, 0, 0);
}
}
