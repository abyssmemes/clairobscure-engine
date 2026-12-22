// Object classes of the Anomaly configs that AXR does not register. Its object
// factory then silently creates the class with the next identifier.
#pragma once
#include "CustomDetector.h"
#include "CustomBackpack.h"
#include "holder_custom.h"
#include "physicsshellholder.h"

class CLAItem;
class CCameraBase;

// D_CUSTOM: a device for the left hand without a built-in detector screen.
class CGammaDevice : public CCustomDetector {
    using inherited = CCustomDetector;
protected:
    void UpdateWork() override {}
    // The battery is the item condition.
    bool charged() const { return !IsUsingCondition() || GetCondition() >= m_fLowestBatteryCharge; }
};

// D_FLALIT: hand lamp or glowstick. Light settings follow Monolith CFlashlight.
class CFlashlight : public CGammaDevice {
    using inherited = CGammaDevice;
    ref_light spot, omni;
    ref_glow glow;
    CLAItem *animator = nullptr, *defaultAnimator = nullptr;
    Fcolor color, omniColor;
    shared_str lightSection;
    float brightness = 1.f, rate = 0.f, flickerDelay = 0.f, flickerTime = 0.f;
    int flickerChance = 0;
    bool flicker = false, flickerOn = true, lit = false;
    void switchLight(bool on);
public:
    CFlashlight();
    ~CFlashlight() override;
    void Load(LPCSTR section) override;
    BOOL net_Spawn(CSE_Abstract* data) override;
    void UpdateCL() override;
    void OnH_B_Independent(bool destroy) override;
    void OnMoveToRuck(const SInvItemPlace& previous) override;
    void setAnimator(LPCSTR name, bool enableFlicker, int chance, float delay, float framerate);
    void resetAnimator();
};

// EQ_BAKPK: worn like armour. It has no hands model, unlike the AXR backpack.
class CGammaBackpack : public CCustomBackpack {
    using inherited = CCustomBackpack;
public:
    void Load(LPCSTR section) override;
    void OnStateSwitch(u32) override {}
};

// O_HLDR_E: chairs and similar objects that take the player's camera.
class CHolderEntityObject : public CPhysicsShellHolder, public CHolderCustom {
    using inherited = CPhysicsShellHolder;
    CCameraBase* camera;
    Fvector cameraPosition{}, exitPosition{}, cameraAngle{};
    bool weaponAllowed = false;
public:
    CHolderEntityObject();
    ~CHolderEntityObject() override;
    CHolderCustom* cast_holder_custom() override { return this; }
    void Load(LPCSTR section) override;
    BOOL net_Spawn(CSE_Abstract* data) override;
    void net_Destroy() override;
    void UpdateCL() override;
    void Hit(SHit* hit) override;
    bool Use(const Fvector&, const Fvector&, const Fvector&) override { return !Owner(); }
    void OnMouseMove(int dx, int dy) override;
    void OnKeyboardPress(int) override {}
    void OnKeyboardRelease(int) override {}
    void OnKeyboardHold(int) override {}
    CInventory* GetInventory() override { return nullptr; }
    void cam_Update(float dt, float fov) override;
    bool attach_Actor(CGameObject* actor) override;
    void detach_Actor() override;
    bool allowWeapon() const override { return weaponAllowed; }
    bool HUDView() const override { return true; }
    Fvector ExitPosition() override { return exitPosition; }
    CCameraBase* Camera() override { return camera; }
};
