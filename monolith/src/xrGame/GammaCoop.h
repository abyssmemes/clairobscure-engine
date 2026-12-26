#pragma once
// One world for several people. The host owns the world: its life, minds, time and people. A guest runs a whole game too,
// but its creatures only repeat those of the host: place, pose, weapon, shots. Friends are bodies without a mind.
// Nothing here works, not even a socket, until somebody opens the game for friends or joins one. Table gamma_ray\coop.ltx.
class CEntityAlive;
class CGameObject;
class CObject;
class CCustomMonster;
class CWeapon;
class CMissile;
class CExplosive;
class CSE_ALifeDynamicObject;
struct SHit;
struct lua_State;
namespace GammaCoop
{
enum Role { Alone, Host, Guest };
extern Role role;
extern char player_name[64]; // the choices of this player, kept in user.ltx; the scripts read and use them
extern int most, hurting, shown, port, router;
inline bool on() { return role != Alone; }
inline bool guest() { return role == Guest; }

void frame(); // also in the main menu
void leave();
void level_gone(); // the world is being closed
bool follows(u16 id); // a body that another computer moves
bool drive(CCustomMonster& who); // every frame; true: there is nothing else to do
bool rest(CCustomMonster& who, u32 dt); // in turn with others, instead of thinking
bool tends(CSE_ALifeDynamicObject* object); // a guest has creatures only by the word of the host
float away(const Fvector& place); // to the nearest of the players
bool hit(CEntityAlive& who, const SHit& hit); // true: it goes to the computer that owns the body
void fired(CWeapon& gun, const Fvector& from, const Fvector& dir);
void thrown(CMissile& what, const Fmatrix& from, const Fvector& speed, const Fvector& turn); // a grenade leaves the hand
bool blast(CExplosive& what, const Fvector& at, const Fvector& up); // true: it hurts nobody here, the computer it belongs to counts that
void died(CEntityAlive& who, u16 killer);
bool fell(u16 killer); // the player does not die for good, the world goes on
bool down(); // lies and waits
bool mates(u16 a, u16 b); // of one side in a match, they do not hurt each other
void used(const CGameObject& what, CObject* who); // a door
bool visitor(bool keep); // a guest neither saves nor loads the world of the host; keep: the scripts write their character down
void register_script(lua_State* L);
}
