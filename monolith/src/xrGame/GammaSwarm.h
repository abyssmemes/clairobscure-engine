#pragma once
// Swarms: thousands of small animals that move as one stream over the real ground, round walls and people.
// They are not game objects. Who is hurt by them is, and is bitten in the ordinary way.
namespace GammaSwarmLife
{
void frame(); // once a frame, on the main thread
void clear();
// Things that happen near the swarm. May be called from any thread.
void bullet(const Fvector& from, const Fvector& dir, float range, u16 who);
void blast(const Fvector& at, float radius, u16 who);
void register_script(lua_State* L);
}
