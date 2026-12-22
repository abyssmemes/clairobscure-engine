import {entityData,creatureData} from './patch-data-tolerance.mjs';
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
  for(const file of ['GammaProfileIni.inl','GammaModdedExes.inl','GammaUnlocalize.inl'])put('../xrServerEntities/'+file,read('engine/'+file));
  for(const file of ['GammaRayPick.inl','GammaCustomCamera.inl','GammaDebugObjects.inl','GammaXmlLua.inl','GammaConsoleBounds.inl'])put('../xrGame/'+file,read('engine/'+file));
  // Character ranges and profile callbacks from Monolith.
  put('../xrServerEntities/GammaCharacter.inl',read('engine/GammaCharacter.inl'));
  patch('../xrServerEntities/specific_character.h',[
    [/SMoneyDef\s+money_def;/,s=>s+`
	struct GammaRange {
		int min = 0, max = 0;
		int pick() const { return min == max ? max : ::Random.randI(min, max); }
	};
	GammaRange gammaRank, gammaReputation;`]
  ]);
  patch('../xrServerEntities/specific_character.cpp',[
    [/void CSpecificCharacter::load_shared\s*\(LPCSTR\)/,s=>'#ifdef XRGAME_EXPORTS\n#include "GammaCharacter.inl"\n#endif\n'+s],
    [/data\(\)->m_ActorDialogs\.push_back\(dialog_name\);\s*\}/,s=>s+'\n\tGammaCharacterDialogs(item_data.id, data()->m_ActorDialogs);'],
    [/data\(\)->m_Rank\s*= pXML->ReadInt[\s\S]*?"'reputation' field not fulfiled for specific character", \*m_OwnId\);/,()=>
      'GammaReadRange(*pXML, "rank", NO_RANK, data()->gammaRank, data()->m_Rank, m_OwnId);\n'+
      '\tGammaReadRange(*pXML, "reputation", NO_REPUTATION, data()->gammaReputation, data()->m_Reputation, m_OwnId);'],
    [/MoneyDef\(\)\.max_money\s*= 0;\s*MoneyDef\(\)\.inf_money\s*= false;\s*\}/,s=>s+'\n\tGammaCharacterInit(item_data.id, *data());']
  ]);
  patch('../xrServerEntities/character_info.cpp',[
    [/SetRank\(m_SpecificCharacter\.Rank\(\)\);/,()=>'SetRank(m_SpecificCharacter.data()->gammaRank.pick());'],
    [/SetReputation\(m_SpecificCharacter\.Reputation\(\)\);/,()=>'SetReputation(m_SpecificCharacter.data()->gammaReputation.pick());']
  ]);
  patch('../xrServerEntities/xrServer_Objects_ALife_Monsters.cpp',[...creatureData,
    [/save_data\s*\(m_character_icon, tNetPacket\);/,s=>'if (!FS.path_exist("$gre_gamma$")) '+s],
    [/if \(m_wVersion > 129\)/,()=>'if (m_wVersion > 129 && !FS.path_exist("$gre_gamma$"))'],
    [/tNetPacket\.r_stringZ\(m_SpecificCharacter\);/,s=>'const shared_str before = m_SpecificCharacter;\n\t\t\t'+s+`
#ifdef XRGAME_EXPORTS
			if (FS.path_exist("$gre_gamma$") && m_SpecificCharacter.size() && (!m_character_icon.size() || before != m_SpecificCharacter)) {
				CSpecificCharacter character;
				character.Load(m_SpecificCharacter);
				m_character_icon = *(CStringTable().translate(character.IconName()));
			}
#endif`],
    [/m_rank = selected_char\.Rank\(\);/,()=>'m_rank = selected_char.data()->gammaRank.pick();'],
    [/m_reputation = selected_char\.Reputation\(\);/,()=>'m_reputation = selected_char.data()->gammaReputation.pick();'],
    // Monolith: a class without a default profile uses any matching one.
    [/R_ASSERT3\(!m_DefaultCharacters\.empty\(\),\s*"no default specific character set for class", \*char_info\.data\(\)->m_Class\);/,s=>
      'if (m_DefaultCharacters.empty() && !m_CheckedCharacters.empty()) {\n'+
      '\t\t\tset_specific_character(m_CheckedCharacters[Random.randI(m_CheckedCharacters.size())]);\n\t\t\treturn m_SpecificCharacter;\n\t\t}\n\t\t'+s]
  ]);
  // Equipment slots of Anomaly's actor_menu.xml.
  put('../xrGame/ui/GammaActorMenu.inl',read('engine/GammaActorMenu.inl'));
  patch('../xrGame/ui/UIActorMenuInitialize.cpp',[
    [/void CUIActorMenu::Construct\(\)/,s=>'#include "GammaActorMenu.inl"\n'+s],
    [/[\s\S]+/,s=>{
      const names=[...read('engine/GammaActorMenu.inl').toString().matchAll(/\{"(\w+)", \w+_SLOT/g),...read('engine/GammaActorMenu.inl').toString().matchAll(/\{"(\w+)", INV_SLOT_\d/g)].map(m=>m[1]);
      for(const name of new Set(names)){
        const call=new RegExp('UIHelper::(Create\\w+)\\s*\\(uiXml, "'+name+'", this\\)','g');
        if(s.match(call)?.length!==1)throw Error('Actor menu changed: '+name);
        s=s.replace(call,(_,make)=>'GammaActorMenu::make(uiXml, "'+name+'", this, [&](LPCSTR path){return UIHelper::'+make+'(uiXml, path, this);})');
      }
      return s;
    }]
  ]);
  // GAMMA's tooltips have no rows for AXR's own needs (thirst, sleep, frostbite).
  // Such a row stays empty. Other profiles still report a missing node.
  for(const [file,type] of [['UIArtefactParams','UIArtefactParamItem'],['UIBoosterInfo','UIBoosterInfoItem'],['UIOutfitInfo','CUIOutfitItemInfo']])
    patch('../xrGame/ui/'+file+'.cpp',[
      [/[\s\S]+/,s=>{
        const init=new RegExp('void\\s+'+type+'::Init\\s*\\([^)]*\\)\\s*\\{','g'),set=new RegExp('void\\s+'+type+'::Set(?:Caption|Value|ProgressValue)\\s*\\([^)]*\\)\\s*\\{','g');
        const inits=s.match(init)?.length,sets=s.match(set)?.length;
        if(inits!==(type==='CUIOutfitItemInfo'?2:1)||!(sets>=2))throw Error('Tooltip rows changed: '+type+' '+inits+' '+sets);
        return s.replace(init,m=>m+'\n\tif (FS.path_exist("$gre_gamma$") && !xml.NavigateToNode(section, 0))\n\t\treturn;')
          .replace(set,m=>m+'\n\tif (!m_caption)\n\t\treturn;')
          // Anomaly kept CoP's name of this bar.
          .replace('m_progress.InitFromXml(xml, "progress_bar");','m_progress.InitFromXml(xml, xml.NavigateToNode("progress_bar", 0) || !FS.path_exist("$gre_gamma$") ? "progress_bar" : "progress_immunity");');
      }]
    ]);
  // PDA ranking page of CoC and Anomaly.
  for(const file of ['GammaRanking.h','GammaRanking.inl'])put('../xrGame/ui/'+file,read('engine/'+file));
  patch('../xrGame/ui/UIRankingWnd.h',[
    [/#include "UIAchievements\.h"/,s=>s+'\n#include "GammaRanking.h"'],
    [/max_stat_info = 15/,()=>'max_stat_info = 32'],
    [/ACHIEVES_VEC\s+m_achieves_vec;/,s=>s+'\n\tGammaRanking*\t\tm_coc = nullptr;\n\tbool\t\t\t\tGammaInit\t\t\t\t();\n\tvoid\t\t\t\tGammaUpdate\t\t\t\t();']
  ]);
  patch('../xrGame/ui/UIRankingWnd.cpp',[
    [/CUIRankingWnd::CUIRankingWnd\(\)/,s=>'#include "GammaRanking.inl"\n\n'+s],
    [/CUIRankingWnd::~CUIRankingWnd\(\)\s*\{/,s=>s+'\n\txr_delete(m_coc);'],
    [/void CUIRankingWnd::Init\(\)\s*\{/,s=>s+'\n\tif (GammaInit()) return;'],
    [/m_actor_ch_info->InitCharacter\(Actor\(\)\);/,s=>'if (m_coc) {\n\t\t\tupdate_info();\n\t\t\tinherited::Show(status);\n\t\t\treturn;\n\t\t}\n\t\t'+s],
    [/void CUIRankingWnd::update_info\(\)\s*\{/,s=>s+'\n\tif (m_coc) {\n\t\tGammaUpdate();\n\t\treturn;\n\t}'],
    [/void CUIRankingWnd::DrawHint\(\)\s*\{/,s=>s+'\n\tif (m_coc)\n\t\tfor (auto* row : m_coc->rows)\n\t\t\tif (row->IsShown()) row->DrawHint();'],
    [/m_monster_icon_back->TextureOff\(\);\s*m_monster_icon->TextureOff\(\);\s*m_favorite_weapon_icon->TextureOff\(\);/,
      s=>'if (m_coc) {\n\t\tfor (auto* row : m_coc->rows) row->Reset();\n\t} else {\n\t\t'+s+'\n\t}']
  ]);
  // Anomaly's PDA draws its guide with scripts and has no native article tabs.
  patch('../xrGame/ui/UIPdaWnd.cpp',[
    [/pUIEncyclopediaWnd = xr_new<CUIEncyclopediaWnd>\(\);[\s\S]*?pUIDiaryWnd->Init\(\);/,s=>'if (!FS.path_exist("$gre_gamma$")) {\n\t\t'+s+'\n\t\t}'],
    [/pUIEncyclopediaWnd->ReloadArticles\(\);/,s=>'if (pUIEncyclopediaWnd) '+s],
    [/pUIDiaryWnd->ReloadArticles\(\);/,s=>'if (pUIDiaryWnd) '+s]
  ]);
  // A failed Lua override left a value on the stack: the next engine function
  // then returned a wrong object to the script. Restore the stack and report it.
  patch('../xrServerEntities/script_export_macroses.h',[
    [/#pragma once/,s=>s+'\n#include "luabind/wrapper_base.hpp"\n'+
      'struct GammaLuaFrame\n{\n\tlua_State* L;\n\tint top;\n'+
      '\texplicit GammaLuaFrame(const luabind::wrap_base& self) : L(luabind::detail::wrap_access::ref(self).state()), top(lua_gettop(L)) {}\n'+
      '\tvoid failed(const char* name)\n\t{\n\t\tstatic int reports = 0;\n'+
      '\t\tif (++reports <= 100) Msg("! GRE Lua override %s failed: %s", name, lua_gettop(L) > top && lua_isstring(L, -1) ? lua_tostring(L, -1) : "native exception");\n'+
      '\t\tlua_settop(L, top);\n\t}\n};'],
    [/[\s\S]+/,s=>{
      const wrapper=/try \{([^\n]*\n[\s\S]*?)catch\(\.\.\.\) \{/g;
      if(s.match(wrapper)?.length!==17)throw Error('Lua wrapper macros changed');
      return s.replace(wrapper,(_,body)=>'GammaLuaFrame gammaFrame(*this); try {'+body+'catch(...) {gammaFrame.failed(#v_func_name);');
    }]
  ]);
  // AXR adds the character icon and the current scope to server object records.
  // Anomaly's scripts read and write these records field by field (utils_stpk),
  // so the GAMMA profile keeps the Anomaly layout. The icon comes from the profile.
  patch('../xrServerEntities/xrServer_Objects_ALife_Items.cpp',[
    [/unpack_from_byte\(tNetPacket\.r_u8\(\)\);\s*if \(m_wVersion > 128/,s=>s+' && !FS.path_exist("$gre_gamma$")'],
    [/(pack_to_byte\(\)\);\s*)(tNetPacket\.w_u8\s*\(cur_scope\);)/,s=>s.replace(/tNetPacket\.w_u8\s*\(cur_scope/,m=>'if (!FS.path_exist("$gre_gamma$")) '+m)]
  ]);
  // Anomaly always has these slots and never has AXR's 14-17.
  patch('../xrGame/AdvancedXrayGameConstants.cpp',[
    [/m_bPistolSlotEnabled = READ_IF_EXISTS[^;]+;/,s=>s+`
		if (FS.path_exist("$gre_gamma$")) {
			m_bKnifeSlotEnabled = m_bBinocularSlotEnabled = m_bTorchSlotEnabled = m_bBackpackSlotEnabled = m_bPdaSlotEnabled = true;
			m_bSecondHelmetSlotEnabled = m_bDosimeterSlotEnabled = m_bPantsSlotEnabled = m_bPistolSlotEnabled = false;
		}`]
  ]);
  // GAMMA has no [upgraded_inventory]. As in Monolith, every section with both
  // upgrade fields is a root. Profiles that keep the list still use it.
  patch('../xrGame/inventory_upgrade_manager.cpp',[
    [/LPCSTR items_section = "upgraded_inventory";/,s=>s+`
	if (!pSettings->section_exist(items_section)) {
		for (const auto* section : pSettings->sections()) {
			const shared_str& id = section->Name;
			if (pSettings->line_exist(id, "upgrades") && pSettings->r_string(id, "upgrades") &&
				pSettings->line_exist(id, "upgrade_scheme") && pSettings->r_string(id, "upgrade_scheme")) add_root(id);
		}
		return;
	}`]
  ]);
  // The magazine-fed rocket launcher class used by Monolith's clsid.wpn_ssrs.
  for(const file of ['GammaWeaponSSRS.h','GammaWeaponSSRS.inl'])put('../xrGame/'+file,read('engine/'+file));
  patch('../xrGame/WeaponRG6.cpp',[[/void CWeaponRG6::Load\(LPCSTR section\)/,s=>'#include "GammaWeaponSSRS.inl"\n'+s]]);
  patch('../xrGame/WeaponRPG7_script.cpp',[
    [/#include "WeaponRPG7.h"/,s=>s+'\n#include "GammaWeaponSSRS.h"'],
    [/void CWeaponRPG7::script_register/,s=>'void CWeaponSSRS::script_register(lua_State *L)\n{\n\tmodule(L)[class_<CWeaponSSRS,CGameObject>("CWeaponSSRS").def(constructor<>())];\n}\n'+s]
  ]);
  patch('../xrServerEntities/script_engine_export.h',[[/#\s*include "WeaponRPG7.h"/,s=>s+'\n#\tinclude "GammaWeaponSSRS.h"\n#\tinclude "ActorCondition.h" // AXR describes this class but never registers it']]);
  patch('../xrServerEntities/object_factory_register.cpp',[
    [/#\s*include "weaponrpg7.h"/,s=>s+'\n#\tinclude "GammaWeaponSSRS.h"\n#\tinclude "GammaAmebaZone.h"\n#\tinclude "GammaDevices.h"'],
    // Both backpacks answer to the script name of the active content.
    [/ADD\(CCustomBackpack\s*,CSE_ALifeItem\s*,CLSID_EQUIPMENT_BACKPACK\s*,"equ_backpack"\);/,s=>'const bool gamma = !!FS.path_exist("$gre_gamma$");\n\t'+
      s.replace('"equ_backpack"','gamma ? "equ_backpack_axr" : "equ_backpack"')+
      '\n\tif (gamma) {\n\t\tADD(CGammaBackpack,CSE_ALifeItem,TEXT2CLSID("EQ_BAKPK"),"equ_backpack");\n\t\tADD(CGammaDevice,CSE_ALifeItem,TEXT2CLSID("D_CUSTOM"),"device_custom");\n\t\tADD(CFlashlight,CSE_ALifeItem,TEXT2CLSID("D_FLALIT"),"device_flashlight");\n\t\tADD(CHolderEntityObject,CSE_ALifeDynamicObjectVisual,TEXT2CLSID("O_HLDR_E"),"obj_holder_ent");\n\t}'],
    [/\/\/\.\s*ADD\(CAmebaZone/,()=>'\tADD(CAmebaZone'],
    [/ADD\(CWeaponRPG7\s*,CSE_ALifeItemWeaponMagazined\s*,CLSID_OBJECT_W_RPG7\s*,"wpn_rpg7"\);/,s=>s+
      '\n\tADD(CWeaponSSRS,CSE_ALifeItemWeaponMagazined,TEXT2CLSID("_W_SSRS"),"wpn_ssrs");\n\tADD(CWeaponSSRS,CSE_ALifeItemWeaponMagazined,TEXT2CLSID("_WP_SSRS"),"wpn_ssrs_s");']
  ]);
  for(const file of ['GammaDevices.h','GammaDevices.inl'])put('../xrGame/'+file,read('engine/'+file));
  // Release builds skip the check and return the neighbour of an unknown class.
  patch('../xrServerEntities/object_factory_inline.h',[[/VERIFY\s*\(\(I != clsids\(\)\.end\(\)\) && \(\(\*I\)->clsid\(\) == clsid\)\);\s*return\s*\(\*\*I\);/,s=>
    'if (I == clsids().end() || (*I)->clsid() != clsid) {\n\t\tstring16 name;\n\t\tCLSID2TEXT(clsid, name);\n\t\tMsg("! GRE object class [%s] is not registered", name);\n\t\tR_ASSERT2(I != clsids().end(), name);\n\t}\n\treturn (**I);']]);
  // AXR writes through the end iterator of the other list for a launched rocket.
  patch('../xrGame/RocketLauncher.cpp',[
    [/\(\*It\)->m_bLaunched(\s*= bLaunch;\s*\(\*It_l\))/,s=>s.replace('(*It)->','(*It_l)->')]
  ]);
  put('../xrXMLParser/GammaXmlRead.h',read('engine/GammaXmlRead.h'));
  patch('../xrGame/console_registrator_script.cpp',[
    [/#pragma optimize\("s",on\)/,s=>'#include "ai_space.h"\n#include "script_engine.h"\n#include "GammaConsoleBounds.inl"\n'+s],
    [/\.def\("get_token",\s*&CConsole::GetToken\)/,s=>s+'\n\t\t\t.def("get_variable_bounds", &GammaConsoleBounds)']
  ]);
  const xmlNames=['ParseDirFile','NodeExist','GetNodesNum','NavigateToNode','NavigateToNode_ByAttribute','NavigateToNode_ByPath','NavigateToRoot','ReadValue','ReadAttribute'];
  patch('../xrGame/ScriptXMLInit.h',[
    [/void ParseFile\s*\(LPCSTR xml_file\);/,s=>s+`
	void ParseDirFile(LPCSTR dir, LPCSTR file);
	bool NodeExist(LPCSTR path, int index);
	int GetNodesNum(LPCSTR path, int index, LPCSTR tag);
	bool NavigateToNode(LPCSTR path, int index);
	bool NavigateToNode_ByAttribute(LPCSTR tag, LPCSTR attribute, LPCSTR value);
	bool NavigateToNode_ByPath(LPCSTR path, int index, LPCSTR tag, LPCSTR attribute, LPCSTR pattern);
	void NavigateToRoot();
	LPCSTR ReadValue(LPCSTR path, int index);
	LPCSTR ReadAttribute(LPCSTR path, int index, LPCSTR attribute);`]
  ]);
  patch('../xrGame/ScriptXMLInit.cpp',[
    [/using namespace luabind;/,s=>s+'\n#include "GammaXmlLua.inl"'],
    [/\.def\("ParseFile",\s*&CScriptXmlInit::ParseFile\)/,s=>s+xmlNames.map(name=>'\n\t\t.def("'+name+'", &CScriptXmlInit::'+name+')').join('')]
  ]);
  patch('../xrServerEntities/script_ini_file_script.cpp',[
    [/#include "script_ini_file.h"/,s=>s+'\n#include "GammaProfileIni.inl"\n#include "GammaModdedExes.inl"'],
    [/void CScriptIniFile::script_register\(lua_State \*L\)\s*\{/,s=>s+'\n\tGammaRegisterModdedExes(L);'],
    [/\/\/\.def\("save_as",\s*&CScriptIniFile::save_as\)/,()=>'.def("save_as", &GammaSaveProfileIni)']
  ]);
  patch('../xrServerEntities/script_storage.cpp',[
    // Native crashes in a Lua call are useless without the calling script line.
    [/CScriptStorage::~CScriptStorage\s*\(\)\s*\{/,s=>`static void gammaLuaCrash()
{
	static bool entered = false;
	if (entered || !g_ai_space) return;
	entered = true;
	if (auto* L = ai().script_engine().lua()) {
		luaL_traceback(L, L, "* GRE Lua stack", 0);
		Msg("%s", lua_tostring(L, -1));
	}
	FlushLog();
}
`+s+'\n\tif (Debug.get_crashhandler() == &gammaLuaCrash) Debug.set_crashhandler(nullptr);'],
    [/if \(iErorCode\)\s*print_error\s*\(L,iErorCode\);/,s=>s+'\n\tif (iErorCode && FS.path_exist("$gre_gamma$")) {\n\t\tluaL_traceback(L, L, nullptr, 0);\n\t\tMsg("! GRE Lua error %s", lua_tostring(L, -1));\n\t\tlua_pop(L, 1);\n\t}'],
    [/void CScriptStorage::reinit\s*\(\)\s*\{/,s=>s+'\n\tDebug.set_crashhandler(&gammaLuaCrash);'],
    [/void CScriptStorage::reinit\s*\(\)/,s=>'extern "C" __declspec(dllimport) void GammaOpenLuaExtensions(lua_State*);\n'+s],
    [/luajit::open_lib\s*\(lua\(\),\s*LUA_STRLIBNAME,\s*luaopen_string\);/,s=>s+
      // Monolith calls luaL_openlibs, so profile scripts can rely on debug.
      '\n\tif (FS.path_exist("$gre_gamma$")) {\n\t\tluajit::open_lib(lua(), LUA_DBLIBNAME, luaopen_debug);\n\t\tGammaOpenLuaExtensions(lua());\n\t}'],
    [/#include "script_thread.h"/,s=>s+'\n#include "GammaUnlocalize.inl"'],
    [/if \(!load_buffer\(lua\(\),static_cast<LPCSTR>\(l_tpFileReader->pointer\(\)\),\(size_t\)l_tpFileReader->length\(\),l_caLuaFileName,caNameSpaceName\)\) \{/,()=>
      'std::string gammaSource;\n\tLPCSTR sourceText = static_cast<LPCSTR>(l_tpFileReader->pointer());\n\tsize_t sourceSize = (size_t)l_tpFileReader->length();\n'+
      '\tif (GammaUnlocalize::apply(caNameSpaceName, sourceText, sourceSize, gammaSource)) {\n\t\tsourceText = gammaSource.c_str();\n\t\tsourceSize = gammaSource.size();\n\t}\n'+
      '\tif (!load_buffer(lua(),sourceText,sourceSize,l_caLuaFileName,caNameSpaceName)) {'],
    ...['L','lua\\(\\)'].map(state=>[
      new RegExp('if \\(l_iErrorCode\\) \\{\\s*#ifdef DEBUG\\s*print_output\\s*\\('+state+',caScriptName,l_iErrorCode\\);'),
      s=>s.replace('{','{\n        if (FS.path_exist("$gre_gamma$")) {\n'+
        '            const char* error = lua_tostring('+state.replaceAll('\\','')+', -1);\n'+
        '            Msg("! GRE GAMMA Lua %s (%d): %.1024s", caScriptName, l_iErrorCode, error ? error : "non-string error");\n        }')
    ])
  ]);
  // Profile scripts expect log() to reach the engine log, as in Modded Exes.
  patch('../xrServerEntities/script_engine_script.cpp',[
    [/void LuaLog\(LPCSTR caMessage\)[\s\S]*?if \(strstr\(Core\.Params, "-lua_dbg"\)\)/,s=>s.replace('if (strstr(Core.Params, "-lua_dbg"))','if (strstr(Core.Params, "-lua_dbg") || FS.path_exist("$gre_gamma$"))')]
  ]);
  patch('../xrServerEntities/script_engine.cpp',[
    // Errors in binders and AI evaluators need their Lua stack: by the time
    // the engine reports them the stack is already unwound.
    [/void CScriptEngine::setup_callbacks\s*\(\)\s*\{/,s=>`static int gammaLuaTrace(lua_State* L)
{
	if (lua_isstring(L, 1)) luaL_traceback(L, L, lua_tostring(L, 1), 1);
	return 1;
}
`+s],
    [/lua_atpanic\s*\(lua\(\),CScriptEngine::lua_panic\);/,s=>s+'\n\tif (FS.path_exist("$gre_gamma$")) luabind::set_pcall_callback(&gammaLuaTrace);'],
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
      '\n#ifdef XRGAME_EXPORTS\n    extern void GammaInstallEvents(lua_State*);\n    GammaInstallEvents(lua());\n    extern void GammaInstallXmlRead();\n    if (FS.path_exist("$gre_gamma$")) GammaInstallXmlRead();\n#endif']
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
  patch('../xrGame/Entity.cpp',[eventHeader,...entityData,
    // Anomaly lets the actor binder decide: it answers with kill(who, true).
    [/void CEntity::KillEntity\(u16 whoID\)\s*\{/,()=>`void CEntity::KillEntity(u16 whoID, bool bypass)
{
	if (!bypass && Actor() == this && Actor()->callback(GameObject::eActorBeforeDeath)) {
		Actor()->use_HolderEx(nullptr, false);
		Actor()->callback(GameObject::eActorBeforeDeath)(whoID);
		return;
	}`],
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
    // Anomaly numbers its slots without slots_count. Keep AXR's later slots empty,
    // because the engine addresses them directly.
    [/void CInventory::ReloadInv\(\)[\s\S]+?(?=CInventory::~CInventory)/,s=>{
      const flag=/!!inv_settings->r_bool\(inv_sect, temp\)/g;
      if(s.match(flag)?.length!==4)throw Error('Inventory slot settings changed');
      return s.replace('inv_settings->r_s32(inv_sect, "slots_count")',()=>'READ_IF_EXISTS(inv_settings, r_s32, inv_sect, "slots_count", LAST_SLOT)')
        .replace(flag,()=>'!!READ_IF_EXISTS(inv_settings, r_bool, inv_sect, temp, false)');
    }],
    [/Actor\(\)->callback\(GameObject::eUseObject\)\(\(smart_cast<CGameObject\*>\(pIItem\)\)->lua_game_object\(\)\);/,
      s=>'{\n        '+s+'\n        GammaEvents::actor("actor_on_item_use",Actor(),smart_cast<CGameObject*>(pIItem));\n    }']
  ]);
}
