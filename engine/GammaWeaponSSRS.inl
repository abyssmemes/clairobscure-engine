// Included at the end of xrGame/WeaponRG6.cpp.
#include "GammaWeaponSSRS.h"
#include "ai/stalker/ai_stalker.h"
#include "MPPlayersBag.h"
#include "inventory.h"
#include "inventoryOwner.h"

BOOL CWeaponSSRS::net_Spawn(CSE_Abstract* DC)
{
    if (!inheritedWM::net_Spawn(DC)) return FALSE;
    matchRockets();
    return TRUE;
}
void CWeaponSSRS::Load(LPCSTR section)
{
    inheritedRL::Load(section);
    inheritedWM::Load(section);
    aiShotTime = pSettings->line_exist(section, "ai_rpm") ? 60.f / pSettings->r_float(section, "ai_rpm") : fOneShotTime;
}
void CWeaponSSRS::OnEvent(NET_Packet& P, u16 type)
{
    inheritedWM::OnEvent(P, type);
    u16 id;
    switch (type) {
    case GE_OWNERSHIP_TAKE:
        P.r_u16(id);
        inheritedRL::AttachRocket(id, this);
        break;
    case GE_OWNERSHIP_REJECT:
    case GE_LAUNCH_ROCKET:
        P.r_u16(id);
        inheritedRL::DetachRocket(id, type == GE_LAUNCH_ROCKET);
        break;
    }
}
// The server detaches a destroyed rocket through GE_OWNERSHIP_REJECT.
void CWeaponSSRS::destroyRockets()
{
    if (!loadedRocket.size()) return;
    for (CCustomRocket* rocket : m_rockets) rocket->DestroyObject();
    loadedRocket = nullptr;
}
// One rocket for each cartridge in the magazine, of the loaded ammo type.
void CWeaponSSRS::matchRockets()
{
    if (!iAmmoElapsed || m_ammoType >= m_ammoTypes.size()) {
        destroyRockets();
        return;
    }
    const shared_str section = pSettings->r_string(m_ammoTypes[m_ammoType], "fake_grenade_name");
    if (loadedRocket != section) destroyRockets();
    const int present = loadedRocket.size() ? int(getRocketCount()) : 0;
    loadedRocket = section;
    for (int i = present; i < iAmmoElapsed; ++i) inheritedRL::SpawnRocket(section, this);
}
void CWeaponSSRS::UnloadMagazine(bool spawn_ammo)
{
    inheritedWM::UnloadMagazine(spawn_ammo);
    destroyRockets();
}
void CWeaponSSRS::ReloadMagazine()
{
    // The base method calls itself with m_bLockType set to finish a partial box.
    const bool outer = !m_bLockType;
    inheritedWM::ReloadMagazine();
    if (outer) matchRockets();
}
void CWeaponSSRS::launch(const Fvector& from, Fvector d)
{
    Fmatrix matrix;
    matrix.identity();
    matrix.k.set(d);
    Fvector::generate_orthonormal_basis(matrix.k, matrix.j, matrix.i);
    matrix.c.set(from);
    const float speed = READ_IF_EXISTS(pSettings, r_float, m_ammoTypes[m_ammoType], "ammo_grenade_vel", inheritedRL::m_fLaunchSpeed);
    if (IsZoomed() && smart_cast<CActor*>(H_Parent())) {
        H_Parent()->setEnabled(FALSE);
        setEnabled(FALSE);
        collide::rq_result hit;
        const BOOL found = Level().ObjectSpace.RayPick(from, d, 300.f, collide::rqtStatic, hit, this);
        setEnabled(TRUE);
        H_Parent()->setEnabled(TRUE);
        Fvector path, solution[2];
        path.mul(d, hit.range);
        if (found && TransferenceAndThrowVelToThrowDir(path, speed, EffectiveGravity(), solution)) d = solution[0];
    }
    d.normalize();
    d.mul(speed);
    inheritedRL::LaunchRocket(matrix, d, Fvector().set(0.f, 0.f, 0.f));
    if (CExplosiveRocket* rocket = smart_cast<CExplosiveRocket*>(getCurrentRocket())) rocket->SetInitiator(H_Parent()->ID());
    if (OnServer()) {
        NET_Packet P;
        u_EventGen(P, GE_LAUNCH_ROCKET, ID());
        P.w_u16(u16(getCurrentRocket()->ID()));
        u_EventSend(P);
    }
    dropCurrentRocket();
}
void CWeaponSSRS::state_Fire(float dt)
{
    if (iAmmoElapsed > 0) {
        if (!H_Parent() || smart_cast<CMPPlayersBag*>(H_Parent())) return;
        CEntity* owner = smart_cast<CEntity*>(H_Parent());
        CInventoryOwner* io = smart_cast<CInventoryOwner*>(H_Parent());
        if (!owner || !io || !io->inventory().ActiveItem()) {
            StopShooting();
            return;
        }
        Fvector p, d;
        p.set(get_LastFP());
        d.set(get_LastFD());
        owner->g_fireParams(this, p, d);
        if (!owner->g_stateFire()) StopShooting();
        if (m_iShotNum == 0) {
            m_vStartPos = p;
            m_vStartDir = d;
        }
        const float shotTime = smart_cast<CAI_Stalker*>(H_Parent()) ? aiShotTime : fOneShotTime;
        while (!m_magazine.empty() && getRocketCount() && fShotTimeCounter < 0 && (IsWorking() || m_bFireSingleShot) &&
               (m_iQueueSize < 0 || m_iShotNum < m_iQueueSize)) {
            m_bFireSingleShot = false;
            const bool burst = GetCurrentFireMode() == 3 || GetCurrentFireMode() == 2 || (bCycleDown && m_iShotNum < 1);
            fShotTimeCounter = burst ? fModeShotTime : shotTime;
            owner->g_fireParams(this, p, d);
            launch(p, d);
            ++m_iShotNum;
            CheckForMisfire();
            OnShot();
            if (m_iShotNum > m_iBaseDispersionedBulletsCount) FireTrace(p, d);
            else FireTrace(m_vStartPos, m_vStartDir);
            if (bMisfire) {
                StopShooting();
                return;
            }
        }
        if (m_iShotNum == m_iQueueSize) m_bStopedAfterQueueFired = true;
        UpdateSounds();
    }
    if (fShotTimeCounter < 0) {
        if (iAmmoElapsed == 0) OnMagazineEmpty();
        StopShooting();
    } else fShotTimeCounter -= dt;
}
