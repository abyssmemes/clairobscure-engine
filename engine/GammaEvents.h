#pragma once
class CGameObject;
class CObject;
struct SHit;
class CWeapon;
class CScriptBinderObjectWrapper;
struct lua_State;

namespace GammaEvents {
void spawn(CObject* object);
bool pickup(unsigned who,CObject* object);
bool beforeHit(CGameObject* target,const SHit& hit,bool npc);
void hit(CGameObject* target,float amount,const Fvector& direction,CObject* source,int bone);
void install(lua_State* vm);
void update(CScriptBinderObjectWrapper& binder, unsigned delta, bool first);
void actor(const char* name,CGameObject* owner,CGameObject* item);
void info(const CGameObject* owner,const char* id);
void fired(CGameObject* owner,CWeapon* gun);
bool motion(CGameObject* item,shared_str& selected);
bool beforeFire(CWeapon* gun);
bool step(int material,float power,bool hud);
void jump(bool landing,float speed);
bool key(const char* before,const char* after,int key,int action,bool disabled);
}
