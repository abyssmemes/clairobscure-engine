#pragma once

// Smoke of shots, explosions and camp fires that stays in rooms: it rises, spreads under the ceiling and leaves
// through openings. Walls come from the collision of the world. The mist draws it, so sun and lamps shine into it.
// Sources are the particle effects GAMMA already plays: configs\gamma_ray\smoke.ltx
namespace GammaSmoke
{
extern ECORE_API float amount; // 0 turns it off

int kind(const shared_str& effect); // number of the source for a particle effect, -1 = it gives no smoke
void burn(int kind, const Fvector& place, float seconds, bool started); // a particle effect plays; any thread
void step(float wind_x, float wind_z); // once a frame, before the mist
ID3D11ShaderResourceView* view(Fvector& corner); // null while the air is clean
void close();
}
