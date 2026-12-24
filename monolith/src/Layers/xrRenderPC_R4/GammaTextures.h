#pragma once
#include <memory>
class CTexture;

// Every large texture always has a small version. The full one is read in the
// background when something visible uses it and is dropped after a while.
namespace GammaTextures
{
struct Entry;
extern ECORE_API int enabled; // applied when a texture is loaded
extern ECORE_API int largest; // side of the largest texture, 0 is as they are
extern ECORE_API int needs[4]; // MB for what is around with sides up to 512, 1024, 2048 and as they are
extern ECORE_API int budget; // MB of full versions, the longest unseen go first

// The loader of files asks which level of detail to begin with.
int first(u32 width, u32 height, u32 mips, bool cube, u32 fileSize);
bool skipped(); // the whole file was left for later
// The small version from the common file of them, null when it is not there or something else is asked for.
ID3DBaseTexture* ready(LPCSTR file, int lod, u32& size);
void made(LPCSTR file, int lod, IReader& dds, ID3DBaseTexture* surface, u32 size);

ID3DBaseTexture* load(CTexture& texture, LPCSTR name, u32& size, bool& taken);
void forget(CTexture& texture);
void use(CTexture& texture);
void still(CTexture& texture); // belongs to the immovable world
// Not on the screen yet, maybe. From afar a reduced version is enough.
void prepare(CTexture& texture, bool beside);
// For the sky, which has no small version. Returns false while it is not here.
bool need(CTexture& texture, bool wait);
void update();
void catchUp(u32 milliseconds); // for films: wait for everything asked for
void close();
}
