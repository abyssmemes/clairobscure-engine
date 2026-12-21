#pragma once
#include <map>
#include <set>
#include "GammaIdentity.h"

namespace GammaSDK {
// The placement ID belongs to one world. A slot identifies a member across
// different instances of a group, including after reordering the template.
namespace Prefab {
constexpr u32 slotsChunk=0xf90a;
using Key=std::pair<u64,u64>;
inline Key key(const xrGUID& id) { return {id.g[0],id.g[1]}; }

template<class Items>
bool read(Items& items,IReader& stream) {
    const auto size=stream.find_chunk(slotsChunk);
    if (!size) return true; // Legacy IX groups have no stable slots.
    if (size!=sizeof(xrGUID)*items.size()) return false;
    std::set<Key> seen;
    for (auto& item:items) {
        stream.r(&item.gammaSlot,sizeof(xrGUID));
        auto token=key(item.gammaSlot);
        if (token==Key{} || !seen.insert(token).second) return false;
    }
    return true;
}

template<class Items>
void write(Items& items,IWriter& stream) {
    stream.open_chunk(slotsChunk);
    for (auto& item:items) {
        if (key(item.gammaSlot)==Key{}) item.gammaSlot=item.pObject->GammaId;
        stream.w(&item.gammaSlot,sizeof(xrGUID));
    }
    stream.close_chunk();
}

template<class Items>
bool read(Items& items,CInifile& ini,const char* section) {
    if (!ini.line_exist(section,"gamma_slot_0")) return true;
    std::set<Key> seen;
    unsigned i=0;
    for (auto& item:items) {
        char field[40];
        xr_sprintf(field,"gamma_slot_%u",i++);
        if (!ini.line_exist(section,field)) return false;
        const char* value=ini.r_string(section,field);
        UUID parsed{};
        if (!value || strlen(value)!=36 ||
            UuidFromStringA(reinterpret_cast<RPC_CSTR>(const_cast<char*>(value)),&parsed)!=RPC_S_OK)
            return false;
        memcpy(&item.gammaSlot,&parsed,sizeof(parsed));
        const auto token=key(item.gammaSlot);
        if (token==Key{} || !seen.insert(token).second) return false;
    }
    return true;
}

template<class Items>
void write(Items& items,CInifile& ini,const char* section) {
    unsigned i=0;
    for (auto& item:items) {
        if (key(item.gammaSlot)==Key{}) item.gammaSlot=item.pObject->GammaId;
        char field[40],value[40];
        xr_sprintf(field,"gamma_slot_%u",i++);
        ini.w_string(section,field,generate_guid(item.gammaSlot,value,sizeof(value)));
    }
}

// IX retains a whole child via "Unique". Do not silently retarget that
// override by array index, or discard it when the template loses a slot.
template<class Items>
bool synchronize(Items& previous,Items& incoming) {
    using Member=typename Items::value_type;
    constexpr auto unique=CCustomObject::flObjectInGroupUnique;
    std::map<Key,Member*> slots;
    std::set<Key> overrides;
    for (auto& item:previous) {
        const auto id=key(item.gammaSlot);
        if (id!=Key{} && !slots.emplace(id,&item).second) return false;
        if (item.pObject->m_CO_Flags.test(unique)) {
            if (id==Key{}) return false;
            overrides.insert(id);
        }
    }
    for (auto& item:incoming) {
        const auto id=key(item.gammaSlot);
        const auto prior=slots.find(id);
        if (prior==slots.end()) continue;
        if (prior->second->pObject->FClassID!=item.pObject->FClassID) return false;
        overrides.erase(id);
    }
    if (!overrides.empty()) return false;
    for (auto& item:incoming) {
        item.pObject->m_CO_Flags.set(unique,false);
        const auto prior=slots.find(key(item.gammaSlot));
        if (prior==slots.end()) continue;
        auto& old=*prior->second;
        if (old.pObject->m_CO_Flags.test(unique)) {
            std::swap(old,item);
        } else {
            item.pObject->SetName(old.pObject->GetName());
            item.pObject->GammaId=old.pObject->GammaId;
        }
    }
    return true;
}
}
}
