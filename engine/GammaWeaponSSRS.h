#pragma once
// Monolith's CWeaponSSRS: a magazine-fed launcher that fires one rocket per
// shot at the weapon's own rate. Built on AXR's magazine and rocket launcher.
#include "rocketlauncher.h"
#include "WeaponMagazined.h"
#include "script_export_space.h"

class CWeaponSSRS : public CRocketLauncher, public CWeaponMagazined
{
    typedef CRocketLauncher inheritedRL;
    typedef CWeaponMagazined inheritedWM;
public:
    virtual ~CWeaponSSRS() {}
    virtual BOOL net_Spawn(CSE_Abstract* DC);
    virtual void Load(LPCSTR section);
    virtual void OnEvent(NET_Packet& P, u16 type);
    virtual void UnloadMagazine(bool spawn_ammo = true);
protected:
    virtual void ReloadMagazine();
    virtual void state_Fire(float dt);
private:
    void matchRockets();
    void destroyRockets();
    void launch(const Fvector& from, Fvector direction);
    float aiShotTime = 0.f;
    shared_str loadedRocket;
    DECLARE_SCRIPT_REGISTER_FUNCTION
};
add_to_type_list(CWeaponSSRS)
#undef script_type_list
#define script_type_list save_type_list(CWeaponSSRS)
