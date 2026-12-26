#pragma once
// Tables of our own technologies, configs\gamma_ray\<name>.ltx. The editor sends its text into the running game: such a
// table wins over the file, and everyone who has read it reads it again at the next frame.
namespace GammaTables
{
XRCORE_API extern u32 version;
XRCORE_API void put(LPCSTR name, LPCSTR text); // an empty text gives the file back
XRCORE_API void set(LPCSTR name, LPCSTR section, LPCSTR key, LPCSTR value); // one line over the table, an empty value gives it back
XRCORE_API void look(LPCSTR name); // the tables of configs\clair\looks\<name> instead of the usual ones, "" = the usual ones
XRCORE_API CInifile* open(LPCSTR name); // nullptr when there is no such table, else the caller deletes it

IC bool again(u32& seen)
{
	if (seen == version) return false;
	seen = version;
	return true;
}

struct File
{
	CInifile* ini;
	File(LPCSTR name) : ini(open(name)) {}
	~File() { xr_delete(ini); }
	File(const File&) = delete;
	File& operator=(const File&) = delete;
	explicit operator bool() const { return !!ini; }
};
}
