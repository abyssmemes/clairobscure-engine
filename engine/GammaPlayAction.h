#pragma once
namespace GammaPlay {
// One discriminated, fixed-size request in the same FIFO as scripts and A-Life.
constexpr int nativeRequest=-2;
constexpr int inventoryRequest=-3;
constexpr int taskRequest=-4;
constexpr int travelRequest=-5;
struct TravelOrder {
    unsigned long long actor=0;
    char save[26]={},tag[18]={},level[64]={};
    float x=0,y=0,z=0,radius=0;
};
enum class TaskOp:unsigned { At, Read, Bind, Clear };
struct TaskOrder {
    TaskOp op;
    unsigned index=0;
    unsigned long long playerKey=0,targetKey=0;
    char name[128]={};
};
enum class InventoryOp:unsigned { Find, Give, Equip, Buy, Sell };
struct InventoryOrder {
    InventoryOp op;
    unsigned npc=0,item=0,slot=0,price=0;
    unsigned long long playerKey=0,npcKey=0,itemKey=0;
    char section[64]={};
};
enum class Action:unsigned { Player, Wallet, Inventory, Health, Item, Magazine, Active, Trigger,
    Clock, Advance, Rate, Stalker, Goodwill, Behavior, Policy, ServerStalker, Travel, Standing };
struct Intent { Action action; unsigned id; int value; float scalar; float secondary=0; unsigned long long targetKey=0; };
}
