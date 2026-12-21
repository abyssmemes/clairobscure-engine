#include "GammaRegistry.h"
#include "xrServer_Objects_ALife_Monsters.h"
#include "alife_simulator.h"
#include "../xrEngine/GammaAccess.h"
#include "../xrEngine/GammaReplayClock.h"
#include <map>
#include <set>
#include <vector>

namespace GammaJoltSave {
void reset();
void erase(u64 key);
bool write(IWriter&,u32,const std::set<u64>&);
bool read(IReader&,u32,const std::set<u64>&);
}
namespace GammaRegistry {
constexpr u32 chunk=0x47524931; // GRI1
constexpr u64 first=1ull<<32; // disjoint from the authored 32-bit IDs
constexpr u16 none=0xffff;
struct Index {
    u64 next=first;
    std::map<u16,u64> bySlot;
    std::map<u64,u16> byId;
    u16 resolve(u64 id)const{
        const auto it=byId.find(id);
        return it==byId.end()?none:it->second;
    }
    void release(u16 slot){
        byId.erase(find(slot));
        bySlot.erase(slot);
    }
    u64 find(u16 slot)const{
        const auto it=bySlot.find(slot);
        return it==bySlot.end()?0:it->second;
    }
    u64 issue(u16 slot){
        if(slot==none||next==u64(-1))return 0;
        const auto result=bySlot.emplace(slot,next);
        if(result.second){byId.emplace(next,slot);++next;}
        return result.first->second;
    }
};
struct Row {
    u16 slot;
    u64 id,owner;
    u32 section;
};
static Index live;
// GMR1 is scoped to this A-Life index. It never serializes live pointers,
// runtime slot numbers or an editor scene path.
constexpr u32 ruleChunk=0x474d5231;
struct Rule { MonsterRule kind; u64 value; };
using Rules=std::map<u64,Rule>;
static Rules orders;
u64 monsterRule(u16 slot,MonsterRule kind){
    const auto it=orders.find(identity(slot));
    return it!=orders.end()&&it->second.kind==kind?it->second.value:0;
}
bool setMonsterRule(u16 slot,MonsterRule kind,u64 value){
    const u64 key=identity(slot);
    if(!key||!slot)return false;
    if(value)orders[key]={kind,value};
    else orders.erase(key);
    return true;
}

// This process may have issued keys since the checkpoint being restored.
// Keep the high water mark outside Index so rewinding a save cannot give
// any of those handles to a newly spawned object during the same session.
static u64 nextUnused=first;
static std::vector<Row> rows;
static bool capturing=false,saveTargets=false;
// The native task and map records store a foreign key into this checkpoint's
// GRI1 table. Never consult a recycled live slot to reconstruct a saved target.
static std::vector<u64> checkpoint;
u64 checkpointIdentity(u16 slot){
    return slot<checkpoint.size()?checkpoint[slot]:0;
}
static void remember(u16 slot,u64 id){
    if(slot==none)return;
    if(checkpoint.size()<=slot)checkpoint.resize(size_t(slot)+1);
    checkpoint[slot]=id;
}
static void finishReferences(){
    checkpoint.clear();
}
void newGame(){
    GammaJoltSave::reset();
    orders.clear();
    finishReferences();
    live=Index{};
    // Keep the campaign independent of transient network IDs. The high bits
    // distinguish new GRE games and the counter is restored from GRI1.
    if(strstr(Core.Params,"-gamma_gre")){
        GUID campaign{};
        R_ASSERT(SUCCEEDED(CoCreateGuid(&campaign)));
        u64 seed=0;
        memcpy(&seed,&campaign,sizeof(seed));
        live.next=first+((seed&0x3ffffffffffull)<<20);
    }
    rows.clear();
    capturing=false;
}
void bind(u16 slot){
    live.issue(slot);
    if(live.next>nextUnused)nextUnused=live.next;
}
void release(u16 slot){
    orders.erase(live.find(slot));
    GammaJoltSave::erase(live.find(slot));
    live.release(slot);
}
u64 identity(u16 slot){return live.find(slot);}
u16 resolve(u64 id){return live.resolve(id);}

static u32 mix(u32 hash,u64 value){
    hash=(hash^u32(value))*16777619u;
    return (hash^u32(value>>32))*16777619u;
}
static u32 type(const char* section){
    u32 h=2166136261u;
    if(section)while(*section)h=(h^u8(*section++))*16777619u;
    return h;
}
#include "GammaReplay.inl"
static void begin(){
    finishReferences();
    rows.clear();
    rows.reserve(live.bySlot.size());
    capturing=true;
    saveTargets=strstr(Core.Params,"-gamma_gre")!=nullptr;
}
// Invoked only for objects actually serialized by the native recursive writer.
// An owner's row precedes its children. Omitted transient objects stay omitted.
void capture(u16 slot,u16 parent,const char* section){
    if(!capturing)return;
    const auto owner=identity(parent);
    const auto key=identity(slot);
    rows.push_back({slot,key,parent!=none&&!owner?u64(-1):owner,type(section)});
    if(saveTargets)remember(slot,key);
}
struct Audit {
    u32 hash=2166136261u,links=0,inventory=0;
    u64 actor=0;
    std::set<u64> seen;
    Audit(u64 next,u64 clock){hash=mix(mix(hash,next),clock);}
    bool add(const Row& row,u64 next){
        if(row.slot==none||row.id<first||row.id>=next||
           (row.owner&&!seen.count(row.owner))||!seen.insert(row.id).second)return false;
        if(row.slot==0)actor=row.id;
        if(row.owner){
            ++links;
            if(row.owner==actor)++inventory;
        }
        hash=mix(mix(mix(mix(hash,row.slot),row.id),row.owner),row.section);
        return true;
    }
    void report(const char* action,u64 clock)const{
        Msg("* Gamma registry: %s objects %u links %u actor %llu inventory %u time %llu hash %u",
            action,unsigned(seen.size()),links,actor,inventory,clock,hash);
    }
};
static void writeRules(IWriter& stream,const Audit& audit){
    CMemoryWriter payload;
    unsigned count=0;
    for(const auto& entry:orders){
        const auto& rule=entry.second;
        if(!audit.seen.count(entry.first))continue;
        if(rule.kind==MonsterRule::PhantomOwner&&!audit.seen.count(rule.value))continue;
        payload.w_u64(entry.first);
        payload.w_u8(u8(rule.kind));
        payload.w_u64(rule.value);
        ++count;
    }
    if(!count)return;
    stream.open_chunk(ruleChunk);
    stream.w_u32(audit.hash);
    stream.w_u32(count);
    stream.w_u32(crc32(payload.pointer(),payload.size()));
    stream.w(payload.pointer(),payload.size());
    stream.close_chunk();
    Msg("* GRE monster orders: saved %u",count);
}
static bool readRules(IReader& stream,const Audit& audit,const Index& index,
                      const CALifeObjectRegistry::OBJECT_REGISTRY& objects,Rules& pending){
    const u32 bytes=stream.find_chunk(ruleChunk);
    if(!bytes)return true;
    if(bytes<12||stream.elapsed()<0||bytes>u32(stream.elapsed())||stream.r_u32()!=audit.hash)return false;
    const u32 count=stream.r_u32(),checksum=stream.r_u32();
    if(!count||count>audit.seen.size()||bytes!=12+17*count||checksum!=crc32(stream.pointer(),bytes-12))return false;
    const auto section=[&](u64 key,const char* cls)->const char*{
        const auto it=objects.find(index.resolve(key));
        if(it==objects.end()||!it->second)return nullptr;
        const char* name=*it->second->s_name;
        return name&&pSettings->line_exist(name,"class")&&!xr_strcmp(pSettings->r_string(name,"class"),cls)?name:nullptr;
    };
    for(u32 i=0;i<count;++i){
        const u64 key=stream.r_u64();
        const MonsterRule kind=MonsterRule(stream.r_u8());
        const u64 value=stream.r_u64();
        if(!value||!audit.seen.count(key)||!pending.emplace(key,Rule{kind,value}).second)return false;
        switch(kind){
        case MonsterRule::Pack:{
            const auto* dog=section(key,"SM_DOG_P");
            if(!dog||!pSettings->line_exist(dog,"Phantoms_Count")||
               value>2u+pSettings->r_u8(dog,"Phantoms_Count"))return false;
            break;
        }
        case MonsterRule::Form:
            if(value>2||!section(key,"SM_POLTR"))return false;
            break;
        case MonsterRule::PhantomOwner:
            if(!section(key,"SM_DOG_F")||!section(value,"SM_DOG_P"))return false;
            break;
        default:return false;
        }
    }
    Msg("* GRE monster orders: loaded %u",count);
    return true;
}
static bool write(IWriter& stream,u64 clock){
    capturing=false;
    finishReferences();
    Audit audit(live.next,clock);
    for(const auto& row:rows){
        if(!audit.add(row,live.next)){
            Msg("! Gamma registry: invalid binding at slot %u",unsigned(row.slot));
            return false;
        }
    }
    if(!audit.actor)return false;
    stream.open_chunk(chunk);
    stream.w_u64(live.next);
    stream.w_u64(clock);
    stream.w_u32(u32(rows.size()));
    for(const auto& row:rows){
        stream.w_u16(row.slot);stream.w_u64(row.id);
        stream.w_u64(row.owner);stream.w_u32(row.section);
    }
    stream.w_u32(audit.hash);
    stream.close_chunk();
    if(strstr(Core.Params,"-gamma_gre")&&!GammaJoltSave::write(stream,audit.hash,audit.seen))return false;
    if(saveTargets)writeRules(stream,audit);
    audit.report("saved",clock);
    return true;
}
// Run immediately after native object deserialization, before script callbacks.
// Validate the owner graph, time and types before replacing the active index.
static bool read(IReader& stream,const CALifeObjectRegistry::OBJECT_REGISTRY& objects,u64 clock){
    const u32 bytes=stream.find_chunk(chunk);
    if(bytes<24||stream.tell()>stream.length()||bytes>u32(stream.length()-stream.tell()))return false;
    Index restored;
    restored.next=stream.r_u64();
    const u64 time=stream.r_u64();
    const u32 count=stream.r_u32();
    if(time!=clock||count!=objects.size()||count>none||bytes!=24+22*count||
       restored.next<first||restored.next==u64(-1))return false;
    Audit audit(restored.next,clock);
    for(u32 i=0;i<count;++i){
        Row row{stream.r_u16(),stream.r_u64(),stream.r_u64(),stream.r_u32()};
        const auto entry=objects.find(row.slot);
        if(entry==objects.end()||!entry->second)return false;
        const auto& obj=*entry->second;
        if(obj.ID!=row.slot||type(*obj.s_name)!=row.section)return false;
        const u64 parent=restored.find(obj.ID_Parent);
        if((obj.ID_Parent!=none&&!parent)||parent!=row.owner||!audit.add(row,restored.next)||
           !restored.bySlot.emplace(row.slot,row.id).second||
           !restored.byId.emplace(row.id,row.slot).second)return false;
    }
    if(!audit.actor||stream.r_u32()!=audit.hash)return false;
    if(strstr(Core.Params,"-gamma_smoke")){
        Index probe;
        for(unsigned i=0;i<70000;++i){
            if(probe.issue(7)!=first+i||probe.find(7)!=first+i)return false;
            if(probe.resolve(first+i)!=7)return false;
            probe.release(7);
            if(probe.resolve(first+i)!=none)return false;
        }
        Msg("* Gamma registry: slot reuse 70000");
    }
    Rules pending;
    if(strstr(Core.Params,"-gamma_gre")&&!readRules(stream,audit,restored,objects,pending)){
        Msg("! GRE monster orders: bad checkpoint");
        return false;
    }
    if(strstr(Core.Params,"-gamma_gre")&&!GammaJoltSave::read(stream,audit.hash,audit.seen)){
        Msg("! GRE Jolt: invalid physics chunk");
        return false;
    }
    if(strstr(Core.Params,"-gamma_gre")){
        if(restored.next<nextUnused)restored.next=nextUnused;
        nextUnused=restored.next;
        for(const auto& entry:restored.bySlot)remember(entry.first,entry.second);
    }
    orders.swap(pending);
    live=std::move(restored);
    if(Replay::enabled()&&!Replay::trace().write(objects,nullptr))Msg("! Gamma replay: invalid restore");
    audit.report("loaded",clock);
    return true;
}
}
