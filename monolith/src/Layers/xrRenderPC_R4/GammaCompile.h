#pragma once
#include <d3dcompiler.h>
// D3DCompile that keeps what it has built on disk. Another text or other settings have another name.
HRESULT GammaCompile(const void* text, size_t size, const char* name, const D3D_SHADER_MACRO* macros, ID3DInclude* include,
	const char* entry, const char* target, u32 flags, u32 effect, ID3DBlob** code, ID3DBlob** errors);
