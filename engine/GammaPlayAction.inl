#include "GammaPlayAction.h"
#include "ActorCondition.h"
#include "WeaponMagazined.h"
#include "relation_registry.h"
#include "memory_manager.h"
#include "enemy_manager.h"
#include "visual_memory_manager.h"
#include "game_sv_single.h"
#include "alife_time_manager.h"
#include "date_time.h"

#include "GammaRegistry.h"
#include "GameTaskManager.h"
#include "GameTask.h"
#include "map_location.h"
#include "ai_object_location.h"

// Native online spawn path used by CALifeSimulator. It submits M_SPAWN to
// the server, instead of constructing a second client-side inventory item.
extern CSE_Abstract *CALifeSimulator__spawn_item2(CALifeSimulator *,LPCSTR,const Fvector &,u32,GameGraph::_GRAPH_ID,ALife::_OBJECT_ID);

namespace GammaInventory {
using Op=GammaPlay::InventoryOp;
using Order=GammaPlay::InventoryOrder;
struct Transfer {
    Order order{};
    unsigned token=0,started=0;
    bool returning=false;
};
static Transfer pending;

static bool matches(const Order &o){
    return o.playerKey&&o.playerKey==GammaRegistry::identity(0)&&
        o.itemKey&&o.item<65535&&o.itemKey==GammaRegistry::identity(u16(o.item))&&
        o.npcKey&&o.npc<65535&&o.npcKey==GammaRegistry::identity(u16(o.npc));
}
static bool supported(const char *name){
    if(!pSettings->section_exist(name)||!pSettings->line_exist(name,"class")||!pSettings->line_exist(name,"visual"))return false;
    const char *cls=pSettings->r_string(name,"class");
    if(!cls)return false;
    if(!strcmp(cls,"S_FOOD")||!strcmp(cls,"AMMO_S"))return true;
    for(const auto *weapon:{"WP_AK74","WP_ASHTG","WP_BM16","WP_GROZA","WP_HPSA","WP_LR300","WP_PM","WP_SVD","WP_SVU","WP_VAL"}){
        if(!strcmp(cls,weapon))return pSettings->line_exist(name,"ammo_class")&&pSettings->line_exist(name,"ammo_mag_size");
    }
    return false;
}
static void send(u16 event,u16 owner,u16 item){
    NET_Packet packet;
    CGameObject::u_EventGen(packet,event,owner);
    packet.w_u16(item);
    CGameObject::u_EventSend(packet);
}
static bool holds(const CInventoryOwner *owner,const CInventoryItem *item){
    const auto &items=owner->inventory().m_all;
    return std::find(items.begin(),items.end(),item)!=items.end();
}
static bool payable(CInventoryOwner *seller,CInventoryOwner *buyer,unsigned price){
    return price<=2147483647u&&buyer->get_money()>=price&&seller->get_money()<=2147483647u-price;
}
static const char *request(const Order &o,GammaPlay::Reply &out){
    if(!g_pGameLevel||!Level().bReady||!OnServer()||!IsGameTypeSingle()||!ai().get_alife()||
       !o.playerKey||o.playerKey!=GammaRegistry::identity(0))return "Player unavailable";
    auto *actor=smart_cast<CActor*>(Level().Objects.net_Find(0));
    if(!actor||actor->getDestroy()||!actor->g_Alive())return "No live player";
    if(o.op==Op::Equip){
        if(!o.slot||o.slot>5)return "Invalid slot";
        auto *item=actor->inventory().ItemFromSlot(u16(o.slot));
        if(!item||item->object().getDestroy())return "Empty slot";
        sprintf_s(out.text,"%u",unsigned(item->object().ID()));
        actor->inventory().Activate(u16(o.slot));
        return nullptr;
    }
    if(o.op==Op::Find||o.op==Op::Give){
        if(!o.section[0]||o.section[sizeof(o.section)-1]||strspn(o.section,"_ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789")!=strlen(o.section))return "Invalid section";
        if(o.op==Op::Find){
            for(auto *item:actor->inventory().m_all){
                if(item&&!item->object().getDestroy()&&!strcmp(*item->object().cNameSect(),o.section)){
                    sprintf_s(out.text,"%u",unsigned(item->object().ID()));
                    return nullptr;
                }
            }
            strcpy_s(out.text,"-1");
            return nullptr;
        }
        if(!supported(o.section))return "Unsupported item class or incomplete section";
        auto *game=Level().Server?smart_cast<game_sv_Single*>(Level().Server->game):nullptr;
        if(!game||&game->alife()!=ai().get_alife())return "A-Life session unavailable";
        auto *created=CALifeSimulator__spawn_item2(&game->alife(),o.section,actor->Position(),
            actor->ai_location().level_vertex_id(),actor->ai_location().game_vertex_id(),actor->ID());
        if(!created||created->ID_Parent!=actor->ID())return "Creation failed";
        sprintf_s(out.text,"%u",unsigned(created->ID));
        return nullptr;
    }
    if((o.op!=Op::Buy&&o.op!=Op::Sell)||pending.token||!matches(o))return "Trade identities changed";
    auto *npc=smart_cast<CAI_Stalker*>(Level().Objects.net_Find(u16(o.npc)));
    auto *item=smart_cast<CInventoryItem*>(Level().Objects.net_Find(u16(o.item)));
    if(!npc||npc->getDestroy()||!npc->g_Alive()||!npc->IsTradeEnabled()||
       !item||item->IsQuestItem()||item->object().getDestroy())return "Trade unavailable";
    if(actor->Position().distance_to_sqr(npc->Position())>25.f)return "Too far away";
    CInventoryOwner *seller=actor,*buyer=npc;
    if(o.op==Op::Buy)std::swap(seller,buyer);
    auto *record=ai().alife().objects().object(u16(o.item),true);
    auto *parent=item->object().H_Parent();
    if(!record||record->ID_Parent!=seller->object_id()||!parent||parent->ID()!=seller->object_id()||
       !holds(seller,item)||holds(buyer,item)||!buyer->inventory().CanTakeItem(item))return "Ownership or capacity mismatch";
    if(!payable(seller,buyer,o.price))return "Insufficient funds or wallet limit";
    pending.order=o;pending.token=out.token;pending.started=Device.dwTimeGlobal;
    send(GE_TRADE_SELL,seller->object_id(),u16(o.item));
    send(GE_TRADE_BUY,buyer->object_id(),u16(o.item));
    return nullptr;
}

static void finish(const char *reason,CActor *actor=nullptr,CAI_Stalker *npc=nullptr){
    GammaPlay::Reply out{};
    out.token=pending.token;
    if(reason){out.status=-1;strcpy_s(out.text,reason);}
    else sprintf_s(out.text,"%u|%u|%u",pending.order.op==Op::Buy?0u:pending.order.npc,actor->get_money(),npc->get_money());
    pending=Transfer{};
    GammaPlayActive->reply(GammaPlayActive->self,&out);
}

// Keep the FIFO ordered until both inventories and the A-Life registry agree.
// Do not retain any entity pointer across ticks or charge for an unconfirmed item.
static void settle(){
    if(!pending.token)return;
    const auto &o=pending.order;
    if(!ai().get_alife()||!matches(o))return finish("Trade identities changed");
    auto *record=ai().alife().objects().object(u16(o.item),true);
    auto *actor=smart_cast<CActor*>(Level().Objects.net_Find(0));
    auto *npc=smart_cast<CAI_Stalker*>(Level().Objects.net_Find(u16(o.npc)));
    auto *item=smart_cast<CInventoryItem*>(Level().Objects.net_Find(u16(o.item)));
    if(!record||!actor||!npc||!item||item->object().getDestroy()||actor->getDestroy()||npc->getDestroy())return finish("Trade participant disappeared");
    CInventoryOwner *seller=actor,*buyer=npc;
    if(o.op==Op::Buy)std::swap(seller,buyer);
    auto *parent=item->object().H_Parent();
    const bool expired=Device.dwTimeGlobal-pending.started>5000u;
    if(pending.returning){
        if(record->ID_Parent==seller->object_id()&&parent&&parent->ID()==seller->object_id()&&holds(seller,item))return finish("Trade cancelled and item returned");
        if(expired)finish("Item return not confirmed");
        return;
    }
    if(record->ID_Parent==buyer->object_id()&&parent&&parent->ID()==buyer->object_id()&&holds(buyer,item)&&!holds(seller,item)){
        if(actor->g_Alive()&&npc->g_Alive()&&payable(seller,buyer,o.price)){
            if(o.price){
                buyer->set_money(buyer->get_money()-o.price,true);
                seller->set_money(seller->get_money()+o.price,true);
            }
            return finish(nullptr,actor,npc);
        }
        pending.returning=true;pending.started=Device.dwTimeGlobal;
        send(GE_TRADE_SELL,buyer->object_id(),u16(o.item));
        send(GE_TRADE_BUY,seller->object_id(),u16(o.item));
    }else if(expired){
        if(!parent&&record->ID_Parent==u16(-1)&&!holds(seller,item)&&seller->inventory().CanTakeItem(item)){
            pending.returning=true;pending.started=Device.dwTimeGlobal;
            send(GE_TRADE_BUY,seller->object_id(),u16(o.item));
        }else finish("Ownership not confirmed");
    }
}
}

void GammaPlayResetTrigger(){
    gammaTrigger.pressed=false;
    GammaInventory::pending=GammaInventory::Transfer{};
}

static const char* GammaClock(const GammaPlay::Intent& in,GammaPlay::Reply& out){
    if(!Level().game)return "Game clock unavailable";
    if(in.action!=GammaPlay::Action::Clock){
        if(!OnServer()||!Level().Server||!Level().Server->game)return "Server clock unavailable";
        auto* server=Level().Server->game;
        if(in.action==GammaPlay::Action::Rate){
            if(in.scalar<.1f||in.scalar>100.f)return "Invalid time factor";
            server->SetGameTimeFactor(in.scalar);
        }else{
            auto* game=smart_cast<game_sv_Single*>(server);
            if(!game||!ai().get_alife()||!g_pGamePersistent||in.value<0||in.value>1440)return "Cannot advance clock";
            const unsigned seconds=unsigned(in.value)*60;
            g_pGamePersistent->Environment().ChangeGameTime(float(seconds));
            game->alife().time_manager().change_game_time(seconds*1000u);
        }
    }
    u32 y,m,d,h,minutes,s,ms;
    split_time(Level().GetGameTime(),y,m,d,h,minutes,s,ms);
    sprintf_s(out.text,"%u|%u|%.9g",h,minutes,Level().GetGameTimeFactor());
    return nullptr;
}

static const char* GammaAction(const GammaPlay::Intent& in,GammaPlay::Reply& out){
    using Action=GammaPlay::Action;
    if(!g_pGameLevel||in.id>=65535||!_valid(in.scalar))return "Invalid command";
    if(in.action==Action::Clock||in.action==Action::Advance||in.action==Action::Rate)return GammaClock(in,out);
    if(!in.targetKey||in.targetKey!=GammaRegistry::identity(u16(in.id)))return "Missing or replaced A-Life target";
    if(in.action==Action::ServerStalker||in.action==Action::Travel||in.action==Action::Standing){
        const auto* sim=ai().get_alife();
        if(!sim||!in.id)return "A-Life unavailable";
        auto* npc=smart_cast<CSE_ALifeHumanStalker*>(sim->objects().object(u16(in.id),true));
        auto* player=smart_cast<CSE_ALifeTraderAbstract*>(sim->objects().object(0,true));
        if(!npc||!player||npc->ID_Parent!=u16(-1))return "Expected a server stalker and player";
        auto* trader=static_cast<CSE_ALifeTraderAbstract*>(npc);
        const char* community=trader->CommunityName();
        if(!community||strlen(community)>128||strchr(community,'|'))return "Invalid server community";
        if(in.action!=Action::ServerStalker&&!npc->g_Alive())return "Dead stalker";
        if(in.action==Action::Travel){
            if(in.scalar<0||in.scalar>30||!_valid(in.secondary)||in.secondary<0||in.secondary>30)return "Invalid travel speed";
            npc->m_fGoingSpeed=in.scalar;
            npc->m_fCurrentLevelGoingSpeed=in.secondary;
        }else if(in.action==Action::Standing){
            if(in.value<0||in.value>100000||in.scalar< -1000||in.scalar>1000)return "Invalid rank or goodwill";
            trader->SetRank(in.value);
            RELATION_REGISTRY().ForceSetGoodwill(npc->ID,0,int(in.scalar));
        }
        auto& relations=RELATION_REGISTRY();
        const int total=relations.GetGoodwill(npc->ID,0)+relations.GetCommunityGoodwill(trader->Community(),0)
                       +relations.GetCommunityRelation(trader->Community(),player->Community());
        sprintf_s(out.text,"%s|%s|%s|%d|%d|%.9g|%.9g|%d",npc->m_bOnline?"true":"false",npc->g_Alive()?"true":"false",
                  community,int(trader->Rank()),npc->m_smart_terrain_id==u16(-1)?-1:int(npc->m_smart_terrain_id),
                  npc->m_fGoingSpeed,npc->m_fCurrentLevelGoingSpeed,total);
        return nullptr;
    }
    if(in.action==Action::Policy){
        // Offline residents have no level object. Resolve the server record first.
        const auto* sim=ai().get_alife();
        auto* resident=sim?sim->objects().object(u16(in.id),true):nullptr;
        if(!resident||!in.id||resident->ID_Parent!=u16(-1)||in.value<1||in.value>3)return "Invalid A-Life policy";
        const bool online=(in.value&1)!=0,offline=(in.value&2)!=0;
        resident->can_switch_online(online);
        resident->can_switch_offline(offline);
        sprintf_s(out.text,"%s|%s|%s",resident->m_bOnline?"true":"false",online?"true":"false",offline?"true":"false");
        return nullptr;
    }
    auto* o=Level().Objects.net_Find(u16(in.id));
    if(!o||o->getDestroy())return "Object is not online";
    auto* actor=smart_cast<CActor*>(o);
    switch(in.action){
    case Action::Stalker:
    case Action::Goodwill:
    case Action::Behavior:{
        auto* npc=smart_cast<CAI_Stalker*>(o);
        auto* owner=smart_cast<CInventoryOwner*>(o);
        auto* player=smart_cast<CActor*>(Level().Objects.net_Find(0));
        if(!npc||!owner||!player||player->getDestroy())return "Missing player or online stalker";
        if(in.action!=Action::Stalker&&!npc->g_Alive())return "NPC is dead";
        if(in.action==Action::Behavior){
            auto* observer=smart_cast<CScriptEntity*>(o);
            if(!observer||in.value<0||in.value>7)return "Invalid behavior flags";
            if(in.value&1)owner->EnableTalk();else owner->DisableTalk();
            if(in.value&2)owner->EnableTrade();else owner->DisableTrade();
            auto& memory=npc->get_memory();
            memory.visual().enable((in.value&4)!=0);
            const auto* enemy=memory.get_enemy().selected();
            sprintf_s(out.text,"%s|%s|%s|%d|%s",owner->IsTalkEnabled()?"true":"false",
                owner->IsTradeEnabled()?"true":"false",memory.visual().enabled()?"true":"false",
                enemy?int(enemy->ID()):-1,observer->CheckObjectVisibility(player)?"true":"false");
            return nullptr;
        }
        const auto community=owner->CharacterInfo().Community().id();
        if(!*community||strlen(*community)>128||strchr(*community,'|'))return "Invalid NPC community";
        if(in.action==Action::Goodwill){
            if(in.value< -1000||in.value>1000)return "Invalid goodwill";
            RELATION_REGISTRY().ChangeGoodwill(owner->object_id(),player->ID(),in.value);
        }
        const int relation=RELATION_REGISTRY().GetGoodwill(owner->object_id(),player->ID());
        sprintf_s(out.text,"%s|%d|%s",*community,relation,npc->g_Alive()?"true":"false");
        return nullptr;
    }
    case Action::Player:{
        if(!actor)return "No active player";
        const auto& c=actor->conditions();
        sprintf_s(out.text,"%.9g|%.9g|%.9g|%.9g|%u|%s",actor->GetfHealth(),c.GetPower(),c.GetSatiety(),
                  c.GetRadiation(),actor->get_money(),actor->g_Alive()?"true":"false");
        return nullptr;
    }
    case Action::Wallet:{
        if(!actor)return "No active player";
        const long long total=static_cast<long long>(actor->get_money())+in.value;
        if(total<0||total>2147483647)return "Insufficient funds or wallet limit";
        actor->set_money(u32(total),true);
        sprintf_s(out.text,"%u",actor->get_money());
        return nullptr;
    }
    case Action::Inventory:{
        auto* owner=smart_cast<CInventoryOwner*>(o);
        if(!owner||in.value<0||in.value>65535)return "Invalid inventory";
        const auto& items=owner->inventory().m_all;
        unsigned first=unsigned(in.value);
        int used=sprintf_s(out.text,"%u|%u",unsigned(items.size()),first);
        for(unsigned i=first;i<items.size()&&i<first+16;++i){
            if(!items[i])return "Missing inventory item";
            auto& obj=items[i]->object();
            const char* section=*obj.cNameSect();
            if(!section||strlen(section)>100||strchr(section,'|'))return "Invalid inventory section";
            used+=sprintf_s(out.text+used,sizeof(out.text)-used,"|%u|%s",unsigned(obj.ID()),section);
        }
        return nullptr;
    }
    case Action::Health:{
        auto* entity=smart_cast<CEntityAlive*>(o);
        if(!entity||!entity->g_Alive()||in.scalar< -1||in.scalar>1)return "Invalid health change";
        float target=entity->GetfHealth()+in.scalar;
        clamp(target,-.01f,1.f);
        entity->SetfHealth(target);
        sprintf_s(out.text,"%.9g",entity->GetfHealth());
        return nullptr;
    }
    case Action::Item:{
        auto* item=smart_cast<CInventoryItem*>(o);
        if(!item||in.scalar>1||(in.scalar<0&&in.scalar!=-1))return "Invalid inventory item";
        if(in.scalar>=0)item->ChangeCondition(in.scalar-item->GetCondition());
        sprintf_s(out.text,"%d|%s|%.9g|%u|%.9g|%s",o->H_Parent()?int(o->H_Parent()->ID()):-1,
                  *o->cNameSect(),item->GetCondition(),item->Cost(),item->Weight(),item->IsQuestItem()?"true":"false");
        return nullptr;
    }
    case Action::Magazine:{
        auto* gun=smart_cast<CWeaponMagazined*>(o);
        if(!gun||gun->IsGrenadeMode()||gun->GetAmmoMagSize()<=0)return "Expected a firearm in normal mode";
        if(in.value< -1||in.value>gun->GetAmmoMagSize())return "Magazine overflow";
        if(in.value>=0)gun->SetAmmoElapsed(in.value);
        sprintf_s(out.text,"%d|%d|%u|%.9g",gun->GetAmmoElapsed(),gun->GetAmmoMagSize(),
                  unsigned(gun->GetAmmoType()),gun->GetCondition());
        return nullptr;
    }
    case Action::Active:
    case Action::Trigger:{
        if(!actor)return "No active player";
        auto* gun=smart_cast<CWeaponMagazined*>(actor->inventory().ActiveItem());
        if(in.action==Action::Active){
            if(!gun)strcpy_s(out.text,"-1|-1|false");
            else sprintf_s(out.text,"%u|%u|%s",unsigned(gun->ID()),gun->GetState(),
                           gun->GetState()==0&&gun->GetAmmoElapsed()>0?"true":"false");
            return nullptr;
        }
        if(!gun||gun->GetState()!=0)return "No ready firearm";
        if(actor!=smart_cast<CActor*>(Level().CurrentControlEntity()))return "No player control";
        const unsigned id=gun->ID();
        if(const char* error=GammaTrigger(in.value))return error;
        sprintf_s(out.text,"%u",id);
        return nullptr;
    }
    default:return "Unknown action";
    }
}

static const char* GammaTaskCommand(const GammaPlay::TaskOrder& order,GammaPlay::Reply& out){
    using Op=GammaPlay::TaskOp;
    if(!g_pGameLevel||!order.playerKey||GammaRegistry::identity(0)!=order.playerKey)return "Player changed";
    auto& manager=Level().GameTaskManager();
    CGameTask* task=nullptr;
    unsigned count=0;
    for(const auto& row:manager.GetGameTasks()){
        if(!row.game_task||!row.task_id.size()||row.game_task->GetTaskState()!=eTaskStateInProgress)continue;
        if(order.op==Op::At?count==order.index:!strcmp(*row.task_id,order.name))task=row.game_task;
        ++count;
    }
    if(!task){
        if(order.op!=Op::At)return "Task is not active";
        sprintf_s(out.text,"%u||0000000000000000|-1",count);
        return nullptr;
    }
    const shared_str taskName=task->m_ID;
    const char* name=*taskName;
    if(!name||!*name||strlen(name)>=sizeof(order.name)||strchr(name,'|'))return "Unsupported task ID";
    if(order.op==Op::Bind){
        const auto slot=GammaRegistry::resolve(order.targetKey);
        if(!order.targetKey||slot==u16(-1)||GammaRegistry::identity(slot)!=order.targetKey)return "Task target removed";
        if(task->GetMapObjectID()!=slot||!task->LinkedMapLocation()){
            const shared_str type=task->m_map_location.size()?task->m_map_location:shared_str("secondary_task_location");
            task->ChangeMapLocation(*type,slot);
        }
    }else if(order.op==Op::Clear){
        task->RemoveMapLocations(false);
    }
    const u16 slot=task->GetMapObjectID();
    const auto key=GammaRegistry::identity(slot);
    if(order.op==Op::Bind&&(key!=order.targetKey||!task->LinkedMapLocation()||
        task->LinkedMapLocation()->ObjectID()!=slot))return "Task marker not attached";
    sprintf_s(out.text,"%u|%s|%016llx|%d",count,name,key,slot==u16(-1)?-1:int(slot));
    return nullptr;
}
