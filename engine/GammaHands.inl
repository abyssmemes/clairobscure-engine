// Included once in player_hud.cpp. R4 uses separate left/right hand rigs.
#include "GammaHands.h"
#include "GammaEvents.h"
#include "script_game_object.h"
namespace GammaHands {
struct Slot {
    u64 serial=0;
    shared_str key;
    IRenderVisual* visual=nullptr;
    Fmatrix transform;
    int bone=-1;
    float scale=1.f;
    bool logged=false;
    void release(){
        if(visual)::Render->model_Delete(visual);
        visual=nullptr;
        key=nullptr;
        serial=0;
        bone=-1;
        scale=1.f;
        logged=false;
    }
};
static Slot slots[16];
static u64 serial=0;
static bool active=false;
static float blend=0.f;
static u32 frame=u32(-1);

static Slot* find(u64 id){
    if(id)for(auto& slot:slots)if(slot.serial==id)return &slot;
    return nullptr;
}
bool Attachment::valid()const{return find(serial)!=nullptr;}
bool Attachment::type(int mode){return mode==0 && valid();}
bool Attachment::bone(int index){
    auto* slot=find(serial);
    if(!slot||index<0||index>=int(u16(-1)))return false;
    slot->bone=index;
    return true;
}
bool Attachment::scale(float factor){
    auto* slot=find(serial);
    if(!slot||!_valid(factor)||factor<=0.f||factor>100.f)return false;
    slot->scale=factor;
    return true;
}
static bool owner(CScriptGameObject* self,LPCSTR key){
    return self&&key&&*key&&strlen(key)<128&&Actor() && &self->object()==Actor();
}
bool remove(CScriptGameObject* self,LPCSTR key){
    if(!owner(self,key))return false;
    for(auto& slot:slots)if(slot.serial&&!strcmp(slot.key.c_str(),key)){
        slot.release();
        return true;
    }
    return false;
}
Attachment add(CScriptGameObject* self,LPCSTR key,LPCSTR model){
    if(!owner(self,key)||!g_player_hud||!model||!*model||strlen(model)>220||
        *model=='\\'||*model=='/'||strstr(model,"..")||strchr(model,':'))return {};
    Slot* target=nullptr;
    for(auto& slot:slots){
        if(slot.serial&&!strcmp(slot.key.c_str(),key)){target=&slot;break;}
        if(!target&&!slot.serial)target=&slot;
    }
    if(!target)return {};
    string256 path;
    strcpy_s(path,model);
    const char* extension=strrchr(path,'.');
    if(!extension)strcat_s(path,".ogf");
    else if(_stricmp(extension,".ogf"))return {};
    if(!FS.exist("$game_meshes$",path))return {};
    const bool previous=::Render->hud_loading;
    ::Render->hud_loading=true;
    IRenderVisual* visual=::Render->model_Create(path);
    ::Render->hud_loading=previous;
    if(!visual)return {};
    target->release();
    target->serial=++serial;
    target->visual=visual;
    target->key=key;
    return {target->serial};
}
static void render(IKinematics* right,IKinematics* left,const Fmatrix& r,const Fmatrix& l){
    for(auto& slot:slots){
        if(!slot.serial||slot.bone<0)continue;
        const u16 id=u16(slot.bone);
        auto visible=[id](IKinematics* rig){return rig&&id<rig->LL_BoneCount()&&rig->LL_GetBoneVisible(id);};
        auto* rig=visible(right)?right:visible(left)?left:nullptr;
        if(!rig)continue;
        slot.transform.mul_43(rig==right?r:l,rig->LL_GetTransform(id));
        slot.transform.i.mul(slot.scale);
        slot.transform.j.mul(slot.scale);
        slot.transform.k.mul(slot.scale);
        if(auto* k=slot.visual->dcast_PKinematics())k->CalculateBones(TRUE);
        ::Render->set_Transform(&slot.transform);
        ::Render->add_Visual(slot.visual,true);
        if(!slot.logged){
            Msg("* Gamma hand: attached %s bone=%d scale=%.2f",slot.key.c_str(),slot.bone,slot.scale);
            slot.logged=true;
        }
    }
}
void clear(){
    for(auto& slot:slots)if(slot.serial)slot.release();
    active=false;
    blend=0.f;
    frame=u32(-1);
}
bool lowered(){return active;}
void lower(bool enabled){
    if(!Actor()||active==enabled)return;
    active=enabled;
    auto* weapon=smart_cast<CWeapon*>(Actor()->inventory().ActiveItem());
    if(enabled&&weapon){
        weapon->FireEnd();
        if(weapon->IsZoomed())weapon->OnZoomOut();
    }
    Actor()->callback(enabled?GameObject::eOnWeaponLowered:GameObject::eOnWeaponRaised)(weapon?weapon->lua_game_object():(CScriptGameObject*)nullptr);
    GammaEvents::actor(enabled?"actor_on_weapon_lower":"actor_on_weapon_raise",Actor(),weapon);
}
bool raiseForInput(CWeapon* weapon){
    if(!active||!Actor()||smart_cast<CWeapon*>(Actor()->inventory().ActiveItem())!=weapon)return false;
    lower(false);
    return true;
}
static void pose(Fmatrix& transform,CHudItem* item){
    if(frame!=Device.dwFrame){
        frame=Device.dwFrame;
        const float target=active&&item&&smart_cast<CWeapon*>(item)?1.f:0.f;
        blend+=(target-blend)*(1.f-expf(-14.f*Device.fTimeDelta));
    }
    if(blend<.001f||!item||!smart_cast<CWeapon*>(item))return;
    Fmatrix local;
    local.rotateX(.52f*blend);
    local.c.set(.015f*blend,-.075f*blend,-.04f*blend);
    transform.mulB_43(local);
}
}
