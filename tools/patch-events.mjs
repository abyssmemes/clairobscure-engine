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
  // Keep the Lua error before Release resets the stack. No UI or second load.
  put('../xrServerEntities/GammaProfileIni.inl',read('engine/GammaProfileIni.inl'));
  patch('../xrServerEntities/script_ini_file_script.cpp',[
    [/#include "script_ini_file.h"/,s=>s+'\n#include "GammaProfileIni.inl"'],
    [/\/\/\.def\("save_as",\s*&CScriptIniFile::save_as\)/,()=>'.def("save_as", &GammaSaveProfileIni)']
  ]);
  patch('../xrServerEntities/script_storage.cpp',[
    [/void CScriptStorage::reinit\s*\(\)/,s=>'extern "C" __declspec(dllimport) void GammaOpenLuaExtensions(lua_State*);\n'+s],
    [/luajit::open_lib\s*\(lua\(\),\s*LUA_STRLIBNAME,\s*luaopen_string\);/,s=>s+
      '\n\tif (FS.path_exist("$gre_gamma$")) GammaOpenLuaExtensions(lua());'],
    ...['L','lua\\(\\)'].map(state=>[
      new RegExp('if \\(l_iErrorCode\\) \\{\\s*#ifdef DEBUG\\s*print_output\\s*\\('+state+',caScriptName,l_iErrorCode\\);'),
      s=>s.replace('{','{\n        if (FS.path_exist("$gre_gamma$")) {\n'+
        '            const char* error = lua_tostring('+state.replaceAll('\\','')+', -1);\n'+
        '            Msg("! GRE GAMMA Lua %s (%d): %.1024s", caScriptName, l_iErrorCode, error ? error : "non-string error");\n        }')
    ])
  ]);
  patch('../xrServerEntities/script_engine.cpp',[
    // opt-in diagnostics for the native profile probe, with the same
    // namespace lookup and load sequence as ordinary GRE Play.
    [/ai\(\)\.script_engine\(\)\.process_file_if_exists\(lua_tostring\(L,2\),false\);\s*lua_rawget\s*\(L,1\);/,s=>
      'const bool trace = wcsstr(GetCommandLineW(), L"--gre-gamma-world") != nullptr;\n'+
      '\tif (trace) Msg("* GRE autoload request %.128s", lua_tostring(L,2));\n\t'+s+
      '\n\tif (trace) Msg("* GRE autoload result %s", lua_typename(L,lua_type(L,-1)));'],
    [/if \(!warn_if_not_exist && !FS\.exist\(S\)\) \{/,s=>s+
      '\n            if (wcsstr(GetCommandLineW(), L"--gre-gamma-world")) Msg("* GRE script absent %s", S);'],
    [/load_file_into_namespace\(S,\*file_name \? file_name : "_G"\);/,s=>
      'const bool loaded = '+s+'\n\t\tif (wcsstr(GetCommandLineW(), L"--gre-gamma-world") || (!xr_strcmp(file_name, "_G") && FS.path_exist("$gre_gamma$"))) Msg("* GRE GAMMA Lua %s loaded=%d", file_name, int(loaded));'],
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
  const uiHeader=[/#include "(?:stdafx|pch_script).h"/,s=>s+'\n#include "../GammaEvents.h"'];
  // Play owns a relative mouse stream. Desktop coordinates point at the
  // editor, not the view rendered by the embedded game.
  patch('../xrGame/UICursor.cpp',[
    [/#include "stdafx.h"/,s=>s+'\n#include "../xrEngine/GammaPlay.h"'],
    [/m_b_use_win_cursor\s*=\s*\(screen_size_y/,s=>s.replace('= (','= !GammaPlayActive && (')],
    [/vPos\s*=\s*pos;\s*POINT\s+p;/,s=>s.replace('POINT','if(GammaPlayActive)return;\n    POINT')]
  ]);
  // AXR defines the menu exports but omits both from its UI registrator.
  // Register after CUIWindow and the CUIDialogWnd base class.
  patch('../xrGame/ui_export_script.cpp',[
    [/#include "ui\/UIOptionsManagerScript.h"/,s=>s+'\n#include "ui/UIActorMenu.h"\n#include "ui/UIPdaWnd.h"'],
    [/CUIGameCustom::script_register\(L\);/,s=>s+'\n    CUIPdaWnd::script_register(L);\n    CUIActorMenu::script_register(L);']
  ]);
  patch('../xrGame/ui/UIOptionsManagerScript.cpp',[uiHeader,
    [/CUIOptionsItem::GetOptionsManager\(\)->OptionsPostAccept\(\);/,
      s=>s+'\n    GammaEvents::signal("on_option_change");']
  ]);
  patch('../xrGame/ui/UIActorMenu.cpp',[uiHeader,
    [/if \( mode != m_currMenuMode \)\s*\{/,s=>s+`
        const EMenuMode previous=m_currMenuMode;
        const bool oldMonster=previous==mmDeadBodySearch && smart_cast<CBaseMonster*>(m_pPartnerInvOwner);`],
    [/CurModeToScript\(\);/,s=>s+`
        if(previous==mmTrade)GammaEvents::signal("ActorMenu_on_trade_closed");
        if(previous==mmInventory || previous==mmTrade || previous==mmDeadBodySearch)
            GammaEvents::menu(false,oldMonster);
        if(mode==mmInventory || mode==mmTrade || mode==mmDeadBodySearch)
            GammaEvents::menu(true,mode==mmDeadBodySearch && smart_cast<CBaseMonster*>(m_pPartnerInvOwner));
        if(mode==mmTrade)GammaEvents::signal("ActorMenu_on_trade_started");`]
  ]);
  patch('../xrGame/ui/UIActorMenu_action.cpp',[uiHeader,
    // Invoked only when dropping on a different, occupied cell. AXR already
    // handles add-ons and artefact containers inside a bag before this point.
    [/if \( old_owner==new_owner \|\| !old_owner \|\| !new_owner \)/,()=>`if(!old_owner||!new_owner)return false;
    auto gammaDrop=[&](){
        CUICellItem* cell=new_owner->GetCellItemUnderCursor();
        auto* target=cell?static_cast<PIItem>(cell->m_pData):nullptr;
        if(target&&CurrentIItem())
            GammaEvents::drop(&CurrentIItem()->object(),&target->object(),GetListType(old_owner),GetListType(new_owner));
    };
    if(old_owner==new_owner)`],
    [/return false;\s*\}\s*EDDListType t_new\s*=\s*GetListType\(new_owner\);/,s=>'gammaDrop();\n        '+s],
    [/switch\(t_new\)\s*\{\s*case iTrashSlot:/,s=>'gammaDrop();\n    '+s]
  ]);
  patch('../xrGame/Entity.cpp',[eventHeader,
    [/m_killer_id\s*=\s*whoID;/,s=>'if(!GammaEvents::beforeDeath(this,whoID))return;\n    '+s]
  ]);
  patch('../xrGame/UsableScriptObject.cpp',[eventHeader,
    [/pThis->callback\(GameObject::eUseObject\)\(pThis->lua_game_object\(\),who_use->lua_game_object\(\)\);/,
      s=>'GammaEvents::used(pThis,who_use);\n    '+s]
  ]);
  patch('../xrGame/ai/monsters/burer/burer.cpp',[
    [/#include "stdafx.h"/,s=>s+'\n#include "../../../GammaEvents.h"'],
    [/if \( do_weapon_drop \)/,()=>'if(do_weapon_drop && GammaEvents::disarm(this,active_weapon))']
  ]);
  patch('../xrGame/CustomZone.cpp',[eventHeader,
    // A rejected visitor may come into range later. Evaluate again while
    // idle, stopping after the first visitor allowed to wake the zone.
    [/if\(info.zone_ignore == false\)/,()=>'if(!info.zone_ignore && !m_zone_flags.test(eZoneIsActive) &&\n                (m_eZoneState!=eZoneStateIdle || GammaEvents::anomaly(this,pObject)))']
  ]);
  patch('../xrGame/UIGameCustom.cpp',[eventHeader,
    [/if \(!GameConstants::GetDosimeterSlotEnabled\(\)\)\s*HUD_SOUND_ITEM::PlaySound\(zone_type->detect_snds,/,
      s=>s.replace('Enabled())','Enabled() && GammaEvents::detect(pZone))')]
  ]);
  patch('../xrGame/AnomalyDetector.cpp',[eventHeader,
    [/HUD_SOUND_ITEM::PlaySound\(zone_type.detect_snds,[^\r\n]+;/,
      s=>'if(GammaEvents::detect(pZone))'+s]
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
    [/CInfoPortion info_portion;\s*info_portion.Load\(info_id\);\s*AddEncyclopediaArticle\(&info_portion\);\s*info_portion.RunScriptActions\(this\);/,
      s=>'if(!FS.path_exist("$gre_gamma$")){\n        '+s+'\n    }'],
    [/callback\(GameObject::eInventoryInfo\)\(lua_game_object\(\), \*info_id\);/,
      s=>s+'\n    GammaEvents::info(this,*info_id);']
  ]);
  patch('../xrGame/Inventory.cpp',[eventHeader,
    [/Actor\(\)->callback\(GameObject::eUseObject\)\(\(smart_cast<CGameObject\*>\(pIItem\)\)->lua_game_object\(\)\);/,
      s=>'{\n        '+s+'\n        GammaEvents::actor("actor_on_item_use",Actor(),smart_cast<CGameObject*>(pIItem));\n    }']
  ]);
}
