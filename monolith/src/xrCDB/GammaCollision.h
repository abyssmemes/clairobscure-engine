#pragma once
// Collision of the one world: every location has its own tree, and only the locations around the
// player are in memory. Numbers of triangles and vertices are the same whether they are loaded or not.
#include <vector>
namespace GammaCollision
{
// Grows whenever triangles come or leave: whoever remembers triangles must look for them again.
XRCDB_API extern u32 changed;
void open(CDB::MODEL& model, CDB::build_callback callback);
void update(const Fvector& eye);
void arrive(const Fvector& there); // waits for the floor of a far place, the camera may follow a little later
void close();

// The editor changes walls while the level lives: a level of one file is opened with a free page at the end, and the
// walls that the build does not know yet stand there. The one world has such a page always.
bool editable();
void single(CDB::MODEL& model, const Fvector* verts, u32 vertCount, const CDB::TRI* tris, u32 triCount, CDB::build_callback callback);
XRCDB_API bool spare(const std::vector<Fvector>& verts, const std::vector<CDB::TRI>& tris); // false when there is no room
}
