// Compiled into GameTask.cpp. A task owns the A-Life key, never a pointer
// into the simulation. The PDA marker is a view that may be detached.
#include "GammaRegistry.h"

static bool gammaTaskWorld(){
    return strstr(Core.Params,"-gamma_gre")!=nullptr;
}

void CGameTask::SetMapObjectID_script(int id){
    const u16 slot=id>=0&&id<65535?u16(id):u16(-1);
    if(gammaTaskWorld()&&m_linked_map_location){
        const shared_str type=m_map_location;
        ChangeMapLocation(*type,slot);
        return;
    }
    m_map_object_id=slot;
    if(gammaTaskWorld()){
        m_gamma_target=GammaRegistry::identity(slot);
        if(!m_gamma_target)m_map_object_id=u16(-1);
    }
}

u16 CGameTask::GetMapObjectID(){
    if(!gammaTaskWorld())return m_map_object_id;
    return m_gamma_target?GammaRegistry::resolve(m_gamma_target):u16(-1);
}

u16 CGameTask::SavedTarget(){
    if(!gammaTaskWorld())return m_map_object_id;
    const u16 slot=GetMapObjectID();
    return m_gamma_target && GammaRegistry::checkpointIdentity(slot)==m_gamma_target
        ?slot:u16(-1);
}

void CGameTask::RestoreTarget(){
    if(!gammaTaskWorld())return;
    m_gamma_target=GammaRegistry::checkpointIdentity(m_map_object_id);
    m_map_object_id=GetMapObjectID();
    if(m_map_object_id==u16(-1))m_map_location=0;
}

void CGameTask::RefreshTarget(){
    if(!m_gamma_target)return;
    const u16 current=GetMapObjectID();
    if(current==m_map_object_id)return;
    if(current==u16(-1)){
        RemoveMapLocations(false);
        return;
    }
    const shared_str type=m_map_location;
    ChangeMapLocation(*type,current);
}
