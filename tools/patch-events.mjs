// Each hook extends the native emission point. Keep AXR's single-object
// callback slot available for the binder that already owns it.
export const eventHeader=[/#include "(?:stdafx|pch_script).h"/i,s=>s+'\n#include "GammaEvents.h"'];
export const hudEvents=[
  eventHeader,
  // Complete a cancelled transition on the next HUD tick, outside the Lua
  // handler and the weapon state change that requested the motion.
  [/void CHudItem::UpdateCL\(\)\s*\{/,s=>s+`
    if(m_bStopAtEndAnimIsRunning && !m_current_motion_def && m_dwMotionEndTm==0){
        m_bStopAtEndAnimIsRunning=false;
        OnAnimationEnd(m_startedMotionState);
        return;
    }`],
  ...['PlayHUDMotion','PlayHUDMotionNew'].map(method=>[
    new RegExp('u32 CHudItem::'+method+'\\([^)]*\\)\\s*\\{[^{}]*?u32 anim_time\\s*= PlayHUDMotion_noCB\\(M, bMixIn, speed\\);'),
    s=>s.replace(/u32 anim_time[\s\S]*/,`
    shared_str selected=M;
    if(HudItemData()){
        if(!GammaEvents::motion(&object(),selected)){
            StopCurrentAnimWithoutCallback();
            m_current_motion=M;
            m_startedMotionState=state;
            m_bStopAtEndAnimIsRunning=true;
            return 0;
        }
        if(selected!=M && !isHUDAnimationExist(selected.c_str()))selected=M;
    }
    u32 anim_time=PlayHUDMotion_noCB(selected, bMixIn, speed);`)
  ])
];
export const ownerEvents=[
  eventHeader,
  ...[['OnItemTake','actor_on_item_take'],['OnItemDrop','actor_on_item_drop'],
      ['ItemToSlot','actor_item_to_slot'],['ItemToRuck','actor_item_to_ruck'],['ItemToBelt','actor_item_to_belt']]
    .map(([native,name])=>[new RegExp('object->callback\\(GameObject::e'+native+'\\)\\(inventory_item->object\\(\\).lua_game_object\\(\\)\\);'),
      s=>s+'\n    GammaEvents::actor("'+name+'",object,&inventory_item->object());'])
];
export function patchEvents(patch,put,read){
  for(const file of ['GammaEvents.h','GammaEvents.inl'])put('../xrGame/'+file,read('engine/'+file));
  put('../xrGame/GammaEvents.inc',Buffer.from('R"events('+read('engine/GammaEvents.lua','utf8')+')events"'));
  patch('../xrServerEntities/script_engine.cpp',[
    [/process_file_if_exists\s*\("_G",false\);/,s=>s+
      '\n#ifdef XRGAME_EXPORTS\n    extern void GammaInstallEvents(lua_State*);\n    GammaInstallEvents(lua());\n#endif']
  ]);
  patch('../xrGame/script_binder_object_wrapper.h',[
    [/class CScriptBinderObjectWrapper\s*:[^{]+\{/,s=>s+'\n    bool gammaFirstUpdate=true;']
  ]);
  patch('../xrGame/game_cl_base.cpp',[eventHeader,
    [/void game_cl_GameState::SendPickUpEvent\([^)]*\)\s*\{\s*CObject\*\s*O\s*=\s*Level\(\).Objects.net_Find\s*\(ID_what\);/,
      s=>s+'\n    if(!O||!GammaEvents::pickup(ID_who,O))return;']
  ]);
  patch('../xrGame/ai/stalker/ai_stalker_fire.cpp',[
    [/#include "pch_script.h"/,s=>s+'\n#include "../../GammaEvents.h"'],
    [/void CAI_Stalker::Hit\(SHit\* pHDS\)\s*\{/,s=>s+'\n    if(!GammaEvents::beforeHit(this,*pHDS,true))return;']
  ]);
  patch('../xrGame/Level_input.cpp',[eventHeader,
    ...[['Press','on_before_key_press','on_key_press'],['Hold','on_before_key_hold','on_key_hold'],
        ['Release','','on_key_release']].map(([native,before,after])=>[
      new RegExp('g_actor->callback\\(GameObject::eKey'+native+'\\)\\(key\\);'),
      s=>'{\n        if(!GammaEvents::key("'+before+'","'+after+'",key,get_binded_action(key),g_bDisableAllInput))return;\n        '+s+'\n    }'])
  ]);
  const fired=[/object->callback\(GameObject::eOnWeaponFired\)\(object->lua_game_object\(\), this->lua_game_object\(\), iAmmoElapsed\);/,
    s=>'{\n            '+s+'\n            GammaEvents::fired(object,this);\n        }'];
  patch('../xrGame/WeaponMagazined.cpp',[eventHeader,fired,
    ...[['In','in'],['Out','out']].map(([native,name])=>[
      new RegExp('object->callback\\(GameObject::eOnWeaponZoom'+native+'\\)\\(object->lua_game_object\\(\\), this->lua_game_object\\(\\)\\);'),
      s=>'{\n        '+s+'\n        GammaEvents::actor("actor_on_weapon_zoom_'+name+'",object,this);\n    }'])
  ]);
  patch('../xrGame/WeaponMagazinedWGrenade.cpp',[eventHeader,fired]);
  patch('../xrGame/actor_communication.cpp',[eventHeader,
    [/callback\(GameObject::eInventoryInfo\)\(lua_game_object\(\), \*info_id\);/,
      s=>s+'\n    GammaEvents::info(this,*info_id);']
  ]);
  patch('../xrGame/Inventory.cpp',[eventHeader,
    [/Actor\(\)->callback\(GameObject::eUseObject\)\(\(smart_cast<CGameObject\*>\(pIItem\)\)->lua_game_object\(\)\);/,
      s=>'{\n        '+s+'\n        GammaEvents::actor("actor_on_item_use",Actor(),smart_cast<CGameObject*>(pIItem));\n    }']
  ]);
}
