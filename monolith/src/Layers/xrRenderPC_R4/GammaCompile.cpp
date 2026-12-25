#include "stdafx.h"
#pragma hdrstop
#include "GammaCompile.h"

HRESULT GammaCompile(const void* text, size_t size, const char* name, const D3D_SHADER_MACRO* macros, ID3DInclude* include,
	const char* entry, const char* target, u32 flags, u32 effect, ID3DBlob** code, ID3DBlob** errors)
{
	u32 sum = crc32(text, u32(size), flags ^ effect);
	for (const D3D_SHADER_MACRO* m = macros; m && m->Name; ++m)
	{
		sum = crc32(m->Name, xr_strlen(m->Name), sum);
		sum = crc32(m->Definition, xr_strlen(m->Definition), sum);
	}
	string_path file;
	xr_sprintf(file, "shaders_cache\\clair\\%s_%s_%s_%08x_%x", name, entry, target, sum, u32(size));
	FS.update_path(file, "$app_data_root$", file);
	if (IReader* kept = FS.exist(file) ? FS.r_open(file) : nullptr)
	{
		const u32 length = kept->elapsed() > int(sizeof(u32)) ? kept->elapsed() - sizeof(u32) : 0;
		const u32 right = length ? kept->r_u32() : 0;
		*code = nullptr;
		if (length && crc32(kept->pointer(), length) == right && SUCCEEDED(D3DCreateBlob(length, code)))
			CopyMemory((*code)->GetBufferPointer(), kept->pointer(), length);
		FS.r_close(kept);
		if (*code) return S_OK;
	}
	const HRESULT result = D3DCompile(text, size, name, macros, include, entry, target, flags, effect, code, errors);
	if (SUCCEEDED(result))
		if (IWriter* keep = FS.w_open(file))
		{
			keep->w_u32(crc32((*code)->GetBufferPointer(), u32((*code)->GetBufferSize())));
			keep->w((*code)->GetBufferPointer(), u32((*code)->GetBufferSize()));
			FS.w_close(keep);
		}
	return result;
}
