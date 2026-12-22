// Included in alife_simulator_script.cpp before CALifeSimulator::script_register.
// Port of the Monolith additions used by GAMMA scripts.
#include "alife_time_manager.h"
namespace GammaAlifeLua {
static void objectsPerUpdate(CALifeSimulator* self, u32 count) { self->objects_per_update(count); }
static void giveInfo(const CALifeSimulator* self, const ALife::_OBJECT_ID& id, LPCSTR info)
{
    auto* known = self->registry(info_portions).object(id, true);
    if (known && std::find_if(known->begin(), known->end(), CFindByIDPred(info)) == known->end())
        known->push_back(INFO_DATA(info, self->time_manager().game_time()));
}
static void disableInfo(const CALifeSimulator* self, const ALife::_OBJECT_ID& id, LPCSTR info)
{
    auto* known = self->registry(info_portions).object(id, true);
    if (known) known->erase(std::remove_if(known->begin(), known->end(), CFindByIDPred(info)), known->end());
}
static CSE_Abstract* registerObject(CALifeSimulator* self, CSE_Abstract* object)
{
    NET_Packet packet;
    packet.w_begin(M_SPAWN);
    packet.w_stringZ(object->s_name);
    object->Spawn_Write(packet, FALSE);
    self->server().FreeID(object->ID, 0);
    F_entity_Destroy(object);
    ClientID client;
    client.set(0xffff);
    u16 id;
    packet.r_begin(id);
    return self->server().Process_spawn(packet, client);
}
static CSE_Abstract* cloneWeapon(CALifeSimulator* self, CSE_Abstract* object, LPCSTR section, const Fvector& position,
    u32 level, GameGraph::_GRAPH_ID game, ALife::_OBJECT_ID parent, bool enlist)
{
    auto* source = smart_cast<CSE_ALifeItemWeaponMagazined*>(object);
    if (!source) return nullptr;
    auto* spawned = self->spawn_item(section, position, level, game, parent, false);
    auto* clone = smart_cast<CSE_ALifeItemWeaponMagazined*>(spawned);
    if (!clone) return nullptr;
    clone->wpn_flags = source->wpn_flags;
    clone->m_addon_flags = source->m_addon_flags;
    clone->m_fCondition = source->m_fCondition;
    clone->ammo_type = source->ammo_type;
    clone->m_upgrades = source->m_upgrades;
    clone->a_elapsed = source->a_elapsed;
    return enlist ? registerObject(self, spawned) : spawned;
}
static CSE_Abstract* cloneWeaponDefault(CALifeSimulator* self, CSE_Abstract* object, LPCSTR section, const Fvector& position,
    u32 level, GameGraph::_GRAPH_ID game, ALife::_OBJECT_ID parent)
{
    return cloneWeapon(self, object, section, position, level, game, parent, true);
}
static xr_vector<u16>& children(const CALifeSimulator*, CSE_Abstract* object) { return object->children; }
// The seventh argument of Anomaly's create: false leaves an item for an online
// parent unregistered, so the script can edit it before alife():register.
static CSE_Abstract* spawnUnregistered(CALifeSimulator* self, LPCSTR section, const Fvector& position,
    u32 level, GameGraph::_GRAPH_ID game, ALife::_OBJECT_ID parent, bool enlist)
{
    if (enlist) return CALifeSimulator__spawn_item2(self, section, position, level, game, parent);
    if (parent == ALife::_OBJECT_ID(-1)) return self->spawn_item(section, position, level, game, parent);
    auto* owner = ai().alife().objects().object(parent, true);
    if (!owner) {
        Msg("! invalid parent id [%d] specified", parent);
        return nullptr;
    }
    return self->spawn_item(section, position, level, game, parent, !owner->m_bOnline);
}
}
