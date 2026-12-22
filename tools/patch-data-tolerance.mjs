// AXR stops the game on content mistakes that Anomaly's engine (Modded Exes,
// xray-monolith) tolerates. GAMMA is authored against the latter, so these
// checks report to the log and continue the way the original does.
const missing=(condition,text,...args)=>`if (${condition}) { Msg("! GRE ${text}", ${args.join(', ')}); `;

export const entityData=[
  [/R_ASSERT2\(!\(\(E->get_killer_id\(\)[\s\S]*?\.c_str\(\)\);\s*m_killer_id\s*= E->get_killer_id\(\);/,()=>
    `m_killer_id = E->get_killer_id();
		${missing('m_killer_id != ALife::_OBJECT_ID(-1) && g_Alive()','entity [%s][%d] is alive but has a killer [%d]','E->name_replace()','E->ID','m_killer_id')}m_killer_id = ALife::_OBJECT_ID(-1); }`]
];
export const creatureData=[
  [/R_ASSERT\(!\(get_health\(\) > 0\.0f && get_killer_id\(\) != u16\(-1\)\)\);/,()=>'// A living creature with a killer is corrected on spawn (CEntity::net_Spawn).']
];
// Anomaly describes torch light in configs, with an optional "<section>_actor"
// variant for the player. AXR reads it from the model's user data.
const torchSource=`const bool gammaConfig = FS.path_exist("$gre_gamma$");
	CInifile* pUserData = gammaConfig ? pSettings : K->LL_UserData();
	const shared_str m_light_section = gammaTorchSection(this->m_light_section, H_Parent());`;
export const torchData=[
  [/BOOL CTorch::net_Spawn\(CSE_Abstract\* DC\)/,s=>`static shared_str gammaTorchSection(const shared_str& section, const CObject* parent)
{
	if (!FS.path_exist("$gre_gamma$") || !parent || parent != Actor()) return section;
	string256 actor;
	xr_sprintf(actor, "%s_actor", section.c_str());
	return pSettings->section_exist(actor) ? shared_str(actor) : section;
}
`+s],
  [/CInifile\* pUserData\s*= K->LL_UserData\(\);\s*R_ASSERT3/,s=>s.replace(/CInifile\*[^;]*;/,()=>torchSource.replace('H_Parent()','Level().Objects.net_Find(e->ID_Parent)'))],
  [/CInifile\* pUserData = K->LL_UserData\(\);\s*R_ASSERT2/,s=>s.replace(/CInifile\*[^;]*;/,()=>torchSource)],
  [/float range\s*= pUserData->r_float\(m_light_section, \(b_r2\) \? "range_r2" : "range"\);\s*light_render->set_color\(clr\);\s*light_render->set_range\(m_fMaxRange\);\s*Fcolor clr_o\s*= pUserData->r_fcolor\(m_light_section, \(b_r2\) \? "omni_color_r2" : "omni_color"\);\s*float range_o\s*=[^;]*;\s*light_omni->set_color\s*\(clr_o\);\s*light_omni->set_range\s*\(range_o\);\s*light_render->set_cone[^;]*;\s*light_render->set_texture[^;]*;\s*glow_render->set_texture[^;]*;\s*glow_render->set_color\s*\(clr\);\s*glow_render->set_radius[^;]*;\s*if/,
    s=>s.replace(/float range\s*=[^;]*;/,x=>x+'\n\tif (gammaConfig) m_fMaxRange = range;')],
  [/m_fMaxRange = pUserData->r_float\(m_light_section, \(b_r2\) \? "max_range_r2" : "max_range"\);\s*m_fCurveRange = pUserData->r_float\(m_light_section, "curve_range"\);\s*float range[^;]*;/,()=>
    `const float range = pUserData->r_float(m_light_section, (b_r2) ? "range_r2" : "range");
	m_fMaxRange = gammaConfig ? range : pUserData->r_float(m_light_section, (b_r2) ? "max_range_r2" : "max_range");
	m_fCurveRange = READ_IF_EXISTS(pUserData, r_float, m_light_section, "curve_range", 20.f);`]
];
export const scopeData=[
  // Anomaly reads the "scopes" key from scripts; the engine uses "scopes_sect".
  [/bool CWeapon::bLoadAltScopesParams\(LPCSTR section\)\s*\{/,s=>s+'\n\tif (FS.path_exist("$gre_gamma$")) return false;\n'],
  // An empty "scope_texture =" means a scope without a 2D overlay (3DSS).
  [/if \(xr_strcmp\(scope_tex_name, "none"\) != 0\)/,()=>'if (scope_tex_name.size() && xr_strcmp(scope_tex_name, "none") != 0)'],
  // The vanilla VSSK and ASH-12 name a silencer section that does not exist.
  [/float CWeapon::Weight\(\) const\s*\{[\s\S]*?\n\}/,s=>`static bool gammaAddon(const shared_str& section)
{
	if (pSettings->section_exist(section)) return true;
	static xr_set<shared_str> reported;
	if (reported.insert(section).second) Msg("! GRE weapon addon section [%s] does not exist", section.c_str());
	return false;
}

`+s.replace(/(Get\w+Name\(\))\.size\(\)/g,(m,name)=>m+' && gammaAddon('+name+')')],
  [/u32 CWeapon::Cost\(\) const\s*\{[\s\S]*?\n\}/,s=>s.replace(/(Get\w+Name\(\))\.size\(\)/g,(m,name)=>m+' && gammaAddon('+name+')')]
];
// GAMMA ships thousands of loose .pe/.pg particles next to particles.xr. They
// replace library entries of the same name.
export const particleDefinition=[
  [/BOOL CPEDef::Load2\(CInifile& ini\)/,s=>'#include "GammaParticleActions.inl"\n\n'+s],
  [/m_APDefaultRotation\s*= ini\.r_fvector3\s*\("align_to_path", "default_rotation"\);\s*\}/,s=>s+'\n\tGammaCompile(ini);']
];
const particleStep=[/void CParticleEffect::OnFrame\(u32 frame_dt\)[\s\S]*?m_MemDT\s*\+= frame_dt;/,s=>s+'\n\t\tconst u32 uDT_STEP = m_Def->m_uStep;\n\t\tconst float fDT_STEP = m_Def->m_fStep;'];
export const hudData=[
  [/R_ASSERT2\(_GetItemCount\(anm\.c_str\(\)\)<=3, anm\.c_str\(\)\);/,s=>s.replace('<=3','<=4')],
  ...['fire_point','fire_point2','shell_point','overheating_smoke_point'].map(name=>[
    new RegExp(`R_ASSERT2\\(pSettings->line_exist\\(sect_name,"${name}"\\)\\s*==[^;]*;`),
    s=>s.replace(/^R_ASSERT2\((pSettings->line_exist\(sect_name,"\w+"\)\s*==\s*pSettings->line_exist\(sect_name,"\w+"\)),[\s\S]*$/,
      (_,same)=>`if (!(${same})) Msg("! GRE HUD [%s]: ${name} and its bone are not both set", sect_name.c_str());`)])
];

export function patchDataTolerance(patch) {
  patch('../Layers/xrRender/ParticleEffectDef.h',[
    [/BOOL\s+Load2\s*\(CInifile& ini\);/,s=>s+'\n\t\tvoid\t\t\t\tGammaCompile\t\t(CInifile& ini);\n\t\tu32\t\t\t\t\tm_uStep = 33;\n\t\tfloat\t\t\t\tm_fStep = .033f;']
  ]);
  patch('../Layers/xrRender/ParticleEffect.cpp',[particleStep]);
  patch('../Layers/xrRender/ParticleGroup.cpp',[
    [/StartRelatedChild\([\s\S]*?vel\.div\(fDT_STEP\);/,s=>s.replace('fDT_STEP','C->GetDefinition()->m_fStep')],
    [/StartFreeChild\([\s\S]*?vel\.div\(fDT_STEP\);/,s=>s.replace('fDT_STEP','C->GetDefinition()->m_fStep')],
    [/M\.translate\(m\.pos\);\s*Fvector vel;\s*vel\.sub\(m\.pos,m\.posB\); vel\.div\(fDT_STEP\);/,s=>s.replace('fDT_STEP','C->GetDefinition()->m_fStep')]
  ]);
  patch('../Layers/xrRender/PSLibrary.cpp',[
    [/bool CPSLibrary::Load\(const char\* nm\)/,s=>`template<class Definition>
static bool gammaLooseParticle(xr_vector<Definition*>& all, xr_map<xr_string, u32>& index, const xr_string& name, CInifile& ini)
{
	auto* def = xr_new<Definition>();
	def->m_Name = name.c_str();
	if (!def->Load2(ini)) {
		xr_delete(def);
		return false;
	}
	const auto found = index.find(name);
	if (found == index.end()) {
		index[name] = u32(all.size());
		all.push_back(def);
	} else {
		xr_delete(all[found->second]);
		all[found->second] = def;
	}
	return true;
}

static void gammaLooseParticles(PS::PEDVec& effects, PS::PGDVec& groups)
{
	string_path root;
	FS.update_path(root, "$game_data$", "particles\\\\");
	FS_FileSet files;
	FS.file_list(files, root, FS_ListFiles, "*.pe,*.pg");
	xr_map<xr_string, u32> effectIndex, groupIndex;
	for (u32 i = 0; i < effects.size(); ++i) effectIndex[effects[i]->m_Name.c_str()] = i;
	for (u32 i = 0; i < groups.size(); ++i) groupIndex[groups[i]->m_Name.c_str()] = i;
	u32 loaded = 0;
	for (const auto& file : files) {
		string_path path, name;
		strconcat(sizeof(path), path, root, file.name.c_str());
		CInifile ini(path, TRUE, TRUE, FALSE);
		xr_strcpy(name, file.name.c_str());
		char* extension = strext(name);
		const bool effect = !_stricmp(extension, ".pe");
		*extension = 0;
		loaded += effect ? gammaLooseParticle(effects, effectIndex, name, ini) : gammaLooseParticle(groups, groupIndex, name, ini);
	}
	Msg("* GRE GAMMA loose particles: %u of %u files, %u effects, %u groups", loaded, u32(files.size()), u32(effects.size()), u32(groups.size()));
}

`+s],
    [/FS\.r_close\s*\(F\);/,s=>s+'\n\n\tif (FS.path_exist("$gre_gamma$")) gammaLooseParticles(m_PEDs, m_PGDs);']
  ]);
  // Hash order put some NPCs on the level before the player. Their scripts read
  // db.actor while spawning, so entities go out by ID: the actor (0) is first.
  patch('../xrGame/xrServer_CL_connect.cpp',[
    [/for\s*\(I=entities\.begin\(\); I!=E; \+\+I\)\s*Perform_connect_spawn\s*\(I->second,CL,P\);/,()=>`xr_vector<u16> order;
	order.reserve(entities.size());
	for (I = entities.begin(); I != E; ++I) order.push_back(I->first);
	std::sort(order.begin(), order.end());
	for (const u16 id : order)
		if (CSE_Abstract* entity = ID_to_entity(id)) Perform_connect_spawn(entity, CL, P);`]
  ]);
  patch('../xrGame/animation_script_callback.cpp',[
    [/R_ASSERT\( m\.valid\( \) \);/,()=>missing('!m.valid()','model [%s] has no cycle [%s]','sa->dcast_PKinematics()->getDebugName().c_str()','anim.c_str()')+'return nullptr; }'],
    [/#include\s+"\.\.\/Include\/xrRender\/KinematicsAnimated\.h"/,s=>s+'\n#include\t"../Include/xrRender/Kinematics.h"']
  ]);
  patch('../xrGame/BoneProtections.cpp',[
    [/R_ASSERT2\s*\(BI_NONE != bone_id, i->first\.c_str\(\)\);\s*m_bones_koeff\.insert/,s=>s.replace(/R_ASSERT2[^;]*;/,'if (bone_id == s16(BI_NONE)) continue;')],
    [/R_ASSERT2\s*\(BI_NONE != bone_id, i->first\.c_str\(\)\);\s*BoneProtection&/,s=>s.replace(/R_ASSERT2[^;]*;/,'if (bone_id == s16(BI_NONE)) continue;')]
  ]);
  patch('../xrGame/ParticlesPlayer.cpp',[
    [/R_ASSERT3\(index != BI_NONE, "Particles bone not found", \*item\.first\);/,()=>missing('index == BI_NONE','particle bone [%s] is missing','*item.first')+'continue; }']
  ]);
  patch('../xrGame/purchase_list.cpp',[
    [/THROW3[^;]*;/,()=>''],
    [/\(float\)atof\(_GetItem\(\*\(\*I\)\.second,1,temp1\)\)/,s=>`_GetItemCount(*(*I).second) >= 2 ? ${s} : 1.f`]
  ]);
  patch('../xrGame/trade_parameters_inline.h',[
    [/THROW3[^;]*;/,()=>''],
    [/\(float\)atof\(_GetItem\(\*\(\*I\)\.second,1,temp1\)\)/,s=>s.replace(',1,',',_GetItemCount(*(*I).second) >= 2 ? 1 : 0,')]
  ]);
  const zone=(field,name)=>[new RegExp(`R_ASSERT2\\s*\\(\\s*${field}\\.valid\\(\\),[\\s\\S]*?\\)\\s*\\)\\s*;`),
    ()=>missing(`!${field}.valid()`,`object [%s]: no animation [%s] in model [%s]`,'cName().c_str()',`Z->${name}.c_str()`,'cNameVisual().c_str()')+'}'];
  patch('../xrGame/ZoneVisual.cpp',[zone('m_attack_animation','attack_animation'),zone('m_idle_animation','startup_animation')]);
  patch('../xrEngine/SkeletonMotions.cpp',[
    [/R_ASSERT2\s*\(\*b_it != BI_NONE,[^;]*;/,()=>missing('*b_it == BI_NONE',"bone '%s' from animations '%s' is missing",'buf','N')+'}']
  ]);
  patch('../Layers/xrRender/SkeletonAnimated.cpp',[
    [/FATAL\("Too many blended motions requisted"\);/,()=>'Msg("! GRE too many blended motions in [%s]", getDebugName().c_str());'],
    [/CBlend\*\s*B\s*=\s*IBlend_Create\s*\(\);\s*_DBG_SINGLE_USE_MARKER;\s*IBlendSetup/,s=>s.replace(/\(\);/,'();\n\tif (!B) return nullptr;')],
    [/CBlend\*\s*B\s*=\s*IBlend_Create\(\);\s*_DBG_SINGLE_USE_MARKER;\s*IFXBlendSetup/,s=>s.replace(/\(\);/,'();\n\tif (!B) return nullptr;')],
    [/CBlend\*\s*CKinematicsAnimated::LL_PlayCycle\s*\(u16 part, MotionID motion_ID, BOOL bMixIn[^{]*\{/,s=>s+'\n\tif (!motion_ID.valid()) return nullptr;'],
    [/CBlend\*\s*CKinematicsAnimated::PlayCycle\s*\(MotionID motion_ID[^{]*\{/,s=>s+'\n\tif (!motion_ID.valid()) return nullptr;'],
    [/CBlend\*\s*CKinematicsAnimated::PlayCycle\s*\(u16 partition[^{]*\{/,s=>s+'\n\tif (!motion_ID.valid()) return nullptr;']
  ]);
}
