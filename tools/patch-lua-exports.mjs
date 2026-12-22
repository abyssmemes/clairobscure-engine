// Lua functions of Anomaly's Modded Exes that GAMMA scripts call and AXR lacks.
// Implementations live in engine/Gamma*Lua.inl; this module only connects them.
import {torchData} from './patch-data-tolerance.mjs';
const after=(anchor,...rows)=>[anchor,s=>s+rows.map(row=>'\n\t\t'+row).join('')];
const def=(owner,...names)=>names.map(name=>{
  const [lua,native=lua]=name.split('=');return '.def("'+lua+'", &'+owner+'::'+native+')';
});
const refs=(type,name,...signatures)=>signatures.map(args=>
  '.def("'+name+'", ('+type+'& ('+type+'::*)('+args+'))(&'+type+'::'+name+'), return_reference_to<1>())');

export function patchLuaExports(patch,put,read){
  for(const file of ['GammaAlifeLua.inl','GammaObjectLua.inl','GammaWorldLua.inl','GammaScriptLight.h'])
    put('../xrGame/'+file,read('engine/'+file));

  patch('../xrGame/alife_simulator_script.cpp',[
    [/void CALifeSimulator::script_register\s*\(lua_State \*L\)/,s=>'#include "GammaAlifeLua.inl"\n'+s],
    after(/\.def\("dont_has_info",\s*&dont_has_info\)/,
      '.def("give_info", &GammaAlifeLua::giveInfo)',
      '.def("disable_info", &GammaAlifeLua::disableInfo)',
      '.def("create", &GammaAlifeLua::spawnUnregistered)',
      '.def("register", &GammaAlifeLua::registerObject)',
      '.def("clone_weapon", &GammaAlifeLua::cloneWeaponDefault)',
      '.def("clone_weapon", &GammaAlifeLua::cloneWeapon)',
      '.def("set_switch_distance", &CALifeSimulator::set_switch_distance)',
      '.def("set_objects_per_update", &GammaAlifeLua::objectsPerUpdate)',
      '.def("get_children", &GammaAlifeLua::children, return_stl_iterator)')
  ]);

  patch('Rain.h',[[/friend class dxRainRender;/,s=>s+'\npublic:\n\tref_sound& gammaAmbient() { return snd_Ambient; }']]);
  patch('../xrGame/trade_parameters.h',[
    [/float\s+buy_item_condition_factor;/,s=>s+'\n\tfloat buy_item_exponent = .75f, sell_item_exponent = .75f;']]);
  patch('../xrGame/trade2.cpp',[
    [/powf\(pItem->GetCondition\(\)\*0\.9f \+ \.1f, 0\.75f\)/,()=>
      'powf(pItem->GetCondition()*0.9f + .1f, b_buying ? pThis.inv_owner->trade_parameters().buy_item_exponent : pThis.inv_owner->trade_parameters().sell_item_exponent)']]);
  // Lua can run a light animator on a torch and make it flicker.
  patch('../xrGame/Torch.h',[
    [/CLAItem\*\s+lanim;/,s=>s+'\n\tCLAItem* gammaLanim = nullptr;\n\tFcolor gammaColor;\n\tfloat gammaRate = 0.f, gammaFlickerDelay = 0.f, gammaFlickerTime = 0.f;\n\tint gammaFlickerChance = 0;\n\tbool gammaFlicker = false, gammaLit = true;\n\tvoid GammaLight(bool on);\n\tvoid GammaUpdateFlicker();'],
    [/void\s+ReloadLights\s*\(\);/,s=>s+'\n\tvoid GammaSetLanim(LPCSTR name, bool flicker, int chance, float delay, float framerate);\n\tvoid GammaResetLanim();']]);
  patch('../xrGame/Torch.cpp',[...torchData,
    [/lanim = LALib\.FindItem\(pUserData->r_string\(m_light_section, "color_animator"\)\);\s*guid_bone[^\n]*\n\s*Fcolor clr[\s\S]*?fBrightness\s*= clr\.intensity\(\);/,s=>s+'\n\tgammaLanim = lanim;\n\tgammaColor = clr;'],
    [/void CTorch::UpdateCL\(\)\s*\{[\s\S]*?if \(!m_switched_on\)\s*return;/,s=>`void CTorch::GammaLight(bool on)
{
	gammaLit = on;
	if (can_use_dynamic_lights()) {
		light_render->set_active(on);
		light_omni->set_active(on);
	}
	glow_render->set_active(on);
	if (*light_trace_bone) {
		auto* model = smart_cast<IKinematics*>(Visual());
		model->LL_SetBoneVisible(model->LL_BoneID(light_trace_bone), on, TRUE);
		model->CalculateBones(TRUE);
	}
}
void CTorch::GammaUpdateFlicker()
{
	if (!gammaFlicker || Device.fTimeGlobal - gammaFlickerTime < gammaFlickerDelay) return;
	gammaFlickerTime = Device.fTimeGlobal;
	if (::Random.randI(1, 101) <= gammaFlickerChance) GammaLight(!gammaLit);
}
void CTorch::GammaSetLanim(LPCSTR name, bool flicker, int chance, float delay, float framerate)
{
	lanim = LALib.FindItem(name);
	gammaRate = framerate;
	gammaFlicker = flicker;
	gammaFlickerChance = chance;
	gammaFlickerDelay = delay;
	gammaFlickerTime = Device.fTimeGlobal;
}
void CTorch::GammaResetLanim()
{
	lanim = gammaLanim;
	gammaRate = 0.f;
	gammaFlicker = false;
	if (can_use_dynamic_lights()) {
		light_render->set_color(gammaColor);
		light_omni->set_color(gammaColor);
	}
	glow_render->set_color(gammaColor);
	if (!gammaLit && m_switched_on) GammaLight(true);
	gammaLit = true;
}

`+s+'\n\tGammaUpdateFlicker();'],
    // The library item is shared, so scale time instead of its frame rate.
    [/lanim->CalculateBGR\(Device\.fTimeGlobal,frame\)/,()=>'lanim->CalculateBGR(gammaRate > 0.f ? Device.fTimeGlobal * gammaRate / lanim->fFPS : Device.fTimeGlobal,frame)']
  ]);

  patch('../xrGame/CustomOutfit.h',[
    [/bool\s+bIsHelmetAvaliable;/,s=>s+'\n\tbool gammaBackpackAllowed = true;\n\tfloat gammaHitProtection(ALife::EHitType type) { return m_HitTypeProtection[type] * GetCondition(); }']]);
  patch('../xrGame/ActorHelmet.h',[
    [/float\s+GetBoneArmor\s*\(s16 element\);/,s=>s+'\n\tfloat gammaHitProtection(ALife::EHitType type) { return m_HitTypeProtection[type] * GetCondition(); }']]);
  patch('../xrGame/CustomOutfit.cpp',[
    [/bIsHelmetAvaliable\s*= !!READ_IF_EXISTS\([^\n]*/,s=>s+'\n\tgammaBackpackAllowed = !!READ_IF_EXISTS(pSettings, r_bool, section, "backpack_avaliable", true);'],
    [/if \(!bIsHelmetAvaliable\)\s*\{\s*if \(pActor->GetNightVisionStatus\(\)\)/,s=>
      'if (!gammaBackpackAllowed)\n\t\t\t\t\tif (auto* backpack = pActor->inventory().ItemFromSlot(BACKPACK_SLOT)) pActor->inventory().Ruck(backpack, false);\n\t\t\t\t'+s]]);
  const armor=type=>[
    '.def_readonly("m_fPowerLoss", &'+type+'::m_fPowerLoss)',
    ...['Health','Radiation','Satiety','Power','Bleeding'].map(x=>'.def_readonly("m_f'+x+'RestoreSpeed", &'+type+'::m_f'+x+'RestoreSpeed)'),
    '.def("GetDefHitTypeProtection", +[]('+type+'* self, int type) { return self->gammaHitProtection(ALife::EHitType(type)); })',
    '.def("GetBoneArmor", &'+type+'::GetBoneArmor)'];
  patch('../xrGame/CustomOutfit_script.cpp',[
    after(/\.def\(constructor<>\(\)\)/,...armor('CCustomOutfit'),
      '.def_readonly("bIsHelmetAvaliable", &CCustomOutfit::bIsHelmetAvaliable)',
      '.def_readonly("bIsBackpackAvaliable", &CCustomOutfit::gammaBackpackAllowed)',
      '.def("get_artefact_count", +[](CCustomOutfit* self) { return self->m_artefact_count; })')]);
  patch('../xrGame/StalkerOutfit.cpp',[
    [/#include "StalkerOutfit.h"/i,s=>s+'\n#include "ActorHelmet.h"'],
    after(/class_<CHelmet,CGameObject>\("CHelmet"\)\s*\.def\(constructor<>\(\)\)/,...armor('CHelmet'))]);
  patch('../xrGame/artefact_script.cpp',[
    after(/\.def\("SwitchVisibility",\s*&CArtefact::SwitchVisibility\)/,'.def("AdditionalInventoryWeight", &CArtefact::AdditionalInventoryWeight)',
      ...['Health','Radiation','Satiety','Power','Bleeding'].map(x=>'.def_readonly("m_f'+x+'RestoreSpeed", &CArtefact::m_f'+x+'RestoreSpeed)'))]);
  patch('../xrGame/CarScript.cpp',[after(/\.def\("StopEngine",\s*&CCar::StopEngine\)/,...def('CCar','GetRPM','SetRPM'))]);
  patch('../xrGame/ActorCondition.h',[[/IC\s+float const&\s+V_SatietyPower\s*\(\)/,s=>'float gammaPsyBar = 0.f;\n\tvoid SetPsyBar(float value) { gammaPsyBar = value; }\n\t'+s]]);
  patch('../xrGame/EntityCondition_script.cpp',[
    after(/\.def\("GetSatiety",\s*&CActorCondition::GetSatiety\)/,
      '.def("V_SatietyPower", +[](CActorCondition* self) { return self->V_SatietyPower(); })',
      '.def("SatietyCritical", +[](CActorCondition* self) { return self->SatietyCritical(); })',
      '.def("SetPsyBar", &CActorCondition::SetPsyBar)')]);

  patch('../xrGame/ActorEffector.h',[[/bool\s+m_bAbsolutePositioning;/,s=>s+'\n\tfloat gammaPower = 1.f;']]);
  patch('../xrGame/ActorEffector.cpp',[
    [/BOOL CAnimatorCamEffector::ProcessCam\([^)]*\)\s*\{[\s\S]*?const Fmatrix& m\s*= m_objectAnimator->XFORM\(\);\s*m_objectAnimator->Update\s*\(Device\.fTimeDelta, m_fFactorMod\);/,s=>
      s.replace(/const Fmatrix& m\s*=/,'Fmatrix m =')+
      '\n\tif (gammaPower != 1.f) {\n\t\tm.mul(gammaPower);\n\t\tm._11 = m._22 = m._33 = 1.f;\n\t}']]);
  patch('../xrGame/physics_shell_scripted.cpp',[
    after(/\.def\("get_elements_number",\s*&cphysics_shell_scripted::get_ElementsNumber\)/,
      ...[['freeze','Fix','TRUE'],['unfreeze','ReleaseFixed','FALSE']].map(([name,call,fixed])=>
        '.def("'+name+'", +[](cphysics_shell_scripted* self) {\n\t\t\t\tfor (u16 i = 0; i < self->get_ElementsNumber(); ++i) self->get_ElementByStoreOrder(i)->'+call+'();\n\t\t\t\tconst_cast<_flags<CLClassBits>&>(self->physics_impl().collide_class_bits()).set(2, '+fixed+'); // cbNCStatic\n\t\t\t})'))]);

  for(const file of ['GammaAmebaZone.h','GammaAmebaZone.inl'])put('../xrGame/'+file,read('engine/'+file));
  patch('../xrGame/HairsZone.cpp',[[/#include "\.\.\/xrengine\/xr_collide_form\.h"/,s=>s+'\n#include "GammaAmebaZone.inl"']]);
  patch('../xrGame/HairsZone_script.cpp',[
    [/#include "HairsZone.h"/i,s=>s+'\n#include "GammaAmebaZone.h"'],
    [/class_<CHairsZone, CGameObject>\("CHairsZone"\)/,s=>'class_<CAmebaZone, CGameObject>("CAmebaZone").def(constructor<>()),\n        '+s]]);

  patch('../xrGame/Entity.h',[[/KillEntity\s*\(u16 whoID\);/,()=>'KillEntity(u16 whoID, bool bypass = false);']]);
  patch('../xrGame/game_object_space.h',[[/eActorHudAnimationEnd,/,s=>s+'\n\t\teActorBeforeDeath,\n\t\teOnWeaponLowered,\n\t\teOnWeaponRaised,']]);
  patch('../xrGame/script_game_object_script.cpp',[[/value\("hud_animation_end",\s*int\(GameObject::eActorHudAnimationEnd\)\),/,s=>s+
    [['actor_before_death','eActorBeforeDeath'],['weapon_lowered','eOnWeaponLowered'],['weapon_raised','eOnWeaponRaised']].map(([lua,value])=>'\n\t\t\t\tvalue("'+lua+'", int(GameObject::'+value+')),').join('')]]);
  patch('../xrGame/string_table.h',[[/private:\s*void\s+FillLanguageToken/,s=>'static const STRING_TABLE_DATA* gammaData() { return pData; }\n'+s]]);
  patch('../xrGame/script_sound_script.cpp',[after(/\.property\("volume",\s*&CScriptSound::GetVolume,\s*&CScriptSound::SetVolume\)/,'.property("position", &CScriptSound::GetPosition, &CScriptSound::SetPosition)')]);
  patch('../xrServerEntities/xrServer_Objects_ALife_Items_script.cpp',[after(/\("cse_alife_inventory_item"\)/,
    '.def("has_upgrade", +[](CSE_ALifeInventoryItem* self, LPCSTR id) { return self->has_upgrade(id); })',
    '.def("add_upgrade", +[](CSE_ALifeInventoryItem* self, LPCSTR id) { self->add_upgrade(id); })')]);
  patch('../xrGame/F1.cpp',[
    [/class_<CWeaponAmmo,CGameObject>\("CWeaponAmmo"\)\s*\.def\(constructor<>\(\)\)/,s=>s+'\n\t\t\t.def("Weight", &CWeaponAmmo::Weight)\n\t\t\t.def("Cost", &CWeaponAmmo::Cost)'],
    [/class_<CMedkit,CGameObject>\("CMedkit"\)/,s=>'class_<CEatableItem>("CEatableItem")\n\t\t\t'+
      def('CEatableItem','Empty','GetMaxUses','GetRemainingUses=GetPortionsNum','SetRemainingUses','Weight','Cost').join('\n\t\t\t')+',\n\t\t'+s]]);

  // Anomaly reads these two as methods, AXR scripts as fields.
  patch('../xrServerEntities/xrServer_Objects_ALife_Monsters_script.cpp',[
    [/(character_icon_script\([^)]*\)\s*\{\s*return ta->)m_character_name/,s=>s.replace('m_character_name','m_character_icon')],
    [/void CSE_ALifeTraderAbstract::script_register\(lua_State \*L\)/,s=>`#ifdef XRGAME_EXPORTS
static void gammaSetCharacterName(CSE_ALifeTraderAbstract* trader, LPCSTR name)
{
	trader->m_character_name = name;
	if (!g_pGameLevel) return;
	if (auto* owner = smart_cast<CInventoryOwner*>(Level().Objects.net_Find(trader->object_id()))) owner->SetName(name);
}
template <typename Class> static Class gammaCharacterFields(Class&& self)
{
	if (FS.path_exist("$gre_gamma$"))
		return std::move(self)
			.def("character_name", &character_name_script)
			.def("character_icon", &character_icon_script)
			.def("set_character_name", &gammaSetCharacterName)
			.def("set_character_icon", &set_character_icon_script);
	return std::move(self)
		.property("character_name", &character_name_script, &set_character_name_script)
		.property("character_icon", &character_icon_script, &set_character_icon_script);
}
#else
template <typename Class> static Class gammaCharacterFields(Class&& self) { return std::move(self); }
#endif
`+s],
    [/class_<CSE_ALifeTraderAbstract>\s*\("cse_alife_trader_abstract"\)/,s=>'gammaCharacterFields('+s],
    [/\.property\("character_name"[^\n]*\n\s*\.property\("character_icon"[^\n]*\n#endif[^\n]*/,()=>'#endif\n\t\t)'],
    [/#include "xrServer_script_macroses.h"/,s=>s+'\n#ifdef XRGAME_EXPORTS\n#include "Level.h"\n#include "InventoryOwner.h"\n#endif']]);

  patch('../xrGame/ui/UIStatic_script.cpp',[
    after(/\.def\("TextControl",\s*&CUIStatic::TextItemControl\)/,...def('CUIStatic','SetTextureColor','GetTextureColor','AdjustHeightToText',
      'AdjustWidthToText','InitTextureEx','EnableHeading','GetHeading','SetHeading','SetConstHeading','GetConstHeading'))]);
  patch('../xrGame/ui/UIWindow_script.cpp',[
    [/#include "UIWindow.h"/,s=>s+'\n#include "UIHint.h"'],
    after(/\.def\("IsShown",\s*&CUIWindow::IsShown\)/,'.def("IsCursorOverWindow", &CUIWindow::CursorOverWindow)',
      '.def("GetAbsoluteRect", +[](CUIWindow* self, Frect& result) { self->GetAbsoluteRect(result); })'),
    after(/\.def\("ShowDialog",\s*&CUIDialogWnd::ShowDialog\)/,'.def("AllowMovement", &CUIDialogWnd::GammaAllowMovement)'),
    [/class_<CUIFrameWindow, CUIWindow>\("CUIFrameWindow"\)/,s=>'class_<UIHint, CUIWindow>("UIHint")\n\t\t.def(constructor<>())\n\t\t'+
      def('UIHint','SetWidth','SetHeight','SetHintText=set_text','GetHintText=get_text').join('\n\t\t')+',\n\n\t\t'+s]]);
  patch('../xrGame/ui/UIDialogWnd.h',[
    [/virtual bool StopAnyMove\s*\(\)\s*\{return true;\}/,()=>'bool gammaMovement = false;\n\tvoid GammaAllowMovement(bool value) { gammaMovement = value; }\n\tvirtual bool StopAnyMove() { return !gammaMovement; }']]);
  patch('../xrGame/ui/UITrackBar.h',[
    [/float\s+GetFValue\s*\(\)\{return m_f_val;\}/,s=>s+'\n\tvoid SetIValue(int value) { m_i_val = value; UpdatePos(); }\n\tvoid SetFValue(float value) { m_f_val = m_b_is_float ? value : float(iFloor(value)); UpdatePos(); }']]);
  patch('../xrGame/ui/UIButton_script.cpp',[after(/\.def\("GetFValue",\s*&CUITrackBar::GetFValue\)/,...def('CUITrackBar','SetIValue','SetFValue'))]);
  patch('../xrGame/ui/UIProgressBar_script.cpp',[after(/\.def\("GetRange_max",\s*&CUIProgressBar::GetRange_max\)/,
    '.def("ShowBackground", &CUIProgressBar::ShowBackground)',
    '.def("SetColor", +[](CUIProgressBar* self, u32 color) { self->m_UIProgressItem.SetTextureColor(color); })')]);
  patch('../xrGame/ui/UIListBox_script.cpp',[after(/\.def\("GetSelectedIndex",\s*&CUIListBox::GetSelectedIDX\)/,...def('CUIListBox','SetSelectedIndex=SetSelectedIDX','SetItemHeight'))]);
  patch('../xrGame/ui/UIComboBox_script.cpp',[after(/\.def\("CurrentID",\s*&CUIComboBox::CurrentID\)/,...def('CUIComboBox','SetCurrentIdx=SetItemIDX'),
    '.def("GetCurrentIdx", +[](CUIComboBox* self) { return self->m_list_box.GetSelectedIDX(); })')]);
  patch('../xrGame/ui/UIPropertiesBox_script.cpp',[[/#include "UIPropertiesBox.h"/,s=>s+'\n#include "UIListBoxItem.h"'],after(/\.def\("Hide",\s*&CUIPropertiesBox::Hide\)/,...def('CUIPropertiesBox','GetSelectedItem=GetClickedItem'))]);

  patch('../xrGame/UIZoneMap.h',[[/bool\s+visible;/,s=>s+'\n\tbool gammaDisabled = false;']]);
  patch('../xrGame/UIZoneMap.cpp',[
    [/if \( !visible \)/,()=>'if (!visible || gammaDisabled)'],
    [/void CUIZoneMap::Update\(\)\s*\{/,s=>s+'\n\tif (gammaDisabled) return;']]);
  patch('../xrGame/ui/UIHudStatesWnd.h',[
    [/CUIProgressBar\*\s+m_ui_health_bar;/,s=>s+'\n\tCUIProgressBar* gammaPsyBar = nullptr;\n\tbool gammaHealthShown = true, gammaStaminaShown = true, gammaPsyShown = true;']]);
  patch('../xrGame/ui/UIHudStatesWnd.cpp',[
    [/m_ui_stamina_bar\s*= UIHelper::CreateProgressBar\( xml, "progress_bar_stamina", this \);/,s=>s+
      '\n\tif (xml.NavigateToNode("progress_bar_psy", 0)) gammaPsyBar = UIHelper::CreateProgressBar(xml, "progress_bar_psy", this);'],
    [/void CUIHudStatesWnd::UpdateHealth\( CActor\* actor \)\s*\{/,s=>s+
      '\n\tif (m_ui_health_bar->IsShown() != gammaHealthShown) m_ui_health_bar->Show(gammaHealthShown);'+
      '\n\tif (m_ui_stamina_bar->IsShown() != gammaStaminaShown) m_ui_stamina_bar->Show(gammaStaminaShown);'+
      '\n\tif (gammaPsyBar) {\n\t\tif (gammaPsyBar->IsShown() != gammaPsyShown) gammaPsyBar->Show(gammaPsyShown);'+
      '\n\t\tfloat psy = actor->conditions().gammaPsyBar;\n\t\tclamp(psy, 0.f, 1.f);\n\t\tgammaPsyBar->SetProgressPos(psy * 100.f);\n\t}']]);
  patch('../xrGame/ui/UIActorMenu_script.cpp',[
    after(/\.def_readonly\("visible",\s*&CUIZoneMap::visible\)/,'.def_readwrite("disabled", &CUIZoneMap::gammaDisabled)'),
    after(/\.def_readonly\("m_ui_health_bar",\s*&CUIHudStatesWnd::m_ui_health_bar\)/,
      '.def_readwrite("m_ui_health_bar_show", &CUIHudStatesWnd::gammaHealthShown)',
      '.def_readwrite("m_ui_stamina_bar_show", &CUIHudStatesWnd::gammaStaminaShown)',
      '.def_readonly("m_ui_psy_bar", &CUIHudStatesWnd::gammaPsyBar)',
      '.def_readwrite("m_ui_psy_bar_show", &CUIHudStatesWnd::gammaPsyShown)')]);

  patch('../xrGame/script_hit.h',[
    [/int\s+m_tHitType;/,s=>s+'\n\tu16 gammaWeapon = 0;\n\tu32 gammaBullet = u32(-1);']]);
  patch('../xrGame/script_game_object2.cpp',[[/HS\.weaponID = 0;/,()=>'HS.weaponID = tLuaHit.gammaWeapon;']]);
  patch('../xrGame/script_hit_script.cpp',[
    after(/\.def_readwrite\("type",\s*&CScriptHit::m_tHitType\)/,'.def_readwrite("weapon_id", &CScriptHit::gammaWeapon)','.def_readonly("bullet_id", &CScriptHit::gammaBullet)')]);
  patch('../xrServerEntities/script_fvector_script.cpp',[
    [/#include "script_fvector.h"/,s=>s+'\n\nextern void gammaHudToWorld(Fvector& position);'],
    // Static helpers: vector.generate_orthonormal_basis(...).
    after(/\.def\("slide",\s*&Fvector::slide,\s*return_reference_to<1>\(\)\)/,'.scope()[','\tdef("generate_orthonormal_basis", &Fvector::generate_orthonormal_basis),','\tdef("generate_orthonormal_basis_normalized", &Fvector::generate_orthonormal_basis_normalized)',']'),
    after(/\.def\("distance_to_xz",\s*&Fvector::distance_to_xz\)/,'.def("distance_to_xz_sqr", &Fvector::distance_to_xz_sqr)',
      ...[['add','+'],['sub','-'],['mul','*'],['div','/']].map(([name,op])=>
        '.def("'+name+'", +[](Fvector& self, float x, float y, float z) -> Fvector& { self.set(self.x '+op+' x, self.y '+op+' y, self.z '+op+' z); return self; }, return_reference_to<1>())'),
      '.def("hud_to_world", &gammaHudToWorld)',
      '.def("project", +[](Fvector& self, const Fvector& u, const Fvector& v) -> Fvector& { self.mul(v, u.dotproduct(v) / v.square_magnitude()); return self; }, return_reference_to<1>())'),
    [/class_<Fvector2>\("vector2"\)/,s=>s+'\n\t\t\t.def("normalize", (Fvector2& (Fvector2::*)())(&Fvector2::normalize), return_reference_to<1>())'],
    [/class_<Fbox>\("Fbox"\)/,s=>'class_<Fvector4>("vector4")\n\t\t\t'+[
      ...['x','y','z','w'].map(x=>'.def_readwrite("'+x+'", &Fvector4::'+x+')'),'.def(constructor<>())',
      '.def("set", +[](Fvector4& self, float x, float y, float z, float w) -> Fvector4& { return self.set(x, y, z, w); }, return_reference_to<1>())',...refs('Fvector4','set','const Fvector4&'),
      ...[['add','+'],['sub','-'],['mul','*'],['div','/']].map(([name,op])=>'.def("'+name+'", +[](Fvector4& self, float x, float y, float z, float w) -> Fvector4& { return self.set(self.x '+op+' x, self.y '+op+' y, self.z '+op+' z, self.w '+op+' w); }, return_reference_to<1>())'),
      ...['add','sub','mul','div'].flatMap(name=>refs('Fvector4',name,'const Fvector4&','float','const Fvector4&,const Fvector4&','const Fvector4&,float')),
      '.def("clamp", +[](Fvector4& self, const Fvector4& low, const Fvector4& high) -> Fvector4& { ::clamp(self.x, low.x, high.x); ::clamp(self.y, low.y, high.y); ::clamp(self.z, low.z, high.z); ::clamp(self.w, low.w, high.w); return self; }, return_reference_to<1>())',
      '.def("clamp", +[](Fvector4& self, const Fvector4& v) -> Fvector4& { ::clamp(self.x, -_abs(v.x), _abs(v.x)); ::clamp(self.y, -_abs(v.y), _abs(v.y)); ::clamp(self.z, -_abs(v.z), _abs(v.z)); ::clamp(self.w, -_abs(v.w), _abs(v.w)); return self; }, return_reference_to<1>())',
      '.def("similar", &Fvector4::similar)','.def("magnitude", &Fvector4::magnitude)',
      '.def("normalize", &Fvector4::normalize, return_reference_to<1>())','.def("normalize_as_plane", &Fvector4::normalize_as_plane, return_reference_to<1>())',
      '.def("lerp", &Fvector4::lerp, return_reference_to<1>())'].join('\n\t\t\t')+',\n\n\t\t'+s]]);
  patch('../xrServerEntities/script_fmatrix_script.cpp',[
    after(/\.def\("identity",\s*&Fmatrix::identity,\s*return_reference_to<1>\(\)\)/,
      ...['translate','translate_add','translate_over','scale'].flatMap(name=>refs('Fmatrix',name,'const Fvector&','float,float,float')),
      ...refs('Fmatrix','invert','','const Fmatrix&'),
      ...['transform_tiny','transform_dir'].flatMap(name=>[
        '.def("'+name+'", (void (Fmatrix::*)(Fvector&, const Fvector&) const)(&Fmatrix::'+name+'))',
        '.def("'+name+'", (void (Fmatrix::*)(Fvector&) const)(&Fmatrix::'+name+'))']))]);
}
// Weather brightness offsets set by weather.boost_value, in the order of
// GammaWorldLua::boost: ambient, hemisphere, fog, rain, sky, clouds, sun.
export const weatherBoost=[
  [/void CEnvDescriptorMixer::lerp\s*\(CEnvironment\*/,s=>`ENGINE_API Fvector4 GammaWeatherBoost[7] = {};
static void GammaBoost(float* value, u32 index)
{
	const float offset = GammaWeatherBoost[index].x;
	if (offset != 0.f) for (int i = 0; i < 3; ++i) { value[i] += offset; clamp(value[i], 0.f, 1.f); }
}
`+s],
  [/SetMoonPhase\(A, B\);/,s=>s+`
	GammaBoost(&ambient.x, 0);
	GammaBoost(&hemi_color.x, 1);
	GammaBoost(&fog_color.x, 2);
	GammaBoost(&rain_color.x, 3);
	GammaBoost(&sky_color.x, 4);
	GammaBoost(&clouds_color.x, 5);
	GammaBoost(&sun_color.x, 6);`]
];
export const objectExports=[
  [/class_<CScriptGameObject> script_register_game_object2\(/,s=>'#include "GammaObjectLua.inl"\n'+s],
  [/return std::move\(instance\)/,()=>'return GammaObjectLua::extend(std::move(instance))']
];
export const levelExports=[
  [/void CLevel::script_register\(lua_State \*L\)/,s=>'#include "GammaWorldLua.inl"\n'+s],
  [/def\("get_saves_lock_status",\s*get_saves_lock_status\)\s*\];/,s=>s+'\n    GammaWorldLua::expose(L);']
];
export const hudHands=[/void\s+SetScriptItemVisible\(bool visible\);/,s=>s+'\n\tIKinematicsAnimated* gammaHands(bool left) const { return left ? m_model_2 : m_model; }\n\tconst Fmatrix& gammaTransform(bool left) const { return left ? m_transform_2 : m_transform; }'];
export const mapSpots=[/const CMapSpot\*\s+LevelMapSpot\s*\(\)\s*\{return m_level_spot;\}/,s=>s+'\n\tCMapSpot* gammaLevelSpot() { return m_level_spot; }\n\tCMiniMapSpot* gammaMiniMapSpot() { return m_minimap_spot; }'];
