#include "stdafx.h"
#pragma hdrstop
#include "GammaWorld.h"

namespace GammaWorld
{
xr_vector<Location> locations;
Fvector shift = {0, 0, 0};
Fvector start = {0, 0, 0};
const Location* loading = nullptr;
bool land = false;

void open()
{
	close();
	string_path name;
	if (!FS.exist(name, "$level$", "world.ltx")) return;
	CInifile list(name, TRUE, TRUE, FALSE);
	u32 vertices = 0, triangles = 0, sectors = 1;
	for (const auto* section : list.sections())
	{
		LPCSTR s = section->Name.c_str();
		Location l;
		l.name = section->Name;
		l.land = !strncmp(s, "land_", 5);
		land |= l.land;
		l.offset = list.r_fvector3(s, "offset");
		l.bounds.min = list.r_fvector3(s, "bounds_min");
		l.bounds.max = list.r_fvector3(s, "bounds_max");
		l.bounds.min.add(l.offset);
		l.bounds.max.add(l.offset);
		const Fvector4 walk = list.r_fvector4(s, "walk");
		l.walk.min.set(walk.x + l.offset.x, walk.y + l.offset.z);
		l.walk.max.set(walk.z + l.offset.x, walk.w + l.offset.z);
		l.vertices = list.r_u32(s, "vertices");
		l.triangles = list.r_u32(s, "triangles");
		l.sectors = list.r_u32(s, "sectors");
		// Rooms below the ground stand apart, none of their sectors is the open air.
		l.room = !!list.line_exist(s, "above");
		l.outdoor = l.room ? u32(-1) : list.r_u32(s, "outdoor");
		if (l.room)
		{
			l.above = list.r_string(s, "above");
			l.door = list.r_fvector2(s, "door");
		}
		l.firstVertex = vertices;
		l.firstTriangle = triangles;
		l.firstSector = sectors;
		string_path cut;
		if (FS.exist(cut, "$level$", s, ".cut"))
		{
			IReader* r = FS.r_open(cut);
			l.visuals = r->r_u32();
			R_ASSERT2(r->r_u32() == l.triangles, s);
			l.hidden.resize(r->elapsed());
			r->r(l.hidden.data(), l.hidden.size());
			FS.r_close(r);
		}
		vertices += l.vertices;
		triangles += l.triangles;
		sectors += l.sectors - (l.room ? 0 : 1);
		locations.push_back(l);
	}
	Msg("* GRE world: %u locations, %u triangles, %u sectors", u32(locations.size()), triangles, sectors);
}

const xr_vector<Location>& places(LPCSTR level)
{
	// Things of different levels are asked about by turns, so every level is remembered.
	static xr_map<shared_str, xr_vector<Location>> all;
	const auto known = all.find(level);
	if (known != all.end()) return known->second;
	xr_vector<Location>& list = all[level];
	string_path inside, name;
	strconcat(sizeof(inside), inside, level, "\\", "world.ltx");
	if (!FS.exist(name, "$game_levels$", inside)) return list;
	CInifile file(name, TRUE, TRUE, FALSE);
	for (const auto* section : file.sections())
	{
		LPCSTR s = section->Name.c_str();
		if (!strncmp(s, "land_", 5)) continue;
		Location l;
		l.name = section->Name;
		l.offset = file.r_fvector3(s, "offset");
		const Fvector4 walk = file.r_fvector4(s, "walk");
		l.walk.min.set(walk.x + l.offset.x, walk.y + l.offset.z);
		l.walk.max.set(walk.z + l.offset.x, walk.w + l.offset.z);
		list.push_back(l);
	}
	return list;
}

int owner(LPCSTR level, u32 game_vertex)
{
	static xr_map<shared_str, xr_vector<u8>> all;
	const auto known = all.find(level);
	xr_vector<u8>& list = known != all.end() ? known->second : all[level];
	if (known == all.end())
	{
		string_path inside, name;
		strconcat(sizeof(inside), inside, level, "\\", "vertices.bin");
		if (FS.exist(name, "$game_levels$", inside))
		{
			IReader* r = FS.r_open(name);
			list.resize(r->length());
			r->r(list.data(), r->length());
			FS.r_close(r);
		}
	}
	return game_vertex < list.size() ? list[game_vertex] : -1;
}

Fvector2 onMap(const Fvector2& place)
{
	for (const auto& l : locations)
		if (l.room && place.x > l.bounds.min.x && place.x < l.bounds.max.x && place.y > l.bounds.min.z && place.y < l.bounds.max.z)
			return Fvector2().add(place, l.door);
	return place;
}

void close()
{
	locations.clear();
	land = false;
	shift.set(0, 0, 0);
}

LPCSTR path(string_path& result, const Location& location, LPCSTR file)
{
	strconcat(sizeof(result), result, location.name.c_str(), "\\", file);
	return result;
}

IReader* read(const Location& location, LPCSTR file)
{
	string_path inside, name;
	path(inside, location, file);
	return FS.exist(name, "$game_levels$", inside) ? FS.r_open(name) : nullptr;
}

bool texture(string_path& file, LPCSTR name)
{
	if (!active()) return false;
	if (FS.exist(file, "$game_levels$", name, ".dds")) return true;
	string_path inside;
	for (const auto& l : locations)
	{
		path(inside, l, name);
		if (FS.exist(file, "$game_levels$", inside, ".dds")) return true;
	}
	return false;
}

void rename(LPSTR textures, u32 size, const Location& location)
{
	string4096 result;
	result[0] = 0;
	const int count = _GetItemCount(textures);
	for (int i = 0; i < count; ++i)
	{
		string_path one;
		_GetItem(textures, i, one);
		if (i) xr_strcat(result, ",");
		if (!strchr(one, '\\') && (strstr(one, "lmap#") || strstr(one, "level_lods") || strstr(one, "build_details")))
		{
			xr_strcat(result, location.name.c_str());
			xr_strcat(result, "\\");
		}
		xr_strcat(result, one);
	}
	xr_strcpy(textures, size, result);
}
}
