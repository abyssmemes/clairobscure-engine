#pragma once
#include "../xrRender/FBasicVisual.h"
#include "../../xrCore/stream_reader.h"
#include <atomic>
#include <vector>

// Geometry of the level is cut into chunks by place. A chunk is read from disk when
// the player looks at it (with a margin) or a shadow needs it, and is released later.
struct GammaChunk
{
	enum State : int { Empty, Queued, Loading, Ready, Failed };

	ref_geom geom; // main thread only
	ID3DVertexBuffer* vb = nullptr;
	ID3DIndexBuffer* ib = nullptr;
	std::atomic<int> state{Empty};
	u32 used = 0; // time of the last draw or prediction, ms
	u32 plan = 0; // index in the chunk list
	u32 list = 0, rank = 0; // of the list being drawn, see GammaBatches
};

namespace GammaGeometry
{
extern ECORE_API int enabled; // read when a level is loaded

bool active();
// Loading. The buffers stay on disk, only their places in the file are remembered.
void open(LPCSTR folder, LPCSTR file, bool alternative);
void buffer(bool alternative, bool vertices, u32 offset, u32 count, u32 stride);
void add(IRender_Mesh* mesh, dxRender_Visual* owner, u32 vertices, u32 indices, bool alternative);
void finish();
void close();

// For the rays, see GammaRays. The numbers of chunks and what is told of them stay the same while the level lives.
struct RayPart
{
	u32 first, count, base; // indices in the chunk; base is added to them
	Shader* shader;
};
struct RayTree
{
	const Fmatrix* place;
	u32 chunk, part;
	Fvector middle;
	float size;
};
struct RayChunk
{
	bool trees;
	u32 stride, vertices, indices; // bytes
	const D3DVERTEXELEMENT9* format;
	const std::vector<RayPart>* parts;
	const std::vector<Fsphere>* places; // of the parts
	Fbox box;
};
u32 rayChunks();
bool rayChunk(u32 i, RayChunk& out); // false for the simple copies that throw shadows
const std::vector<RayTree>& rayTrees();
bool rayRead(u32 i, std::vector<u8>& vertices, std::vector<u8>& indices); // one thread besides the main one

void update();
// The geometry to draw now, or null when it has not arrived yet.
SGeometry* demand(GammaChunk& chunk);

inline SGeometry* get(IRender_Mesh& mesh)
{
	return mesh.chunk ? demand(*mesh.chunk) : &*mesh.rm_geom;
}
}
