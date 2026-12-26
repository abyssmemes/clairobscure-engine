#pragma once
// Limbs that come off, after the games of Bethesda. One rule for all models: a table of joints with their strength,
// a hit weighs by its kind, and what is lost is closed by the skeleton itself. Table gamma_ray\gore.ltx, no table - no cuts.
class CEntityAlive;
class CPhysicsSkeletonObject;
class CSE_Abstract;
struct SHit;
namespace GammaGore
{
extern int enabled; // 2 also writes to the log
void hit(CEntityAlive& who, const SHit& hit, bool killing);
void fell(CEntityAlive& who); // the body has just become a rag doll
void read(CPhysicsSkeletonObject& piece, CSE_Abstract* e); // a torn part is being made
void born(CPhysicsSkeletonObject& piece);
void loaded(CEntityAlive& who); // a body from a save or from far away keeps its cuts closed
bool cut(CEntityAlive& who, LPCSTR joint, const Fvector& dir, float force);
void forget(u16 id);
}
