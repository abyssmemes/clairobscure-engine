#pragma once
// Small versions of large textures lie together in one file beside the settings of the player. Without it every start
// unpacked each whole texture from the archives of the pack only to take a hundredth part of it.
// The file fills itself: what is not there is read as before and written down. It may be deleted at any time.
namespace GammaSmall
{
struct Found
{
	ID3DBaseTexture* surface = nullptr;
	u32 width = 0, height = 0; // of the whole texture
	u32 bytes = 0;
};

// "lod" is how many levels the settings of quality leave out in any case.
Found find(LPCSTR file, int lod);
void keep(LPCSTR file, int lod, const void* dds, u32 length, ID3DBaseTexture* surface, u32 width, u32 height, u32 bytes);
void close();
}
