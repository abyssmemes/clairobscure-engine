#pragma once
class CGameObject;
class CSE_ALifeDynamicObject;
class CObject;
struct SHit;
class CWeapon;
class CScriptBinderObjectWrapper;
struct lua_State;

namespace GammaEvents {
void removed(CSE_ALifeDynamicObject* entity);
bool beforeDeath(CGameObject* target,int initiator);
bool anomaly(CGameObject* zone,CGameObject* visitor);
bool detect(CGameObject* zone);
bool disarm(CGameObject* burer,CGameObject* weapon);
void used(CGameObject* object,CGameObject* user);
void zoomType(CWeapon* weapon,bool alternate);
void signal(const char* name);
void menu(bool visible,bool mutant);
void drop(CGameObject* from,CGameObject* to,int source,int destination);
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
