#pragma once
// xrGame main thread. A network slot is a lookup key only for this session.
namespace GammaRegistry {
    void newGame();
    void bind(u16 slot);
    void release(u16 slot);
    u64 identity(u16 slot);
    u16 resolve(u64 id);
    // Zero means no authored order. Counts are stored +2 to retain explicit AI (-1).
    enum class MonsterRule:u8 { Pack=1, Form=2, PhantomOwner=3 };
    u64 monsterRule(u16 slot,MonsterRule kind);
    bool setMonsterRule(u16 slot,MonsterRule kind,u64 value);
    // Valid only for the object table being serialized or deserialized.
    u64 checkpointIdentity(u16 slot);
    bool use();
    void gateScript();
    void replayFrame();
    void testScripts(u16 zaton,u16 jupiter,u16 child);
    void capture(u16 slot,u16 parent,const char* section);
}
