#include "stdafx.h"
#pragma hdrstop
#include "GammaTables.h"
#include <map>
#include <string>

namespace GammaTables
{
u32 version = 0;
static std::map<std::string, std::string> sent;
static std::map<std::string, std::map<std::pair<std::string, std::string>, std::string>> over;
static std::string set_name;
static xrCriticalSection guard;

void put(LPCSTR name, LPCSTR text)
{
	xrCriticalSectionGuard lock(guard);
	if (text && *text) sent[name] = text;
	else sent.erase(name);
	++version;
}

void set(LPCSTR name, LPCSTR section, LPCSTR key, LPCSTR value)
{
	xrCriticalSectionGuard lock(guard);
	if (value && *value) over[name][{section, key}] = value;
	else over[name].erase({section, key});
	++version;
}

void look(LPCSTR name)
{
	xrCriticalSectionGuard lock(guard);
	set_name = name ? name : "";
	++version;
}

static CInifile* read(LPCSTR name)
{
	{
		if (const auto it = sent.find(name); it != sent.end())
		{
			IReader text((void*)it->second.data(), int(it->second.size()));
			return xr_new<CInifile>(&text);
		}
	}
	string_path file, path;
	if (!set_name.empty())
	{
		xr_sprintf(file, "clair\\looks\\%s\\%s.ltx", set_name.c_str(), name);
		if (FS.exist(path, "$game_config$", file)) return xr_new<CInifile>(path);
	}
	xr_sprintf(file, "gamma_ray\\%s.ltx", name);
	FS.update_path(path, "$game_config$", file);
	return FS.exist(path) ? xr_new<CInifile>(path) : nullptr;
}

CInifile* open(LPCSTR name)
{
	xrCriticalSectionGuard lock(guard);
	CInifile* ini = read(name);
	if (!ini) return nullptr;
	for (const auto& [where, value] : over[name])
		if (ini->section_exist(where.first.c_str()))
			for (auto& item : ini->r_section(where.first.c_str()).Data)
				if (item.first == where.second.c_str()) item.second = value.c_str();
	return ini;
}
}
