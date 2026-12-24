#include "stdafx.h"
#pragma hdrstop
#include "GammaSmall.h"
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

namespace GammaSmall
{
namespace
{
constexpr u32 Magic = 0x31545347; // GST1, another number when the format changes
constexpr u64 Largest = 512ull << 20; // begins anew: files of the pack have changed too many times

struct Record
{
	u32 magic, size; // bytes of the picture that follows
	u64 key, sum;
	u32 width, height, bytes, format, w, h, mips, block;
};

// Bytes in a row and rows in a level: blocks of 4x4 for compressed pictures, four bytes a point for plain ones.
bool plain(u32 format) { return format == DXGI_FORMAT_B8G8R8A8_UNORM || format == DXGI_FORMAT_R8G8B8A8_UNORM; }
u32 row(u32 format, u32 block, u32 w) { return plain(format) ? w * 4 : _max(1u, (w + 3) / 4) * block; }
u32 rows(u32 format, u32 h) { return plain(format) ? h : _max(1u, (h + 3) / 4); }

std::mutex guard;
bool opened = false;
HANDLE file = INVALID_HANDLE_VALUE, mapping = nullptr;
const u8* view = nullptr;
std::unordered_map<u64, const Record*> records; // does not change after it is read
u32 hits = 0, added = 0;

u64 mix(const void* data, size_t size, u64 h = 1469598103934665603ull)
{
	const u8* p = (const u8*)data;
	for (; size >= 8; size -= 8, p += 8)
	{
		u64 v;
		CopyMemory(&v, p, 8);
		h = (h ^ v) * 1099511628211ull;
		h ^= h >> 29;
	}
	for (; size; --size) h = (h ^ *p++) * 1099511628211ull;
	return h;
}

u64 check(const Record& r, const void* data)
{
	Record copy = r;
	copy.sum = 0;
	return mix(data, r.size, mix(&copy, sizeof(copy)));
}

// The same file with the same date and size has the same picture.
u64 name(LPCSTR path, int lod)
{
	const auto* f = FS.exist(path);
	if (!f) return 0;
	string_path low;
	xr_strcpy(low, path);
	xr_strlwr(low);
	const u32 more[] = {f->size_real, f->modif, f->crc, u32(lod)};
	return mix(more, sizeof(more), mix(low, xr_strlen(low)));
}

void open()
{
	std::lock_guard<std::mutex> lock(guard);
	if (opened) return;
	opened = true;
	string_path path;
	FS.update_path(path, "$app_data_root$", "small_textures.bin");
	file = CreateFileA(path, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ, nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
	if (file == INVALID_HANDLE_VALUE) return; // another copy of the game has it: everything is read as before
	LARGE_INTEGER size = {}, end = {};
	GetFileSizeEx(file, &size);
	if (u64(size.QuadPart) > Largest)
	{
		SetFilePointerEx(file, end, nullptr, FILE_BEGIN);
		SetEndOfFile(file);
		size.QuadPart = 0;
	}
	if (size.QuadPart) mapping = CreateFileMappingA(file, nullptr, PAGE_READONLY, 0, 0, nullptr);
	if (mapping) view = (const u8*)MapViewOfFile(mapping, FILE_MAP_READ, 0, 0, 0);
	u64 at = 0;
	while (view && at + sizeof(Record) <= u64(size.QuadPart))
	{
		const Record* r = (const Record*)(view + at);
		const u64 next = at + sizeof(Record) + (u64(r->size) + 7) / 8 * 8;
		if (r->magic != Magic || next > u64(size.QuadPart)) break;
		records[r->key] = r;
		at = next;
	}
	end.QuadPart = at; // a record that was not written to its end is written over
	SetFilePointerEx(file, end, nullptr, FILE_BEGIN);
	Msg("* GRE small textures: %u ready, %.0f MB", u32(records.size()), at / 1048576.f);
}
}

Found find(LPCSTR path, int lod)
{
	open();
	Found found;
	if (records.empty()) return found;
	const auto it = records.find(name(path, lod));
	if (it == records.end()) return found;
	const Record& r = *it->second;
	const u8* data = (const u8*)(&r + 1);
	if (check(r, data) != r.sum || r.mips > 16) return found;
	D3D11_SUBRESOURCE_DATA parts[16] = {};
	u32 w = r.w, h = r.h;
	for (u32 i = 0; i < r.mips; ++i)
	{
		const u32 pitch = row(r.format, r.block, w);
		parts[i] = {data, pitch, 0};
		data += size_t(pitch) * rows(r.format, h);
		w = _max(1u, w / 2);
		h = _max(1u, h / 2);
	}
	const D3D11_TEXTURE2D_DESC desc = {r.w, r.h, r.mips, 1, DXGI_FORMAT(r.format), {1, 0}, D3D11_USAGE_IMMUTABLE, D3D11_BIND_SHADER_RESOURCE, 0, 0};
	ID3D11Texture2D* surface = nullptr;
	if (FAILED(HW.pDevice->CreateTexture2D(&desc, parts, &surface))) return found;
	found.surface = surface;
	found.width = r.width;
	found.height = r.height;
	found.bytes = r.bytes;
	InterlockedIncrement(&hits);
	return found;
}

void keep(LPCSTR path, int lod, const void* dds, u32 length, ID3DBaseTexture* surface, u32 width, u32 height, u32 bytes)
{
	open();
	if (file == INVALID_HANDLE_VALUE || !surface || length < 128) return;
	const u32* head = (const u32*)dds;
	Record r = {Magic};
	const bool one = head[21] == MAKEFOURCC('D', 'X', 'T', '1');
	// Four bytes a point in the order blue, green, red, alpha.
	const bool points = !(head[20] & 4) && (head[20] & 0x41) == 0x41 && head[22] == 32 && head[23] == 0xff0000 && head[24] == 0xff00 && head[25] == 0xff && head[26] == 0xff000000;
	if (!points && !one && head[21] != MAKEFOURCC('D', 'X', 'T', '3') && head[21] != MAKEFOURCC('D', 'X', 'T', '5')) return;
	ID3D11Texture2D* flat = nullptr;
	if (FAILED(surface->QueryInterface(__uuidof(ID3D11Texture2D), (void**)&flat))) return;
	D3D11_TEXTURE2D_DESC desc;
	flat->GetDesc(&desc);
	flat->Release();
	const DXGI_FORMAT format = points ? (plain(desc.Format) ? desc.Format : DXGI_FORMAT_UNKNOWN) : one ? DXGI_FORMAT_BC1_UNORM : head[21] == MAKEFOURCC('D', 'X', 'T', '3') ? DXGI_FORMAT_BC2_UNORM : DXGI_FORMAT_BC3_UNORM;
	if (desc.Format != format || desc.ArraySize != 1 || desc.MipLevels > 16 || desc.Width % 4 || desc.Height % 4) return;
	r.block = one ? 8 : 16;
	// Down to the level the made texture begins with.
	size_t at = 128;
	u32 w = width, h = height, level = 0;
	const auto part = [&] { return size_t(row(format, r.block, w)) * rows(format, h); };
	for (; w > desc.Width; ++level)
	{
		at += part();
		w = _max(1u, w / 2);
		h = _max(1u, h / 2);
	}
	if (w != desc.Width || h != desc.Height || level >= _max(1u, head[7])) return;
	// The library adds levels the file does not have, they are not needed: the whole texture has none either.
	const u32 mips = _min(desc.MipLevels, _max(1u, head[7]) - level);
	size_t size = 0;
	for (u32 i = 0; i < mips; ++i)
	{
		size += part();
		w = _max(1u, w / 2);
		h = _max(1u, h / 2);
	}
	if (at + size > length) return;
	r.size = u32(size);
	r.key = name(path, lod);
	r.width = width;
	r.height = height;
	r.bytes = bytes;
	r.format = format;
	r.w = desc.Width;
	r.h = desc.Height;
	r.mips = mips;
	if (!r.key) return;
	std::vector<u8> whole(sizeof(r) + (size + 7) / 8 * 8, 0);
	u8* picture = whole.data() + sizeof(r);
	CopyMemory(picture, (const u8*)dds + at, size);
	if (format == DXGI_FORMAT_R8G8B8A8_UNORM)
		for (size_t i = 0; i + 3 < size; i += 4) std::swap(picture[i], picture[i + 2]);
	r.sum = check(r, picture);
	CopyMemory(whole.data(), &r, sizeof(r));
	std::lock_guard<std::mutex> lock(guard);
	DWORD written = 0;
	if (file == INVALID_HANDLE_VALUE) return;
	if (!WriteFile(file, whole.data(), DWORD(whole.size()), &written, nullptr) || written != whole.size())
	{
		CloseHandle(file); // no room on the disk
		file = INVALID_HANDLE_VALUE;
	}
	++added;
}

void close()
{
	std::lock_guard<std::mutex> lock(guard);
	if (!opened) return;
	Msg("* GRE small textures: %u taken, %u added", hits, added);
	records.clear();
	if (view) UnmapViewOfFile(view);
	if (mapping) CloseHandle(mapping);
	if (file != INVALID_HANDLE_VALUE) CloseHandle(file);
	view = nullptr;
	mapping = nullptr;
	file = INVALID_HANDLE_VALUE;
	hits = added = 0;
	opened = false;
}
}
