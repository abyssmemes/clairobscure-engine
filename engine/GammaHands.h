#pragma once
class CScriptGameObject;
class CWeapon;

namespace GammaHands {
// Lua owns a value token. The player's HUD alone owns the model.
struct Attachment {
    u64 serial=0;
    bool valid() const;
    bool type(int mode);
    bool bone(int index);
    bool scale(float factor);
};
Attachment add(CScriptGameObject* self,LPCSTR key,LPCSTR model);
bool remove(CScriptGameObject* self,LPCSTR key);
void clear();
bool lowered();
void lower(bool enabled);
bool raiseForInput(CWeapon* weapon);
}
