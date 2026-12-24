#pragma once
// Collision of the one world: every location has its own tree, and only the locations around the
// player are in memory. Numbers of triangles and vertices are the same whether they are loaded or not.
namespace GammaCollision
{
// Grows whenever triangles come or leave: whoever remembers triangles must look for them again.
XRCDB_API extern u32 changed;
void open(CDB::MODEL& model, CDB::build_callback callback);
void update(const Fvector& eye);
void arrive(const Fvector& there); // waits for the floor of a far place, the camera may follow a little later
void close();
}
