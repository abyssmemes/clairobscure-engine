// Apply native editor hooks to the pinned checkout, preserving upstream CP1251.
import { execFileSync } from 'node:child_process';
import { readFileSync, writeFileSync } from 'node:fs';
import { resolve } from 'node:path';

const root = resolve('.build/ix');
const git = (...args) => execFileSync('git', args, {cwd:root,encoding:'latin1'});
if(git('rev-parse','HEAD').trim()!=='70897f6a88a0ae4a399f030aa0018f6b99bd3145')
  throw Error('IX-Ray revision mismatch');
const hooks = new Map();
const include = '#include "../../../../../../sdk/ix/GammaWeatherEditor.h"';
function hook(file, edits) {
  source('src/Editors/LevelEditor/'+file,edits);
}
function source(path, edits, encoding='latin1') {
  const before = Buffer.from(git('show','HEAD:'+path),'latin1').toString(encoding).replaceAll('\r\n','\n');
  const known = new Set([before]);
  let after = before;
  for (const edit of edits) {
    if (edit===null) { known.add(after); continue; }
    const [match,replace] = edit;
    const patched = after.replace(match,replace);
    if (patched===after) throw Error('IX-Ray hook missing: '+match);
    after=patched;
  }
  const current = readFileSync(resolve(root,path),encoding).replaceAll('\r\n','\n');
  if(!known.has(current) && current!==after) throw Error('Local IX-Ray changes in '+path);
  hooks.set(path,{current,after,encoding});
}

const identity='#include "../../../../../../../sdk/ix/GammaIdentity.h"';
hook('Editor/Entry/CustomObject.h', [
  ['#pragma once','$&\n#include "guid.h"'],
  [/shared_str\s+FName;/,'$&\n\txrGUID GammaId = generate_guid();'],
]);
hook('Editor/Entry/CustomObject.cpp', [
  ['#include "stdafx.h"','$&\n'+identity],
  [/bool\s+CCustomObject::LoadLTX[^{]+\{/, '$&\n    if (!GammaSDK::readId(GammaId, ini, sect_name)) return false;'],
  [/bool\s+CCustomObject::LoadStream[^{]+\{/, '$&\n    if (!GammaSDK::readId(GammaId, F)) return false;'],
  [/void\s+CCustomObject::SaveLTX[^{]+\{/, '$&\n    GammaSDK::writeId(GammaId, ini, sect_name);'],
  [/void\s+CCustomObject::SaveStream[^{]+\{/, '$&\n    GammaSDK::writeId(GammaId, F);'],
]);
hook('Editor/Scene/SceneIO.cpp', [
  ['#include "stdafx.h"','$&\n'+identity],
  [/bool EScene::LoadSelection[^{]+\{/, '$&\n    GammaSDK::Instantiate createPlacements;'],
  null,
  [/IX-Ray Level Editor \[/g,'Gamma Ray Editor ['],
  [/Name \+= map_name;/g,'Name += xr_path(map_name).stem().string().c_str();'],
  null,
  // Forge distinguishes missing layers (retain the original compiled data)
  // from authored layers. Still write an existing layer if its last item was removed.
  ['if(_I->second->can_use_inifile())','if (!_I->second->IsNeedSave() && !FS.exist(part_name.c_str())) continue;\n\t\t\t\t\t$&'],
  null,
  ['void EScene::SaveLTX(', '#include "../../../../../../../sdk/ix/GammaSpawnLayer.h"\n$&'],
  [/SynchronizeObjects\(\);\s*if \(!bUndo\)\s*m_RTFlags\.set\(flRT_Unsaved\|flRT_Modified,false\);/,'$&\n\t\tif (!bUndo) GammaSDK::originalSpawn.remember(GetTool(OBJCLASS_SPAWNPOINT),m_GUID,LevelPartName(map_name,OBJCLASS_SPAWNPOINT).c_str());'],
  ['if (!_I->second->IsNeedSave() && !FS.exist(part_name.c_str())) continue;', '$&\n\t\t\t\t\tif (_I->first==OBJCLASS_SPAWNPOINT && GammaSDK::originalSpawn.preserve(_I->second,m_GUID,part_name.c_str())) continue;'],
  null,
  ['#include "../../../../../../../sdk/ix/GammaSpawnLayer.h"', '$&\n#include "../../../../../../../sdk/ix/GammaLevelSave.h"'],
  [/if \(bSaveMain\)\s*\{\s*EFS\.MarkFile\s*\(full_name\.c_str\(\),true\);\s*\}/, ''],
  ['CInifile ini(full_name.c_str(),false,false,true);','CInifile ini(full_name.c_str(),false,false,false);'],
  [/EFS\.MarkFile\s*\(part_name\.c_str\(\),true\);\s*SaveToolLTX\s*\(_I->second->FClassID, part_name.c_str\(\)\);/,
    'if (!GammaSaveTool(_I->second,m_GUID,part_name.c_str())) { m_RTFlags.set(flRT_Unsaved,true); return; }'],
  [/EFS\.MarkFile\s*\(part_name\.c_str\(\),true\);\s*IWriter\* FF\s*= FS.w_open\s*\(part_name.c_str\(\)\);\s*R_ASSERT\s*\(FF\);/,
    'CMemoryWriter output; IWriter* FF = &output;'],
  [/(FF->w\s*\(m_SaveCache\.pointer\(\),m_SaveCache\.size\(\)\);\s*FF->close_chunk\s*\(\);)\s*FS.w_close\s*\(FF\);/,
    '$1\n\t\t\t\t\t\tif (!GammaSDK::levelFile(part_name.c_str(),output)) { m_RTFlags.set(flRT_Unsaved,true); return; }'],
  [/void EScene::SaveLTX\(/,'static bool GammaSaveTool(ESceneToolBase*,xrGUID&,const char*);\n$&'],
  [/m_RTFlags\.set\s*\(flRT_Unsaved,false\);(?=\s*Msg\s*\("Saving time:)/,
    'if (!GammaSDK::levelFile(full_name.c_str(),ini)) { m_RTFlags.set(flRT_Unsaved,true); return; }\n\t\t$&'],
  [/void EScene::SaveToolLTX\([^{}]+\{\s*ESceneToolBase\* tool\s*= GetTool\(clsid\);/,
    '$&\n\tGammaSaveTool(tool,m_GUID,fn);\n}\nstatic bool GammaSaveTool(ESceneToolBase* tool,xrGUID& m_GUID,const char* fn)\n{'],
  [/ini_part.save_as\s*\(\);/,'return GammaSDK::levelFile(fn,ini_part);'],
  [/ini_part.save_as\s*\(\);\s*\}\s*\}\s*\}/,'if (!GammaSDK::levelFile(filename,ini_part)) return false;\n\t\t}\n\t}\n\treturn true;\n}'],
  null,
  [/(bool EScene::ReadObjectsLTX[^{]+\{\s*)string128/,'$1string512'],
  [/(void EScene::SaveObjectsLTX[^{]+\{\s*u32 i\s*=\s*0;\s*)string256/,'$1string512'],
  null,
  ['#include "stdafx.h"', '$&\n#include "../../../../../../../sdk/ix/GammaObjectCatalog.h"'],
  [/void EScene::SaveLTX\([^{]*\{/, '$&\n    if (!bForUndo) GammaSDK::Models::invalidate();'],
  null,
  // What a timeline shows is not what the author has put into the scene.
  ['if (!bForUndo) GammaSDK::Models::invalidate();','$&\n    if (GammaSDK::beforeSceneSave) GammaSDK::beforeSceneSave();'],
]);
hook('Editor/Entry/Group/GroupObject.cpp', [
  ['#include "stdafx.h"','$&\n#include "../../../../../../../../sdk/ix/GammaIdentity.h"'],
  ['if(LoadStream(*R))','GammaSDK::Instantiate createPlacements;\n\t\t$&'],
  null,
  ['#include "../../../../../../../../sdk/ix/GammaIdentity.h"','#include "../../../../../../../../sdk/ix/GammaPrefab.h"'],
  [/m_ObjectsInGroup\.back\(\)\.pObject = object;/,'$&\n\tm_ObjectsInGroup.back().gammaSlot=object->GammaId;'],
  [/Scene->ReadObjectsLTX[^;]+;/,'if (!Scene->ReadObjectsLTX(ini,sect_name,"ingroup",EScene::TAppendObject(this,&CGroupObject::AppendObjectLoadCB),0) || !GammaSDK::Prefab::read(m_ObjectsInGroup,ini,sect_name)) { Clear1(); return false; }'],
  [/Scene->SaveObjectsLTX[^;]+;/,'$&\n\tGammaSDK::Prefab::write(m_ObjectsInGroup,ini,sect_name);'],
  [/Scene->ReadObjectsStream[^;]+;/,'if (!Scene->ReadObjectsStream(F,GROUPOBJ_CHUNK_OBJECT_LIST,EScene::TAppendObject(this,&CGroupObject::AppendObjectLoadCB),0) || !GammaSDK::Prefab::read(m_ObjectsInGroup,F)) { Clear1(); return false; }'],
  [/Scene->SaveObjectsStream[^;]+;/,'$&\n\t\tGammaSDK::Prefab::write(m_ObjectsInGroup,F);'],
  [/VERIFY\(m_ObjectsInGroup.size\(\)\);/g,'if (m_ObjectsInGroup.empty()) return false;'],
  [/\t\tObjectsInGroup\s+ObjectsInGroupBk = m_ObjectsInGroup;[\s\S]+?ClearInternal\s*\(ObjectsInGroupBk\);\s*\n\s*\}else/, '\t\tbres=GammaApplyTemplate(*R);\n\t\tFS.r_close(R);\n\t}else'],
  ['void CGroupObject::FillProp', '#include "../../../../../../../../sdk/ix/GammaGroupApply.inl"\n\n$&'],
  null,
  [/V->OnChangeEvent.bind\s*\(this,&CCustomObject::OnChangeIngroupUnique\);/,'$&\n\t\tGammaSDK::Prefab::properties(items,pref,*it->pObject);'],
  ['object->m_CO_Flags.set\t(flObjectInGroupUnique, false);','object->m_CO_Flags.set(flObjectInGroupUnique|GammaSDK::Prefab::transformMask,false);'],
  [/it->pObject->OnDetach\s*\(\);/,'{ it->pObject->m_CO_Flags.set(GammaSDK::Prefab::transformMask,false); $& }'],
  null,
  ['sdk/ix/GammaPrefab.h"', 'sdk/ix/GammaGroupResource.h"'],
  ['CCustomObject::SaveLTX(ini, sect_name);','$&\n\tif (GammaSDK::Prefab::key(GammaSource)!=GammaSDK::Prefab::Key{}) GammaSource.SaveLTX(ini,sect_name,"gamma_source");'],
  ['CCustomObject::LoadLTX(ini, sect_name);','if (!CCustomObject::LoadLTX(ini, sect_name)) return false;\n\tGammaSDK::Prefab::source(ini,sect_name,GammaSource);'],
  ['CCustomObject::SaveStream(F);','$&\n\tif (GammaSDK::Prefab::key(GammaSource)!=GammaSDK::Prefab::Key{}) F.w_chunk(GammaSDK::Prefab::sourceChunk,&GammaSource,sizeof(GammaSource));'],
  ['CCustomObject::LoadStream(F);','if (!CCustomObject::LoadStream(F)) return false;\n\tGammaSource={};\n\tif (auto size=F.find_chunk(GammaSDK::Prefab::sourceChunk)) {\n\t\tif (size!=sizeof(GammaSource)) return false;\n\t\tF.r(&GammaSource,sizeof(GammaSource));\n\t}'],
  [/void CGroupObject::ReferenceChange[^]+?(?=bool CGroupObject::UpdateReference)/,String.raw`void CGroupObject::ReferenceChange(PropValue* sender)
{
    const auto source=GammaSource;
    GammaSource={};
    if (!UpdateReference(true)) {
        GammaSource=source;
        xr_string old=RefName();
        if (GammaSDK::Prefab::resolve(source,old)) SetRefName(old.c_str());
    }
}

bool CGroupObject::SetReference(const char* ref_name)
{
    shared_str old=m_ReferenceName_;
    const auto source=GammaSource;
    if (!RefCompare(ref_name)) GammaSource={};
    SetRefName(ref_name);
    if (UpdateReference(true)) return true;
    GammaSource=source;
    SetRefName(old.c_str());
    return false;
}

`],
  [/xr_string fn\s*= m_ReferenceName_\.c_str\(\);/,'$&\n\tif (!GammaSDK::Prefab::resolve(GammaSource,fn)) return false;\n\tconst auto resolved=fn;'],
  ['bres=GammaApplyTemplate(*R);',String.raw`xrGUID id{};
        if (GammaSDK::readId(id,*R) && (GammaSource==xrGUID{} || id==GammaSource)) {
            bres=GammaApplyTemplate(*R);
            if (bres) {
                GammaSource=id;
                SetRefName(resolved.c_str());
            }
        }`],
  null,
  ['SetRefName(resolved.c_str());','$&\n                GammaRevision=GammaSDK::Prefab::revision(GammaSDK::Prefab::library()/fn.c_str());'],
  null,
  [/(bool CGroupObject::Load(?:LTX|Stream)\([^\n]*\)\s*\{)/g,'$1\n    GammaSDK::Prefab::LoadDepth level;\n    if (!level.valid()) return false;'],
  ['if (!object->CanAttach())','if (!object->CanAttach() || !GammaCanContain(object))'],
  [/(void CGroupObject::ClearInternal[^{]*\{)[\s\S]*?v.clear\(\);/,'$1\n    while (!v.empty()) {\n        auto* child=v.front().pObject;\n        v.pop_front();\n        child->m_pOwnerObject=nullptr;\n        Scene->RemoveObject(child,false,true);\n        xr_delete(child);\n    }'],
  ['bres=GammaApplyTemplate(*R);','bres=GammaApplyTemplate(*R,id);'],
]);
hook('Editor/Entry/Group/GroupObject.h', [
  ['CCustomObject*	pObject;', '$&\n        xrGUID gammaSlot{};'],
  [/bool\s+UpdateReference/, 'bool            GammaApplyTemplate(IReader& source);\n    $&']
  ,null,
  ['bool            GammaApplyTemplate', 'xrGUID GammaSource{};\n    bool            GammaSaveTemplate(const char* path);\n    $&'],
  null,
  ['xrGUID GammaSource{};', '$&\n    std::filesystem::file_time_type GammaRevision{};'],
  null,
  [/CanAttach\s*\(\) \{return false;\}/,'CanAttach() {return !GetOwner();}'],
  ['bool            GammaApplyTemplate(IReader& source);',
    'bool GammaApplyTemplate(IReader& source,xrGUID asset={});\n    bool GammaCanContain(CCustomObject* child);\nprivate:\n    bool GammaCheckTree(unsigned depth,CCustomObject* banned,xrGUID asset);\n    bool GammaSync(CGroupObject& other,bool apply);\n    bool GammaOverrides();\npublic:'],
]);
hook('Editor/Entry/Group/GroupObjectUtils.cpp', [
  ['case OBJCLASS_SPAWNPOINT:', 'case OBJCLASS_GROUP:\n        $&'],
  [/it->pObject->Set(Position|Rotation|Scale)\(/g,'it->pObject->NumSet$1('],
  ['it->pObject->ScalePivot(m_old, FTransform, amount);',String.raw`if (it->pObject->FClassID==OBJCLASS_GROUP) {
            auto position=it->pObject->GetPosition();
            m_old.transform_tiny(position);
            FTransform.transform_tiny(position);
            it->pObject->Scale(amount);
            it->pObject->NumSetPosition(position);
        } else it->pObject->ScalePivot(m_old, FTransform, amount);`],
]);
hook('Editor/Entry/StaticObject/SceneObject.h', [
  ['m_ReferenceName;', '$&\n    xrGUID GammaResource{};'],
]);
hook('Editor/Entry/StaticObject/SceneObject.cpp', [
  ['#include "stdafx.h"','$&\n#include "../../../../../../../../sdk/ix/GammaObjectCatalog.h"'],
  ['Lib.CreateEditObject(*m_ReferenceName) : 0;', '$&\n    GammaResource={};\n    if (m_pReference) if (auto id=GammaSDK::Models::lookup(m_ReferenceName.c_str())) GammaResource=*id;'],
]);
hook('Editor/Entry/StaticObject/SceneObjectIO.cpp', [
  [/CCustomObject::LoadLTX\s*\(ini, sect_name\);/,'if (!CCustomObject::LoadLTX(ini, sect_name)) return false;'],
  ['CCustomObject::LoadStream(F);','if (!CCustomObject::LoadStream(F)) return false;'],
  null,
  ['#include "stdafx.h"','$&\n#include "../../../../../../../../sdk/ix/GammaObjectCatalog.h"'],
  ['if (!SetReference(ref_name.c_str()))','if (!GammaSDK::Models::read(ini,sect_name,ref_name)) return false;\n        $&'],
  ['if (!SetReference(buf))','if (!GammaSDK::Models::read(F,buf)) return false;\n        $&'],
  ['"reference_name", m_ReferenceName.c_str());','$&\n    GammaSDK::Models::write(m_ReferenceName.c_str(),ini,sect_name);'],
  [/F\.w_stringZ\s*\(m_ReferenceName\);\s*F\.close_chunk\s*\(\);/,'$&\n    GammaSDK::Models::write(m_ReferenceName.c_str(),F);'],
  null,
  [/ini.w_string\s*\(sect_name, "reference_name", m_ReferenceName\.c_str\(\)\);\s*GammaSDK::Models::write\(m_ReferenceName\.c_str\(\),ini,sect_name\);/,'GammaSDK::Models::write(GammaResource,m_ReferenceName.c_str(),ini,sect_name);'],
  [/F\.w_stringZ\s*\(m_ReferenceName\);\s*F\.close_chunk\s*\(\);\s*GammaSDK::Models::write\(m_ReferenceName\.c_str\(\),F\);/,'GammaSDK::Models::write(GammaResource,m_ReferenceName.c_str(),F);'],
]);
hook('LevelEditor.cpp', [
  ['ECORE_API extern bool bIsLevelEditor;', '#include "../../../../../sdk/ix/GammaIdentityCheck.h"\n$&'],
  ['bIsLevelEditor = true;', '$&\n\tif (!strcmp(pCmdLine, "-gamma-verify-ids")) {\n\t\tCore._initialize("GRE", nullptr, false);\n\t\tconst int status = GammaSDK::checkPlacements();\n\t\tCore._destroy();\n\t\treturn status;\n\t}'],
  null,
  ['#include "../../../../../sdk/ix/GammaIdentityCheck.h"','$&\n#include "../../../../../sdk/ix/GammaWorkspace.h"'],
  ['std::jthread s(splash::Show);','const char* check = strstr(pCmdLine, "-gamma-verify-tabs ");\n\tint checkResult = check ? -1 : 0;\n\tunsigned checkFrame = 0;\n\tstd::jthread s;\n\tif (!check) s = std::jthread(splash::Show);'],
  ['MainForm->Frame();','$&\n\t\tif (check && !NeedExit) {\n\t\t\tcheckResult = GammaSDK::Workspace::get().verifyStep(++checkFrame,check+strlen("-gamma-verify-tabs "));\n\t\t\tif (checkResult>=0) { GContentView->Destroy(); NeedExit=true; }\n\t\t}'],
  ['s.join();','if (s.joinable()) s.join();'],
  [/Core\._destroy\(\);\s*return 0;/,'Core._destroy();\n\treturn checkResult;'],
  null,
  ['MainForm->Frame();','if (check) EDevice->b_is_Active=true;\n\t\t$&'],
  null,
  ['if (Event.window.windowID == MainWndID)','if (Event.window.windowID == MainWndID && GammaSDK::Workspace::get().canQuit())'],
  ['UI->ApplyShortCutInput(Event.key.scancode);','if (GammaSDK::Workspace::get().hasAsset() && Event.key.scancode == SDL_SCANCODE_S && (Event.key.mod & SDL_KMOD_CTRL)) {\n\t\t\t\t\t\tif (!Event.key.repeat) GammaSDK::Workspace::get().saveActive();\n\t\t\t\t\t} else $&'],
  null,
  ['GContentView->Init();', 'UILogForm::Hide();\n\t$&'],
  ['if (checkResult>=0) { GContentView->Destroy(); NeedExit=true; }',
   'if (checkResult>=0) { Msg("GRE documents: result=%d frame=%u",checkResult,checkFrame); GContentView->Destroy(); NeedExit=true; }'],
  ['#include "../../../../../sdk/ix/GammaIdentityCheck.h"', '#include "../xrECore/Editor/UILogForm.h"\n$&'],
  null,
  [/UI->KeyDown\(Event.key.scancode, UI->GetShiftState\(\)\);[\s\S]*?else UI->ApplyShortCutInput\(Event.key.scancode\);/,
   `if (GammaSDK::Workspace::get().hasAsset()) {
                        if (!Event.key.repeat && Event.key.scancode == SDL_SCANCODE_S && (Event.key.mod & SDL_KMOD_CTRL))
                            GammaSDK::Workspace::get().saveActive();
                        else UI->CurrentView().m_Camera.KeyDown(Event.key.scancode, UI->GetShiftState());
                    } else {
                        UI->KeyDown(Event.key.scancode, UI->GetShiftState());
                        UI->ApplyShortCutInput(Event.key.scancode);
                    }`],
  ['UI->KeyUp(Event.key.scancode, UI->GetShiftState());','if (GammaSDK::Workspace::get().hasAsset()) UI->CurrentView().m_Camera.KeyUp(Event.key.scancode, UI->GetShiftState()); else $&']
  ,null,
  ['splash::SetProgressStatus(20, "Initializing Level Tools");',`if (!GammaSDK::Project::get().read()) {
        Msg("! GRE: cannot open project.gamma.json or resolve its libraries");
        splash::Close();
        if (s.joinable()) s.join();
        Core._destroy();
        SDL_Quit();
        return 51;
    }
    $&`],
  ['splash::Close();\n\twhile (!NeedExit)', 'splash::Close();\n\tif (strstr(pCmdLine,"-gamma-load-start")) GammaSDK::Project::get().openStart();\n\twhile (!NeedExit)'],
  ['MainForm->Frame();','if (!NeedExit) GammaSDK::Project::get().dispatch();\n\t\t$&']
  ,null,
  ['MainForm->Frame();','$&\n\t\tGammaSDK::Workspace::get().finishFrame();']
  ,null,
  ['#include "../../../../../sdk/ix/GammaWorkspace.h"','$&\n#include "../../../../../sdk/ix/GammaPlayView.h"'],
  ['switch (Event.type)','if (GammaSDK::game.event(Event)) continue;\n\t\t\t$&'],
  ['if (!NeedExit) GammaSDK::Project::get().dispatch();','GammaSDK::game.pump();\n\t\tif (!NeedExit && !GammaSDK::playing()) GammaSDK::Project::get().dispatch();'],
  ['if (s.joinable()) s.join();\n\txr_delete(g_FontManager);','GammaSDK::shutdownGame();\n\t$&'],
  null,
  ['else UI->CurrentView().m_Camera.KeyDown','else if (GammaSDK::Workspace::get().usesViewport()) UI->CurrentView().m_Camera.KeyDown'],
  ['if (GammaSDK::Workspace::get().hasAsset()) UI->CurrentView().m_Camera.KeyUp(Event.key.scancode, UI->GetShiftState());','if (GammaSDK::Workspace::get().hasAsset()) { if (GammaSDK::Workspace::get().usesViewport()) UI->CurrentView().m_Camera.KeyUp(Event.key.scancode, UI->GetShiftState()); }'],
  null,
  [/case SDL_EVENT_KEY_DOWN:\s*if \(UI\)\s*\{/, '$&\n                    if (GammaSDK::Workspace::get().commandKey(Event.key)) break;']
  ,null,
  ['#include "../../../../../sdk/ix/GammaPlayView.h"','$&\n#include "../../../../../sdk/ix/GammaBridge.h"'],
  ['if (strstr(pCmdLine,"-gamma-load-start"))','if (!check) GammaSDK::bridge.open();\n\t$&'],
  ['GammaSDK::game.pump();','$&\n\t\tif (!NeedExit) GammaSDK::bridge.pump();'],
  ['GammaSDK::shutdownGame();','GammaSDK::bridge.close();\n\t$&'],
  null,
  // The game runs in its own window next to the editor.
  ['if (GammaSDK::game.event(Event)) continue;\n\t\t\t',''],
  ['if (!NeedExit && !GammaSDK::playing()) GammaSDK::Project','if (!NeedExit) GammaSDK::Project'],
  null,
  [/(\t+)case SDL_EVENT_KEY_DOWN:/,'$1case SDL_EVENT_DROP_FILE:\n$1\tif (Event.drop.data) GammaSDK::Importer::get().drop(std::filesystem::path(reinterpret_cast<const char8_t*>(Event.drop.data)));\n$1\tbreak;\n$&'],
  null,
  // Plugins of the editor, see sdk/extensions/README.md.
  ['sdk/ix/GammaBridge.h"','$&\n#include "../../../../../sdk/ix/GammaExtensions.h"'],
  ['GammaSDK::bridge.open();','{ $& GammaSDK::Extensions::get().start(); }'],
  ['GammaSDK::bridge.pump();','{ $& GammaSDK::Extensions::get().pump(); }'],
  ['GammaSDK::bridge.close();','GammaSDK::Extensions::get().close();\n\t$&'],
  null,
  ['sdk/ix/GammaExtensions.h"','$&\n#include "../../../../../sdk/ix/GammaProjects.h"'],
  ['Extensions::get().start();','$& GammaSDK::Projects::get().start();'],
  ['Extensions::get().pump();','$& GammaSDK::Projects::get().pump();'],
  ['GammaSDK::Extensions::get().close();','GammaSDK::Projects::get().close();\n\t$&'],
  null,
  // Started by its icon: the last project is prepared and opened
  ['if (!check) s = std::jthread(splash::Show);',`$&
	if (!check && !strstr(pCmdLine, "-fsltx ")) {
		splash::SetProgressStatus(3, "Preparing the project");
		const auto why = GammaSDK::Start::open();
		splash::Close();
		if (s.joinable()) s.join();
		if (!why.empty()) MessageBoxA(nullptr, why.c_str(), "Clair Obscure Editor", MB_ICONWARNING);
		SDL_Quit();
		return why.empty() ? 0 : 52;
	}`],
]);
hook('UI/UIMainMenuForm.cpp', [
  ['#include "IconsFontAwesome6.h"','$&\n'+include],
  [/if \(ImGui::BeginMenu\("Windows"\)\)\s*\{/, '$&\n\t\t\tGammaSDK::menu();'],
  ['ImGui::PopStyleVar(1);','$&\n\tGammaSDK::draw();'],
  null,
  [/ImGui::ProgressBar\(UI->ProgressStatus[\s\S]*?ImGui::Text\(UI->ProgressStatusName.c_str\(\)\);/,'ImGui::ProgressBar(UI->ProgressStatus / 100.f, {250, 22}, "");'],
  null,
  ['#include "../../../../../../sdk/ix/GammaWeatherEditor.h"','$&\n#include "../../../../../../sdk/ix/GammaWorkspace.h"'],
  [/DrawMenuItemI\("Save", ICON_FA_FLOPPY_DISK[^\n]+\s*DrawMenuItemI\("Save As\.\.\.",[^\n]+/,
   'if (GammaSDK::Workspace::get().hasAsset()) {\n\t\t\t\tif (ImGui::MenuItem("Save Asset", "Ctrl+S")) GammaSDK::Workspace::get().saveActive();\n\t\t\t} else {\n\t\t\t\t$&\n\t\t\t}']
  ,null,
  [/DrawMenuItemI\("Clear"[\s\S]*?(?=if \(GammaSDK::Workspace::get\(\).hasAsset\(\)\))/,'if (!GammaSDK::Workspace::get().hasAsset()) {\n\t\t\t\t$&}\n\t\t\t'],
  [/DrawMenuItemI\("Open Selection"[\s\S]*?(?=DrawMenuItemI\("Quit")/,'if (!GammaSDK::Workspace::get().hasAsset()) {\n\t\t\t\t$&}\n\t\t\t'],
  ['ImGui::MenuItem(str.c_str(), "")','ImGui::MenuItem((xr_path(str.c_str()).xfilename() + "###" + str.c_str()).c_str(), "")'],
  [/if \(ImGui::BeginMenu\("(Scene|Compile|Objects)"\)\)/g,'if (!GammaSDK::Workspace::get().hasAsset() && ImGui::BeginMenu("$1"))']
  ,null,
  ['DrawMenuItemI("Open", ICON_FA_FILE_IMPORT, COMMAND_LOAD);','$&\n\t\t\t\tGammaSDK::Project::get().menu();']
  ,null,
  ['#include "IconsFontAwesome6.h"','$&\n#include "../../../../../../sdk/ix/GammaViewport.h"'],
  [/\{\s*bool selected = UIObjectList::IsOpen\(\);/,'if (!GammaSDK::Workspace::get().hasAsset()) {\n\t\t\tif (ImGui::Checkbox("All helpers",&GammaSDK::allHelpers)) UI->RedrawScene();\n\t\t\tImGui::SameLine();\n\t\t\tbool selected = UIObjectList::IsOpen();']
  ,null,
  ['GammaSDK::menu();','$&\n\t\t\tif (ImGui::MenuItem("Compile materials")) GammaSDK::Workspace::get().openCompiler();']
  ,null,
  ['GammaSDK::menu();','$&\n\t\t\tif (ImGui::MenuItem("Game model...")) GammaSDK::Workspace::get().chooseVisual();']
  ,null,
  [/ImGui::BeginMenu\("Compile"\)\) \{/, '$&\n\t\t\tGammaSDK::Workspace::get().compileMenu();']
  ,null,
  ['GammaSDK::menu();','$&\n\t\t\tif (ImGui::MenuItem("Game materials")) GammaSDK::Workspace::get().openMaterials();']
  ,null,
  ['GammaSDK::menu();','$&\n\t\t\tif (ImGui::MenuItem("Shaders")) GammaSDK::Workspace::get().openShaders();'],
  null,
  ['if (ImGui::BeginMenu("File")){','$&\n\t\t\tif (ImGui::MenuItem("New source...")) GammaSDK::Workspace::get().createText();'],
  null,
  ['if (ImGui::BeginMenu("File")){','$&\n\t\t\tif (ImGui::MenuItem("Commands...", "Ctrl+Shift+P")) GammaSDK::Workspace::get().searchCommands();\n\t\t\tif (ImGui::MenuItem("Find objects...", "Ctrl+Shift+O")) GammaSDK::Workspace::get().findObjects();'],
  null,
  ['GammaSDK::menu();','if (ImGui::MenuItem("Gamma Ray Weather")) GammaSDK::Workspace::get().showWeather();'],
  ['GammaSDK::draw();',''],
  [/bool selected = !MainForm->GetWorldPropertiesFrom\(\)->IsClosed\(\);[\s\S]*?MainForm->GetWorldPropertiesFrom\(\)->Close\(\);\s*\}/,
   'if (ImGui::MenuItemI("World Properties", ICON_FA_EARTH_EUROPE)) GammaSDK::Workspace::get().showWorld();'],
  null,
  ['GammaSDK::Workspace::get().createText();','$&\n\t\t\tif (ImGui::MenuItem("New Blueprint...")) GammaSDK::Workspace::get().createText(2);'],
  null,
  ['if (ImGui::MenuItem("Gamma Ray Weather"))','if (ImGui::MenuItem("Game")) GammaSDK::Workspace::get().openGame();\n\t\t\t$&'],
  null,
  ['"Gamma Ray Weather"','"Weather"'],
  null,
  ['ImGui::GetWindowWidth() - 405','ImGui::GetWindowWidth() - 460'],
  [/if \(ImGui::Checkbox\("All helpers"/,'ImGui::PushStyleColor(ImGuiCol_Border, XRay::ImGui::GetEditorColor(XRay::ImGui::EEditorColors::ButtonBorderTint).Value);\n\t\t\tImGui::SetCursorPosY((UI->GetMenuBarButtonHeight() - ImGui::GetFontSize()) / 2.f - ImGui::GetStyle().FramePadding.y);\n\t\t\t$&'],
  [/(UIObjectList::Show\(\);\s*\}\s*\})/,'$1\n\t\t\tImGui::PopStyleColor();'],
  null,
  ['CPluginsManagers& PlugMngr = CPluginsManagers::Instance();','if (GammaSDK::extensionMenu) GammaSDK::extensionMenu();\n\t\t\t$&'],
  null,
  ['if (ImGui::BeginMenu("File")){','$&\n\t\t\tif (GammaSDK::fileMenu) GammaSDK::fileMenu();'],
]);
source('src/Editors/xrECore/Editor/EditObjectProps.cpp',[[/^\s*PHelper\(\).CreateCaption\(items, PrepareKey\(pref, "Face Count"\)[^\n]*/m,'']]);
hook('Nodes/UIMacroView.cpp', [
  ['#include "UIMacroView.h"','$&\n'+include],
  ['std::sort(CommandsList.begin()', 'GammaSDK::registerWeather(CommandsList);\n\t$&'],
  [/\s*auto& io = ImGui::GetIO\(\);/, ''],
  [/\s*ImGui::SameLine\(\);\s*ImGui::Text\("FPS:[^\n]+/, ''],
  [/\bNodes\.erase\s*\([\s\S]*?\n\s*\);/, 'GammaSDK::removeNode(Nodes, Links, HoveredNodeID);'],
  [/CNodeMacro\* Node = \(CNodeMacro\*\)Nodes.front\(\);\s*ExecMacro\(Node\);/,
   'GammaSDK::run(Nodes, [this](CNodeMacro* item){ ExecMacro(item); });'],
  ['MacroType Type = Node->GetType();','if (GammaSDK::weatherCommand(Node->MacroCommandID)) return;\n\t$&'],
  [/\s*for \(INodeUnknown\* Macro : Node->OutNodes\)\s*\{\s*ExecMacro\(\(CNodeMacro\*\)Macro\);\s*\}/, ''],
]);
const core = (file,edits) => source('src/Editors/xrECore/Editor/'+file,edits);
core('imgui_EditorEx.h',[
  ['ECORE_API bool IXBeginMainMenuBar();','$&\nECORE_API void IXSetDocumentTabs(void (*draw)());']
]);
core('imgui_EditorEx.cpp',[
  ['ECORE_API bool IXBeginMainMenuBar()', 'static void (*greTabs)() = nullptr;\nECORE_API void IXSetDocumentTabs(void (*draw)()) { greTabs = draw; }\n$&'],
  ['for (const auto& [Name, Callback] : UI->GeneralTabs)','if (greTabs) greTabs();\n\t\t\telse $&'],
  null,
  ['#include "ModernUI.h"','$&\n#include "../xrEUI/xrUITheme.h"\n#include <SDL3/SDL.h>\n#include "../../../../../../sdk/ix/GammaTheme.h"'],
  ['button_w * 3 + style.WindowPadding.x','button_w * 4 + style.WindowPadding.x'],
  ['{ button_w * 3,button_h }','{ button_w * 4,button_h }'],
  ['		if (ImGui::ImageButton("##IXEndMainMenuBar01"','		// The dark or the light look, always at hand\n		{\n			auto& theme = CUIThemeManager::Get();\n			const bool light = theme.ThemeID == 1;\n			ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase * 1.35f);\n			ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(0, 0));\n			if (ImGui::Button(light ? ICON_FA_MOON "##theme" : "##theme", ControlButtonSize)) theme.Switch(light ? 0 : 1);\n			if (!light) GammaSDK::drawSun(ImGui::GetWindowDrawList(), (ImGui::GetItemRectMin() + ImGui::GetItemRectMax()) * .5f, ImGui::GetFontSize() * .2f);\n			ImGui::PopFont();\n			ImGui::PopStyleVar();\n			ImGui::SetItemTooltip(light ? "Dark theme" : "Light theme");\n		}\n		ImGui::SameLine();\n\n$&'],
  [/(ImGui::ImageButton\("##IXEndMainMenuBar0\d"[^\n]*), ImageSize\)\)/g,'$1, ImageSize, ImVec2(0, 0), ImVec2(1, 1), ImVec4(0, 0, 0, 0), ImGui::GetStyle().Colors[ImGuiCol_Text]))'],
  ['ImVec4(81.f/255.f,36.f/255.f,40.f/255,1.f)','ImVec4(.81f, .13f, .18f, 1.f)'],
  ['ImVec4(71.f/255.f,24.f/255.f,28.f/255,1.f)','ImVec4(.64f, .05f, .15f, 1.f)']
]);
core('ErrorCollectorUI.cpp',[
  ['#include "stdafx.h"','$&\n#include <SDL3/SDL.h>\n#include "../../../../../../sdk/ix/GammaTheme.h"'],
  ['ImGui::PushStyleColor(ImGuiCol_Text, Color);','ImGui::PushStyleColor(ImGuiCol_Text, GammaSDK::ink(Color));'],
  ['ImGui::TextColored(ImVec4(0.55f, 0.75f, 1.0f, 1.0f),','ImGui::TextColored(GammaSDK::ink(ImVec4(0.55f, 0.75f, 1.0f, 1.0f)),']
]);
hook('Viewports/IViewport.h',[
  ['virtual void Render() = 0;', '$&\n    UIRenderForm& form() { return View; }']
]);
for (const type of ['Mesh','Particle']) {
  const mesh = type==='Mesh';
  hook('Viewports/Viewport'+type+'.h',[
    [/\s*UIRenderForm View;/,''],
    ...(mesh ? [['void OpenModel','bool OpenModel'],null,
        ['bool OpenModel(const xr_path& File);','bool OpenModel(const xr_path& File, const char* name);\n    CEditableObject& object() { return *ViewMesh; }']] : [null,
      ['void OpenModel(PS::CPGDef* Part);', `$&
    void restart(PS::CPEDef* effect, PS::CPGDef* group) {
        if (effect) {
            ParticleEffectView->Stop(false);
            ParticleEffectView->Compile(effect);
            ParticleEffectView->Play();
        } else {
            ParticleGroupView->Stop(false);
            ParticleGroupView->Compile(group);
            ParticleGroupView->Play();
        }
    }`]
    ])
  ]);
  hook('Viewports/Viewport'+type+'.cpp',[
    [/LUI->EndEState\(esEditLibrary\);\s*LUI->EndEState\(esEditScene\);\s*LUI->BeginEState\(esEditCustom\);/,
     'if (LUI->GetEState() == esEditScene || LUI->GetEState() == esEditLibrary) {\n\t\tLUI->EndEState();\n\t\tLUI->BeginEState(esEditCustom);\n\t}'],
    ...(mesh ? [['void CViewportMesh::OpenModel','bool CViewportMesh::OpenModel'],
        ['ViewMesh->Load(Str.c_str());','return $&'],null,
        ['OpenModel(const xr_path& File)','OpenModel(const xr_path& File, const char* name)'],
        ['new CEditableObject(Str.c_str())','new CEditableObject(name)']] : [])
  ]);
}
hook('UI/UIMainForm.cpp',[
  ['UIMainForm* MainForm = nullptr;', '#include "../../../../../../sdk/ix/GammaWorkspace.h"\n$&'],
  ['m_Render = new UIRenderForm();','$&\n\tGammaSDK::Workspace::get().attach();'],
  ['UIMainForm::~UIMainForm()\n{','$&\n\tGammaSDK::Workspace::get().detach();'],
  ['m_Render->Draw();','GammaSDK::Workspace::get().draw(*m_Render);'],
  [/LUI->EndEState\(esEditLibrary\);\s*LUI->BeginEState\(esEditScene\);/,
   'if (LUI->GetEState() == esEditCustom || LUI->GetEState() == esEditLibrary) {\n\t\tLUI->EndEState();\n\t\tLUI->BeginEState(esEditScene);\n\t}']
  ,null,
  [/m_LeftBar->Draw\(\);\s*m_Properties->Draw\(\);\s*m_WorldProperties->Draw\(\);/,'if (!GammaSDK::Workspace::get().hasAsset()) {\n\t\t$&\n\t}']
  ,null,
  ['if (UI->ViewID == 0)','if (UI->ViewID == 0 && !GammaSDK::Workspace::get().hasAsset())'],
  null,
  [/m_Properties->Draw\(\);\s*m_WorldProperties->Draw\(\);\s*\}/,'}\n\tGammaSDK::Workspace::get().inspector(*m_Properties);'],null,
  ['DrawFlagMenuItem("Fog", rsFog, ICON_FA_CLOUD);','ImGui::SetNextItemWidth(140);\n\t\t\tif (ImGui::SliderFloat("Brightness", &IXSceneBrightness(), 1.f, 2.f, "%.1f")) GammaSDK::keepLight(IXSceneBrightness());\n\t\t\t$&'],
  ['UIMainForm* MainForm = nullptr;','ECORE_API float& IXSceneBrightness();\n$&']
]);
hook('UI/UILPropertiesForm.cpp',[
  ['#include "stdafx.h"','$&\n#include "../../../../../../sdk/ix/GammaWorkspace.h"'],
  [/if \(XRay::ImGui::BeginDarkChild[\s\S]*?XRay::ImGui::EndDarkChild\(\);\s*\}/,
   'GammaSDK::Workspace::get().inspect(PropUpdateIsCompleted);']
]);
hook('UI/UITopBarForm.cpp',[
  ['#include "UITopBarForm.h"','$&\n#include "../../../../../../sdk/ix/GammaWorkspace.h"'],
  ['if (ImGui::BeginTable("##ToolbarTable"','if (GammaSDK::Workspace::get().hasAsset()) GammaSDK::Workspace::get().toolbar();\n\t\telse $&'],
  [/\}\s*ImGui::EndTable\(\);/,'\tImGui::EndTable();\n\t\t}']
  ,null,
  ['Scene->Play();','GammaSDK::Workspace::get().play();'],
  [/Icons\["play_in_editor_settings"\]->Load\(\);[\s\S]*?ImGui::EndPopup\(\);\s*\}/,''],
  [/ImGui::BeginDisabled\(LTools->IsCompilerRunning\(\) \|\| LTools->IsGameRunning\(\)\);\s*IMGUI_HINT_BUTTON\("PlayPC"[\s\S]*?ImGui::EndDisabled\(\);/,'']
  ,null,
  [/if \(Builder.Compile\(false,false\)\)\s*\{\s*LTools->RunXrLC\(\);\s*\}/,'GammaSDK::Workspace::get().compile("build");'],
  ['if (LTools->IsCompilerRunning() || LTools->IsGameRunning())','if (LTools->GammaStatus==STILL_ACTIVE) { ImGui::BeginDisabled(); IMGUI_HINT_BUTTON("StartPIE", Icons["play_in_editor"], "Start Play in Editor", ImDrawFlags_RoundCornersAll, ClickPlayInEditor); ImGui::EndDisabled(); }\n\t\t\t\telse $&'],
  ['"##ToolbarTable", 10,','"##ToolbarTable", 9,'],
  ['ImGui::TableSetupColumn("Engine");',''],
  [/if \(ImGui::TableNextColumn\(\)\)\s*\{\s*\}/,'']
]);
hook('Editor/Utils/ContentView.h',[
  [/\s*xr_hash_map<xr_string, void\*> ParticlesCache;/,'']
]);
hook('Editor/Utils/ContentView.cpp',[
  ['CContentView* GContentView = nullptr;', '#include "../../../../../../../sdk/ix/GammaWorkspace.h"\n$&'],
  [/CViewportMesh\* MeshView = new CViewportMesh;[\s\S]*?UI->Push\(MeshView\);/,'GammaSDK::Workspace::get().open(Path);'],
  [/CViewportParticle\* MeshView = new CViewportParticle;[\s\S]*?UI->Push\(MeshView\);/,'GammaSDK::Workspace::get().open(Path);'],
  [/\/\/ You might want to implement particle editing[\s\S]*?COMMAND_EDIT_PARTICLE[^\n]+/,'GammaSDK::Workspace::get().open(Data.File);'],
  ['if (FilePath.File.extension() == ".xml")','if (FilePath.File.extension() == ".object") GammaSDK::Workspace::get().open(FilePath.File);\n\t\t\t\telse $&'],
  [/\s*ParticlesCache\[[^\n]+/g,''],
  [/FileInfo.File = Name;\s*FileInfo.File.replace_extension\(ext\);/,'FileInfo.File = xr_string(Name) + "." + ext;'],
  [/FileInfo.File = Name;\s*Files.push_back\(FileInfo\);\s*\}\s*else if \(path.empty\(\) && PEPath.has_parent_path\(\)\)/,
   'FileInfo.File = xr_string(Name) + "." + ext;\n\t\t\tFiles.push_back(FileInfo);\n\t\t}\n\t\telse if (path.empty() && PEPath.has_parent_path())'],
  ['const char* ext, void* Ptr','const char* ext'],
  [/"(pe|pg)", \(\*P[eg]\)/g,'"$1"']
  ,null,
  ['if (FilePath.File.extension() == ".object") GammaSDK','if (FilePath.File.extension() == ".object" || FilePath.File.extension() == ".level") GammaSDK'],
  [/UI->SetStatus\("Level loading\.\.\."\);\s*ExecCommand\(COMMAND_CLEAR\);[\s\S]*?Scene->Load\(Path.xstring\(\).c_str\(\), false\);/,'GammaSDK::Workspace::get().open(Path);'],
  null,
  ['|| FilePath.File.extension() == ".level") GammaSDK','|| FilePath.File.extension() == ".level" || (FilePath.File.extension() != ".xml" && GammaSDK::TextDocument::accepts(FilePath.File))) GammaSDK'],
  [/CUIDialogView::OpenFile\(FilePath.File.xfilename\(\)\);\s*\}/,'$& else GammaSDK::Workspace::get().open(FilePath.File);'],
  [/else if \(Path.extension\(\).string\(\) == ".ltx"[\s\S]*?(?=else if \(Path.extension\(\).string\(\) == ".pg")/,'else if (GammaSDK::TextDocument::accepts(Path)) {\n\t\t\tif (ImGui::MenuItem("Open text")) GammaSDK::Workspace::get().open(Path);\n\t\t}\n\t\t'],
  null,
  ['|| FilePath.File.extension() == ".level"','|| FilePath.File.extension() == ".grbp" $&'],
  ['else if (GammaSDK::TextDocument::accepts(Path))','else if (Path.extension()==".grbp") { if (ImGui::MenuItem("Open Blueprint")) GammaSDK::Workspace::get().open(Path); }\n\t\t$&']
]);

// Any letters in paths, whatever language Windows has
source('src/Editors/LevelEditor/LevelEditor.manifest',[
  ['<dependency>','<application xmlns="urn:schemas-microsoft-com:asm.v3"><windowsSettings><activeCodePage xmlns="http://schemas.microsoft.com/SMI/2019/WindowsSettings">UTF-8</activeCodePage></windowsSettings></application>\n$&']
]);

source('src/xrCore/Platform/Windows/UTF8.cpp',[
  [/(xr_string Platform::ANSI_TO_UTF8\(const xr_string& ansi\)\s*\{)/,'$1\n\tif (IsUTF8(ansi.c_str())) return ansi; // a path from Windows is that already']
]);

const art=resolve('branding').replaceAll('\\','/');
source('src/Editors/LevelEditor/LevelEditor.rc',[
  ['"le_icon.ico"','"'+art+'/gamma-ray.ico"'],null,
  ['/gamma-ray.ico"','/Clair-Obscure-Engine.ico"'],null,
  ['/Clair-Obscure-Engine.ico"','/Clair-Obscure-Editor.ico"']
],'utf16le');
source('src/Editors/xrECore/xrECore.rc',[
  [/IDB_LE\s+PNG\s+"[^"]+"/,'IDB_LE PNG "'+art+'/splash.png"\n112 PNG "'+art+'/gamma-ray.png"'],null,
  ['/splash.png"','/Clair-Obscure-Engine-Icon.png"'],['/gamma-ray.png"','/Clair-Obscure-Engine-Icon.png"'],null,
  [/(IDB_LE PNG "[^"]*)Clair-Obscure-Engine-Icon\.png"/,'$1Clair-Obscure-Engine-Splash.png"'],null,
  [/(112 PNG "[^"]*)Clair-Obscure-Engine-Icon\.png"/,'$1Clair-Obscure-Editor-Icon.png"']
],'utf16le');
hook('Editor/Scene/scene.cpp',[['IX-Ray Level Editor','Gamma Ray Editor'],null,['Gamma Ray Editor','Clair Obscure SDK']]);
core('device.cpp',[
  ['"IX-Ray Editor"','"Gamma Ray Editor"'],null,
  [/if \(EPrefs->start_maximized\)\s*SDL_MaximizeWindow\(g_AppInfo.Window\);[\s\S]*?SDL_RaiseWindow\(g_AppInfo.Window\);/,'if (!strstr(Core.Params, "-gamma-verify-tabs")) {\n\t\t$&\n\t}'],
  [/Set(ForegroundWindow|Focus)\(EDevice->GetHWND\(\)\);/g,'if (!strstr(Core.Params, "-gamma-verify-tabs")) $&']
  ,null,
  ['GRHI->Present();', String.raw`if (strstr(Core.Params,"-gamma-capture-tabs")) {
        static int frame=0;
        if (++frame==9) {
            IDirect3DSurface9* surface=nullptr;
            if (SUCCEEDED(REDevice->GetBackBuffer(0,0,D3DBACKBUFFER_TYPE_MONO,&surface))) {
                const auto hr=D3DXSaveSurfaceToFileA("screenshots\\GRE-materials.png",D3DXIFF_PNG,surface,nullptr,nullptr);
                surface->Release();
                Msg("GRE capture result: %08x",hr);
            }
        }
    }
    GRHI->Present();`],null,
  ['#include "stdafx.h"','$&\n#include <d3dx9.h>']
  ,null,
  ['++frame==9','++frame==24'],null,
  ['if (++frame==24)', '++frame;\n        if (frame==24 || (frame==30 && strstr(Core.Params,"-gamma-load-start")))'],
  ['D3DXSaveSurfaceToFileA("screenshots\\\\GRE-materials.png",','D3DXSaveSurfaceToFileA(frame==24 ? "screenshots\\\\GRE-materials.png" : "screenshots\\\\GRE-level.png",'],
  ['Msg("GRE capture result: %08x",hr);','Msg(frame==24 ? "GRE capture result: %08x" : "GRE level capture: %08x",hr);']
  ,null,
  ['if (frame==24 || (frame==30','if (frame==13 || frame==24 || (frame==30'],
  ['D3DXSaveSurfaceToFileA(frame==24','D3DXSaveSurfaceToFileA(frame==13 ? "screenshots\\\\GRE-compiler.png" : frame==24'],
  ['Msg(frame==24 ? "GRE capture','Msg(frame==13 ? "GRE compiler capture: %08x" : frame==24 ? "GRE capture']
  ,null,
  ['if (frame==13 || frame==24','if (frame==37 || frame==13 || frame==24'],
  ['D3DXSaveSurfaceToFileA(frame==13','D3DXSaveSurfaceToFileA(frame==37 ? "screenshots\\\\GRE-actor.png" : frame==13'],
  ['Msg(frame==13 ? "GRE compiler','Msg(frame==37 ? "GRE actor capture: %08x" : frame==13 ? "GRE compiler']
  ,null,
  ['#include <d3dx9.h>','$&\nstatic bool capturePlay=false;\nECORE_API void IXCapturePlayFrame() { capturePlay=true; }'],
  ['if (frame==37 || frame==13','const bool play=capturePlay; capturePlay=false;\n        if (play || (frame==37 && strstr(Core.Params,"-gamma-verify-actor")) || frame==13'],
  ['D3DXSaveSurfaceToFileA(frame==37','D3DXSaveSurfaceToFileA(play ? "screenshots\\\\GRE-play.png" : frame==37'],
  ['Msg(frame==37 ? "GRE actor','Msg(play ? "GRE Play capture: %08x" : frame==37 ? "GRE actor']
  ,null,
  ['if (play || (frame==37','if (frame==8 || play || (frame==37'],
  ['D3DXSaveSurfaceToFileA(play ?','D3DXSaveSurfaceToFileA(frame==8 ? "screenshots\\\\GRE-game-materials.png" : play ?'],
  ['Msg(play ? "GRE Play capture','Msg(frame==8 ? "GRE game materials capture: %08x" : play ? "GRE Play capture']
  ,null,
  ['if (frame==8 || play','if (frame==7 || frame==9 || play'],
  ['D3DXSaveSurfaceToFileA(frame==8','D3DXSaveSurfaceToFileA(frame==7 ? "screenshots\\\\GRE-shaders.png" : frame==9'],
  ['Msg(frame==8 ? "GRE game materials','Msg(frame==7 ? "GRE shader capture: %08x" : frame==9 ? "GRE game materials']
  ,null,
  ['if (frame==7 || frame==9 || play','const bool hierarchy=frame==31 && strstr(Core.Params,"-gamma-verify-hierarchy");\n        if (hierarchy || frame==7 || frame==9 || play'],
  ['D3DXSaveSurfaceToFileA(frame==7','D3DXSaveSurfaceToFileA(hierarchy ? "screenshots\\\\GRE-hierarchy.png" : frame==7'],
  ['Msg(frame==7 ? "GRE shader','Msg(hierarchy ? "GRE hierarchy capture: %08x" : frame==7 ? "GRE shader'],
  null,
  ['const bool hierarchy=frame==31','const bool textCheck=strstr(Core.Params,"-gamma-verify-text")!=nullptr;\n        $&'],
  ['if (hierarchy || frame==7 || frame==9 || play','if (hierarchy || frame==7 || (frame==9 && !textCheck) || play'],
  ['D3DXSaveSurfaceToFileA(hierarchy','D3DXSaveSurfaceToFileA(textCheck ? "screenshots\\\\GRE-text.png" : hierarchy'],
  ['Msg(hierarchy ? "GRE hierarchy','Msg(textCheck ? "GRE text capture: %08x" : hierarchy ? "GRE hierarchy'],
  null,
  ['const bool textCheck=strstr','const bool commandCheck=strstr(Core.Params,"-gamma-verify-commands")!=nullptr;\n        $&'],
  ['if (hierarchy || frame==7 || (frame==9 && !textCheck) || play','if (commandCheck ? frame==9 : hierarchy || frame==7 || (frame==9 && !textCheck) || play'],
  ['D3DXSaveSurfaceToFileA(textCheck','D3DXSaveSurfaceToFileA(commandCheck ? "screenshots\\\\GRE-commands.png" : textCheck'],
  ['Msg(textCheck ? "GRE text','Msg(commandCheck ? "GRE command capture: %08x" : textCheck ? "GRE text'],
  null,
  ['const bool commandCheck=strstr','const bool inspectorCheck=strstr(Core.Params,"-gamma-verify-inspector")!=nullptr;\n        $&'],
  ['if (commandCheck ? frame==9','if (inspectorCheck ? frame==9 : commandCheck ? frame==9'],
  ['D3DXSaveSurfaceToFileA(commandCheck','D3DXSaveSurfaceToFileA(inspectorCheck ? "screenshots\\\\GRE-inspector.png" : commandCheck'],
  ['Msg(commandCheck ? "GRE command','Msg(inspectorCheck ? "GRE inspector capture: %08x" : commandCheck ? "GRE command'],
  null,
  ['const bool inspectorCheck=strstr','const bool graphCheck=strstr(Core.Params,"-gamma-verify-graph")!=nullptr;\n        $&'],
  ['if (inspectorCheck ? frame==9','if (graphCheck ? frame==15 : inspectorCheck ? frame==9'],
  ['D3DXSaveSurfaceToFileA(inspectorCheck','D3DXSaveSurfaceToFileA(graphCheck ? "screenshots\\\\GRE-blueprint.png" : inspectorCheck'],
  ['Msg(inspectorCheck ? "GRE inspector','Msg(graphCheck ? "GRE graph capture: %08x" : inspectorCheck ? "GRE inspector'],
  null,
  ['if (graphCheck ? frame==15','if (graphCheck ? (frame==15 || play)'],
  ['D3DXSaveSurfaceToFileA(graphCheck','D3DXSaveSurfaceToFileA(graphCheck && play ? "screenshots\\\\GRE-step.png" : graphCheck'],
  null,
  ['ECORE_API void IXCapturePlayFrame()','static xr_string captureFile;\nstatic int captureState=0;\nECORE_API void IXCaptureFrame(const char* path) { captureFile=path; captureState=1; }\nECORE_API int IXCaptureResult() { return captureState; }\n$&'],
  ['if (strstr(Core.Params,"-gamma-capture-tabs")) {',`if (captureState==1) {
        IDirect3DSurface9* surface=nullptr;
        captureState=-1;
        if (SUCCEEDED(REDevice->GetBackBuffer(0,0,D3DBACKBUFFER_TYPE_MONO,&surface))) {
            if (SUCCEEDED(D3DXSaveSurfaceToFileA(captureFile.c_str(),D3DXIFF_PNG,surface,nullptr,nullptr))) captureState=0;
            surface->Release();
        }
    }
    $&`],null,
  ['"Gamma Ray Editor"','"Clair Obscure SDK"']
]);
source('src/Editors/xrEUI/XrUIManager.cpp',[
  ['io.ConfigFlags |= ImGuiConfigFlags_ViewportsEnable;','io.ConfigFlags &= ~ImGuiConfigFlags_ViewportsEnable;'],null,
  ['#include "imgui_internal.h"','$&\n#include "../../../../../sdk/ix/GammaDock.h"'],
  ['ImGui::DockSpace(dockMain);','GammaSDK::initialLayout(dockMain);\n\t\t$&'],
  null,
  // Two looks, dark and light, and letters of the system; the fixed ones stay the first font, for code
  ['	CUIThemeManager::Get().InitDefault();','	CUIThemeManager::Get().InitDefault(GammaSDK::savedTheme(CUIThemeManager::Get().ThemeID==1 ? 1 : 0));'],
  ['#include "../../../../../sdk/ix/GammaDock.h"','$&\n#include "../../../../../sdk/ix/GammaTheme.h"'],
  ['	if (!OldFont.empty())\n','	if (const char* letters = "C:\\\\Windows\\\\Fonts\\\\segoeui.ttf"; std::filesystem::exists(letters))\n	{\n		FontsStorage["segoeui.ttf"] = io.Fonts->AddFontFromFileTTF(letters, XRay::ImGui::GetEditorSize(XRay::ImGui::EEditorSizes::FontSize));\n		io.FontDefault = FontsStorage["segoeui.ttf"];\n		ImCurrentFont = "segoeui.ttf";\n	}\n	$&'],
  ['	LazyFonts.clear();\n','$&	CUIThemeManager::Get().Apply();\n']
]);
source('src/Editors/xrEUI/xrUITheme.h',[
  ['	void Show(bool value);','$&\n	// The other look, from the next frame on\n	void Switch(int id) { Wanted = id; }\n	void Apply();\n	int Wanted = -1;']
]);
source('src/Editors/xrEUI/xrUITheme.cpp',[
  ['#include "../xrEUI/ModernUI.h"','$&\n#include <SDL3/SDL.h>\n#include "../../../../../sdk/ix/GammaTheme.h"'],
  ['void CUIThemeManager::Show(bool value)','void CUIThemeManager::Apply()\n{\n	if (Wanted < 0) return;\n	InitDefault(Wanted);\n	GammaSDK::keepTheme(Wanted);\n	Wanted = -1;\n}\n\n$&'],
  ['"Dark Blue"','"Dark"'],['"Visual Studio"','"Light"'],
  [/\t\tImGui::SameLine\(\);\s*if \(ImGui::Button\("Dark Orange"\)\)\s*\{\s*InitDefault\(2\);\s*\}/,''],
  ['	//style.ChildBorderSize = 0.0f;','	GammaSDK::paintTheme(ThemeID == 1);\n$&'],
  ['style.FrameBorderSize					= 0.0f;','style.FrameBorderSize					= 1.0f;'],
  ['style.ItemSpacing						= ImVec2(4.f, 2.f);','style.ItemSpacing						= ImVec2(6.f, 4.f);'],
  ['style.ItemInnerSpacing					= ImVec2(2.f, 2.f);','style.ItemInnerSpacing					= ImVec2(6.f, 4.f);\n	style.PopupRounding						= 6.0f;'],
  [/log_color_default = [\s\S]*?log_color_debug = [^\n]+/,'log_color_default = GammaSDK::ink(ImVec4(1.00f, 1.00f, 1.00f, 1.00f));\n	log_color_error = GammaSDK::ink(ImVec4(1.00f, 0.48f, 0.45f, 1.00f));\n	log_color_warning = GammaSDK::ink(ImVec4(0.89f, 0.70f, 0.25f, 1.00f));\n	log_color_debug = GammaSDK::ink(ImVec4(0.57f, 0.60f, 0.63f, 1.00f));']
]);
const look=(name,...rows)=>[new RegExp('std::array<ImColor, [^>]+> '+name+' =\\s*\\{[^}]*\\};'),'std::array<ImColor, 26> '+name+' =\n{\n\t'+rows.join(',\n\t')+'\n};'];
source('src/Editors/xrEUI/ModernUI.cpp',[
  // Base, accent, toolbar button, background, table, tab bar, panel, panel border, button, its border, icons, panel background, hover, active
  look('DarkBlueTheme','ImColor(43, 45, 48, 255)','ImColor(58, 107, 196, 255)','ImColor(50, 52, 56, 255)','ImColor(30, 31, 34, 255)','ImColor(50, 52, 56, 255)','ImColor(30, 31, 34, 255)','ImColor(43, 45, 48, 255)','ImColor(50, 52, 56, 255)','ImColor(58, 60, 65, 255)','ImColor(90, 93, 99, 255)','ImColor(157, 160, 168, 255)','ImColor(30, 31, 34, 255)','ImColor(1.f, 1.f, 1.f, 0.07f)','ImColor(1.f, 1.f, 1.f, 0.13f)'),
  look('VSTheme','ImColor(223, 225, 229, 255)','ImColor(63, 111, 196, 255)','ImColor(211, 213, 219, 255)','ImColor(211, 213, 219, 255)','ImColor(211, 213, 219, 255)','ImColor(211, 213, 219, 255)','ImColor(223, 225, 229, 255)','ImColor(211, 213, 219, 255)','ImColor(211, 213, 219, 255)','ImColor(185, 189, 199, 255)','ImColor(95, 99, 110, 255)','ImColor(211, 213, 219, 255)','ImColor(0.f, 0.f, 0.f, 0.06f)','ImColor(0.f, 0.f, 0.f, 0.12f)'),
  // The mixed colours are made of the plain ones, which must be there first
  ['	EditorColors.clear();','$&\n	for (int i = 0; i <= int(EEditorColors::TableActive); ++i) GetEditorColor(EEditorColors(i));'],
  [/4\.0f, (\s*)\/\/ ButtonRadius/,'6.0f, $1// ButtonRadius']
]);
source('src/Editors/xrEUI/ModernUI_widgets.cpp',[
  ['#include "ModernUI.h"','$&\n#include <SDL3/SDL.h>\n#include "../../../../../sdk/ix/GammaTheme.h"\n#include "../../../../../sdk/ix/GammaIcon.h"'],
  // On the light look an icon changes its white for dark; on a pressed button it stays white
  [/dl->AddImage\(texture, img_min, img_max\);/g,'GammaSDK::drawIcon(dl, texture, img_min, img_max, toggle && *toggle);'],
  [/(XRay::ImGui::Button\(const char\* label[\s\S]*?)ImU32       text_col    = ::ImGui::GetColorU32\(ImGuiCol_Text\);/,'$1ImU32       text_col    = toggle && *toggle ? IM_COL32_WHITE : ::ImGui::GetColorU32(ImGuiCol_Text);']
]);
hook('UI/UILeftBarForm.cpp',[
  ['					ImGui::Text(tool->ClassDesc());','					ImGui::PushStyleColor(ImGuiCol_Text, IsActive ? ImVec4(1, 1, 1, 1) : ImGui::GetStyle().Colors[ImGuiCol_Text]);\n$&\n					ImGui::PopStyleColor();']
]);
// The textures count on the brightness of the game: the scene is laid once more over itself
core('UIRenderForm.cpp',[[/\s*\/\/Statistic\s*DrawStatistics\(\);/,''],null,
  ['draw_list->AddImage(UI->Views[ViewportID].RTFreez->pSurface->GetRawTexture(), canvas_pos, ImVec2(canvas_pos.x + canvas_size.x, canvas_pos.y + canvas_size.y));',
   '$&\n\t\tif (const float more = psDeviceFlags.is(rsEnvironment) ? 0.f : IXSceneBrightness() - 1.f; more > .01f)\n\t\t{\n\t\t\tdraw_list->AddCallback([](const ImDrawList*, const ImDrawCmd*) { RDevice->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_ONE); RDevice->SetRenderState(D3DRS_DESTBLEND, D3DBLEND_ONE); }, nullptr);\n\t\t\tdraw_list->AddImage(UI->Views[ViewportID].RTFreez->pSurface->GetRawTexture(), canvas_pos, ImVec2(canvas_pos.x + canvas_size.x, canvas_pos.y + canvas_size.y), ImVec2(0, 0), ImVec2(1, 1), ImGui::GetColorU32(ImVec4(more, more, more, 1.f)));\n\t\t\tdraw_list->AddCallback(ImDrawCallback_ResetRenderState, nullptr);\n\t\t}'],
  ['#include "stdafx.h"','$&\n#include <SDL3/SDL.h>\n#include "../../../../../../sdk/ix/GammaTheme.h"'],
  ['#include <imgui_internal.h>','$&\nECORE_API float& IXSceneBrightness() { static float light = GammaSDK::savedLight(); return light; }']
]);
core('ui_main.cpp',[
  ['#include "imgui_EditorEx_Icons.h"','$&\n#include "../../../../../../sdk/ix/GammaBrand.h"'],
  [/chezze_svg_temporary::RasterizeSvg\(IX_RAY_LOGO[^\n]+/,'GammaSDK::headerLogo();']
  ,null,
  ['if (psDeviceFlags.is(rsDrawGrid))','if (ViewID==0 && psDeviceFlags.is(rsDrawGrid))']
]);
source('src/Editors/xrEUI/Windows/Help.cpp',[
  ['TextCentered("IX-Ray SDK 1.0");','TextCentered("Gamma Ray Editor");\n\t\tImGui::HyperLink("IX-Ray SDK", "https://github.com/ixray-team/ixray-1.6-stcop", true);'],null,
  ['Gamma Ray Editor','Clair Obscure SDK']
]);
source('src/xrPlay/Splash.cpp',[
  ['WINDOW_HEIGHT = surface->h;', '$&\n#ifdef _EDITOR\n\t\tWINDOW_WIDTH = (std::min)(720, surface->w);\n\t\tWINDOW_HEIGHT = WINDOW_WIDTH * surface->h / surface->w;\n\t\tconst char* title = "Gamma Ray Editor";\n#else\n\t\tconst char* title = "IX-Ray Engine";\n#endif'],
  ['SDL_CreateWindowAndRenderer("IX-Ray Engine",','SDL_CreateWindowAndRenderer(title,'],
  ['UpdatepProgressBar(progress_percent, SPLASH_STATUS);','#ifdef _EDITOR\n\t\t\tUpdatepProgressBar(progress_percent);\n#else\n\t\t\t$&\n#endif'],null,
  ['Gamma Ray Editor','Clair Obscure SDK'],null,
  ['SDL_SetRenderDrawColor(renderer, 58, 134, 255, 255);','SDL_SetRenderDrawColor(renderer, 200, 200, 200, 255);'],
  ['SDL_RenderTexture(renderer, LD_atlas, &src, &dst);','#ifndef _EDITOR\n\t\t\t\t$&\n#endif']
]);
core('ELog.cpp',[['UILogForm::SetActive();','// Errors stay in the log until the user opens it.'],null,
  ['CLog ELog;','$&\n// A remote request must not stop on a modal box. Log it and answer Cancel.\nstatic bool quietDialogs=false;\nECORE_API void IXQuietDialogs(bool quiet) { quietDialogs=quiet; }'],
  ['res=MessageDlg(buf, mt, btn);','res=quietDialogs ? mrCancel : MessageDlg(buf, mt, btn);'],
  ['if (mtConfirmation==mt)	res = MessageDlg','if (quietDialogs) res=mrCancel;\n    else if (mtConfirmation==mt)	res = MessageDlg']]);
source('src/Layers/xrRenderDX9/dx9Texture.cpp',[
  ['IReader* S = nullptr;\n\n\tif (FS.exist(fn, "$level$", fname, ".dds"))',
   'IReader* S = nullptr;\n\tconst char* editorTextures = _game_textures_;\n#ifdef _EDITOR\n\tif (FS.path_exist("$gre_editor_textures$")) {\n\t\teditorTextures = "$gre_editor_textures$";\n\t\tif (!strncmp(fname, "ed\\\\", 3) && FS.exist(fn, editorTextures, fname, ".dds")) goto _DDS;\n\t}\n#endif\n\tif (FS.exist(fn, "$level$", fname, ".dds"))'],
  [/_game_textures_, "ed\\\\ed_/g,'editorTextures, "ed\\\\ed_'],
  ['if (!FS.exist(fn, _game_textures_, fname, ".dds") && strstr(fname, "_bump"))',
   '#ifdef _EDITOR\n\tif (FS.exist(fn, editorTextures, fname, ".dds")) goto _DDS;\n#endif\n\tif (strstr(fname, "_bump"))']
  ,null,
  ['if (FS.exist(fn, editorTextures, fname, ".dds")) goto _DDS;',
   'if (FS.path_exist("$gre_source_textures$") && FS.exist(fn, "$gre_source_textures$", fname, ".dds")) goto _DDS;\n\t$&']
  ,null,
  ['if (FS.path_exist("$gre_source_textures$") &&',
   'if (FS.path_exist("$gre_level_textures$") && FS.exist(fn, "$gre_level_textures$", fname, ".dds")) goto _DDS;\n\t$&']
  ,null,
  // The ground of a location has its picture in the folder of the level: "l01_escape\\terrain\\terrain_escape"
  ['if (FS.path_exist("$gre_level_textures$") &&',
   'if (FS.exist(fn, "$game_levels$", fname, ".dds")) goto _DDS;\n\t$&']
  ,null,
  // Pictures in formats of newer cards
  ['#include <RedImage/RedImage.hpp>','$&\n#include "../../../../../sdk/ix/GammaPicture.h"'],
  ['\t\t\t\t\t&T_sysmem\n\t\t\t\t);\n\t\t\t}\n\n\t\t\tFS.r_close(S);',
   '\t\t\t\t\t&T_sysmem\n\t\t\t\t);\n#ifdef _EDITOR\n\t\t\t\tif (!T_sysmem && (T_sysmem = GammaSDK::unpackPicture(RDevice, S->pointer(), S->length()))) TextureApplyResult = S_OK;\n#endif\n\t\t\t}\n\n\t\t\tFS.r_close(S);']
]);
core('UI_MainCommand.cpp',[
  [/(CommandQuit\(CCommandVar p1, CCommandVar p2\)\s*\{[\s\S]*?)UI->Quit\s*\(\);/,'$1SDL_Event close{};\n\tclose.type = SDL_EVENT_WINDOW_CLOSE_REQUESTED;\n\tclose.window.windowID = SDL_GetWindowID(g_AppInfo.Window);\n\tSDL_PushEvent(&close);']
]);
hook('CMakeLists.txt',[
  ['add_executable(LevelEditor WIN32 ${ELE_SRC_FILES})','$&\nset_target_properties(LevelEditor PROPERTIES OUTPUT_NAME "GammaRayEditor")']
]);
hook('Editor/Entry/Spawn/SpawnPoint.cpp',[
  ['void CLE_Visual::OnChangeVisual()', String.raw`static IRenderVisual* greSpawnVisual(const char* name)
{
    if (_strnicmp(name,"meshes\\",7)) return ::Render->model_Create(name);
    const char* region=Scene->m_LevelOp.m_FNLevelPath.c_str();
    if (!region || !*region || strpbrk(region,"/\\:") || strstr(region,"..") ||
        strstr(name,"..") || strchr(name,':')) return nullptr;
    xr_string key=xr_string(region)+"\\"+name;
    if (!strext(key.c_str())) key+=".ogf";
    auto* input=FS.r_open("$game_levels$",key.c_str());
    if (!input) {
        Msg("! Can't find model file '%s'",key.c_str());
        return nullptr;
    }
    IRenderVisual* result=::Render->model_Create(key.c_str(),input);
    FS.r_close(input);
    return result;
}

$&`],
  [/visual = ::Render->model_Create\(source->visual_name.c_str\(\)\);/g,'visual = greSpawnVisual(source->visual_name.c_str());'],
  ['void CLE_Visual::OnDrawUI()', 'static IRenderVisual* greSpawnVisual(const char* name);\n\n$&']
  ,null,
  ['#include "stdafx.h"','$&\n#include "../../../../../../../../sdk/ix/GammaViewport.h"'],
  ['m_Data->on_render','if (GammaSDK::spawnHelpers() || bSelected) $&'],
  ['if (m_AttachedObject)\n\t\t\tm_AttachedObject->Render','if (m_AttachedObject && (GammaSDK::spawnHelpers() || Selected()))\n\t\t\tm_AttachedObject->Render'],
  ['// render spawn point\n\tif (1==priority){','// render spawn point\n\tif ((GammaSDK::spawnHelpers() || Selected()) && 1==priority){'],
  null,
  ['	ESceneSpawnTool::ClassSpawnMapIt cls_it = st->m_Classes.find(m_SpawnData.m_ClassID);	VERIFY(cls_it!=st->m_Classes.end());\n	for (ESceneSpawnTool::SSVecIt ss_it=cls_it->second.begin(); ss_it!=cls_it->second.end(); ++ss_it)\n		if (nm.equal(ss_it->hint))','	ESceneSpawnTool::ClassSpawnMapIt cls_it = st->m_Classes.find(m_SpawnData.m_ClassID);\n	if (cls_it==st->m_Classes.end()) return nm; // the author did not put it into the list\n	for (ESceneSpawnTool::SSVecIt ss_it=cls_it->second.begin(); ss_it!=cls_it->second.end(); ++ss_it)\n		if (nm.equal(ss_it->hint))'],
  ['	ESceneSpawnTool::ClassSpawnMapIt cls_it = st->m_Classes.find(m_SpawnData.m_ClassID);	VERIFY(cls_it!=st->m_Classes.end());\n	for (ESceneSpawnTool::SSVecIt ss_it=cls_it->second.begin(); ss_it!=cls_it->second.end(); ++ss_it)\n		if (nm.equal(ss_it->name))','	ESceneSpawnTool::ClassSpawnMapIt cls_it = st->m_Classes.find(m_SpawnData.m_ClassID);\n	if (cls_it==st->m_Classes.end()) return nm; // the author did not put it into the list\n	for (ESceneSpawnTool::SSVecIt ss_it=cls_it->second.begin(); ss_it!=cls_it->second.end(); ++ss_it)\n		if (nm.equal(ss_it->name))'],
]);
hook('Editor/Scene/SceneRender.cpp',[
  ['#include "stdafx.h"','$&\n#include "../../../../../../../sdk/ix/GammaViewport.h"'],
  ['if (t_it->second){','if (t_it->second && GammaSDK::drawLayer(t_it->first)){'],
  null,
  // Marks of the panels, such as the lights of a timeline.
  ['GammaViewport.h"','$&\n#include "../../../../../../../sdk/ix/GammaPublication.h"'],
  [/(\/\/ priority #1\s+\/\/ normal\s+mapRenderObjects\.traverseLR\s*\(object_Normal_1\);)/,'$1\n    if (GammaSDK::drawInScene) { EDevice->SetShader(EDevice->m_WireShader); RCache.set_xform_world(Fidentity); GammaSDK::drawInScene(); }'],
  null,
  // The ground of the big world.
  [/mapRenderObjects\.traverseLR\s*\(object_Normal_0\);/,'$&\n    if (GammaSDK::drawWorld) GammaSDK::drawWorld(0,false);'],
  [/mapRenderObjects\.traverseRL\s*\(object_StrictB2F_1\);/,'$&\n    if (GammaSDK::drawWorld) { GammaSDK::drawWorld(1,false); GammaSDK::drawWorld(0,true); GammaSDK::drawWorld(1,true); }'],
]);
hook('Editor/UI_LevelTools.h',[
  ['void RunXrLC();','bool GammaCompile(const char* mode,const char* region);\n\tDWORD GammaStatus=0;\n\t$&']
]);
hook('Editor/UI_LevelTools.cpp',[
  ['void CLevelTool::RunXrLC()', '#include "../../../../../../sdk/ix/GammaCompile.h"\n$&'],
  ['CloseHandle(m_CompilerProcess.hProcess);',
   'if (GammaStatus==STILL_ACTIVE) { GammaStatus=ExitCode; Msg("GRE compile: exit=%u",unsigned(ExitCode)); }\n\t\t\t\t$&'],
  ['Msg("! Cannot return exit code in compiler process', 'if (GammaStatus==STILL_ACTIVE) GammaStatus=ERROR_PROCESS_ABORTED;\n\t\t\t$&'],
  ['TerminateProcess(m_CompilerProcess.hProcess, 1);','if (GammaStatus!=STILL_ACTIVE) $&']
]);
hook('Editor/UI_LevelMain.cpp', [
  [/Scene->SaveLTX\(temp_fn\.c_str\(\), false, \(p2 == 66\)\);\s*UI->ResetStatus\(\);/, '$&\n\t\t\t\tif (Scene->IsUnsaved()) return false;']
  ,null,
  ['#include "stdafx.h"', '$&\n#include "../../../../../../sdk/ix/GammaHistory.h"'],
  [/(CCommandVar Command(Undo|Redo)\(CCommandVar p1, CCommandVar p2\)\s*\{)/g,
    (_,signature,action)=>signature+'\n    if (GammaSDK::history.command) return GammaSDK::history.command('+(action==='Redo')+');'],
  null,
  ['GammaHistory.h"','$&\n#include "../../../../../../sdk/ix/GammaPublication.h"'],
  // The ground of the big world is under the mouse as well.
  [/bool b =\s+PickObjectGeometry\( est, hitpoint, start, direction, bSnap,\s+hitnormal \);/,'$&\n\t  Fvector gp,gn;\n\t  if (est==esEditScene && GammaSDK::pickWorld && GammaSDK::pickWorld(start,direction,gp,gn) && (!b || start.distance_to(gp)<start.distance_to(hitpoint))) { hitpoint=gp; if (hitnormal) *hitnormal=gn; return true; }'],
  null,
  // A path stays as Windows gave it
  [/\n\t\t\tif \(IsUTF8\(temp_fn\.c_str\(\)\)\)\s*\{\s*temp_fn = Platform::UTF8_to_CP1251\(temp_fn\);\s*\}\n/,'']
]);
hook('Editor/Scene/SceneUndo.cpp', [
  ['#include "stdafx.h"', '$&\n#include "../../../../../../../sdk/ix/GammaHistory.h"'],
  [/void EScene::UndoClear\(\)\s*\{/, '$&\n    GammaSDK::history.forget(nullptr);'],
  [/m_UndoStack\.pop_front\(\); \}/,'$&\n    GammaSDK::history.savedScene(m_UndoStack.size());'],
  null,
  ['GammaSDK::history.forget(nullptr);','GammaSDK::history.resetScene();'],
  ['m_RedoStack.push_back( m_UndoStack.back() );',
   'const char* target=m_UndoStack[m_UndoStack.size()-2].m_FileName;\n        if (!FS.TryLoad(target)) return false;\n        Unload(true);\n        if (!Load(target,true)) { Unload(true); Load(m_UndoStack.back().m_FileName,true); return false; }\n        $&'],
  [/\s*if\( !m_UndoStack\.empty\(\) \)\{\s*Unload\(true\);\s*Load\( m_UndoStack\.back\(\)\.m_FileName, true \);\s*\}/,''],
  [/Unload\(true\);\s*Load\(m_RedoStack.back\(\).m_FileName, true\);/,
   'if (!FS.TryLoad(m_RedoStack.back().m_FileName)) return false;\n        Unload(true);\n        if (!Load(m_RedoStack.back().m_FileName,true)) {\n            Unload(true);\n            if (!m_UndoStack.empty()) Load(m_UndoStack.back().m_FileName,true);\n            return false;\n        }'] ,
  null,
  // The view stays where it is, only the things of the scene go back.
  ['bool EScene::Undo()\n{','struct GammaKeepView\n{\n\tFvector angles = UI->CurrentView().m_Camera.GetHPB(), place = UI->CurrentView().m_Camera.GetPosition();\n\t~GammaKeepView() { UI->CurrentView().m_Camera.Set(angles, place); }\n};\n\n$&\n\tGammaKeepView view;'],
  ['bool EScene::Redo()\n{','$&\n\tGammaKeepView view;'],
]);
source('src/3rd-party/imgui/plugins/TextEditor.h',[
  ['bool CanUndo() const;', '$&\n    int UndoPosition() const { return mUndoIndex; }'],
]);
hook('UI/ObjectList/UIObjectList.h', [
  ['class CCustomObject;', 'namespace GammaSDK { class Hierarchy; }\n$&'],
  ['ObjClassID m_cur_cls;', 'GammaSDK::Hierarchy* hierarchy;\n\tbool allTools=true;\n\tObjClassID m_cur_cls=OBJCLASS_DUMMY;'],
  ['static void Refresh();','$&\n\tstatic bool CheckHierarchy();'],
  ['UIObjectListItem* m_LastSelected;', 'UIObjectListItem* m_LastSelected=nullptr;'],
  null,
  ['static bool CheckHierarchy();','$&\n\tstatic void Search();\n\tbool focusSearch=false;'],
]);
hook('UI/ObjectList/UIObjectList.cpp', [
  ['#include "stdafx.h"', '$&\n#include "../../../../../../../sdk/ix/GammaHierarchy.h"'],
  ['m_Mode = M_Visible;', 'hierarchy=new GammaSDK::Hierarchy();\n\t$&'],
  ['UIObjectList::~UIObjectList()\n{','$&\n\tdelete hierarchy;'],
  ['Form = new UIObjectList();', '$&\n\t\tRefresh();\n\t\treturn;'],
  ['Form->m_Root = UIObjectListItem("");', 'for (auto* child:Form->m_Root.Items) xr_delete(child);\n\tForm->m_Root.Items.clear();'],
  ['if (ot && ((', 'if (ot && (Form->allTools || ('],
  [/UIObjectListItem\* Item = static_cast<UIObjectListItem\*>\(Form->m_Root\.AppendItem.+\);/, 'auto* Item=new UIObjectListItem(Obj->GetName());\n\t\t\t\t\tItem->Owner=&Form->m_Root;\n\t\t\t\t\tForm->m_Root.Items.push_back(Item);'],
  ['Form->m_LastSelected = nullptr;', '$&\n\tForm->hierarchy->rebuild(Form->m_Root);'],
  ['if (LTools->CurrentClassID() != m_cur_cls)', 'if (!allTools && LTools->CurrentClassID() != m_cur_cls)'],
  ['DrawObjects();','if (ImGui::Checkbox("All tools",&allTools)) Refresh();\n\tDrawObjects();'],
  ['ImGui::TableSetupColumn("Label", ImGuiTableColumnFlags_WidthStretch);','ImGui::TableSetupColumn("Hierarchy", ImGuiTableColumnFlags_WidthStretch);'],
  ['m_Root.DrawRoot();','hierarchy->draw(m_Root,m_LastSelected,m_Filter,int(m_Mode));'],
  null,
  ['void UIObjectList::DrawObjects()',String.raw`bool UIObjectList::CheckHierarchy()
{
    ObjectList members;
    for (auto* object:Scene->ListObj(OBJCLASS_SCENEOBJECT)) {
        if (object->Visible() && !object->GetOwner() && object->CanAttach()) members.push_back(object);
        if (members.size()==2) break;
    }
    GammaSDK::Hierarchy check;
    if (!check.verifyMembership(members)) return false;
    Show();
    Form->allTools=true;
    Refresh();
    xr_strcpy(Form->m_Filter,"zaton_tree_");
    Msg("GRE hierarchy: %u objects, group and filtered ancestry verified",unsigned(Form->hierarchy->size()));
    return Form->hierarchy->size()>=Scene->ObjCount(OBJCLASS_SCENEOBJECT);
}

$&`],
  null,
  ['if (!ImGui::Begin("Object List", &bOpen))','if (hierarchy->focusNext) { ImGui::SetNextWindowFocus(); hierarchy->focusNext=false; }\n\t$&'],
  ['Form = new UIObjectList();','$&\n\t\tForm->hierarchy->focusNext=true;'],
  ['Form->allTools=true;', '$&\n    Form->hierarchy->focusNext=true;'],
  null,
  ['void UIObjectList::Close()',`void UIObjectList::Search()
{
    Show();
    Form->bOpen=true;
    Form->allTools=true;
    Form->m_Mode=M_All;
    Form->focusSearch=true;
    Form->hierarchy->focusNext=true;
    Refresh();
}

$&`],
  ['if (ImGui::InputTextWithHint("##value",','if (focusSearch) { ImGui::SetKeyboardFocusHere(); focusSearch=false; }\n\t$&'],
  ['if (!check.verifyMembership(members)) return false;','if (!Form || !Form->allTools || Form->m_Mode!=M_All || !check.verifyMembership(members)) return false;']
]);
hook('UI/ObjectList/UIObjectListItem.h', [
  [/\s*float Draw\(\);\s*void DrawRoot\(\);/, '']
]);
hook('UI/ObjectList/UIObjectListItem.cpp', [
  [/float UIObjectListItem::Draw\(\)[\s\S]+?(?=void UIObjectListItem::ClearSelcted)/, '']
]);
hook('Editor/Tools/Group/ESceneGroupTools.cpp', [
  [/string_path\s+temp_file_name_sector,temp_file_name_portal;[\s\S]*?Scene->SaveToolLTX\s*\(OBJCLASS_PORTAL, temp_file_name_portal\);/,String.raw`auto* sectors=Scene->GetOTool(OBJCLASS_SECTOR);
        auto* portals=Scene->GetOTool(OBJCLASS_PORTAL);
        CInifile sectorState("",false,false,false), portalState("",false,false,false);
        sectors->SaveLTX(sectorState,0);
        portals->SaveLTX(portalState,0);`],
  [/if\(bModif\)\s*Scene->UndoSave\s*\(\);\s*Scene->LoadToolLTX\s*\(OBJCLASS_SECTOR, temp_file_name_sector\);\s*Scene->LoadToolLTX\s*\(OBJCLASS_PORTAL, temp_file_name_portal\);/,String.raw`if (bModif) {
            portals->Clear(true);
            sectors->Clear(true);
            const bool sectorsReady=sectors->LoadLTX(sectorState);
            const bool portalsReady=portals->LoadLTX(portalState);
            if (!sectorsReady || !portalsReady) Msg("! GRE group references could not be refreshed");
            Scene->UndoSave();
        }`]
  ,null,
  [/IWriter\* W\s*= FS.w_open\(fn.c_str\(\)\);[\s\S]*?else\s*ELog.DlgMsg\s*\(mtError, "Cant write file [^\n]+/, 'if (obj->GammaSaveTemplate(fn.c_str())) Scene->UndoSave();\n            else Msg("! GRE group save failed: %s",fn.c_str());'],
  null,
  ['#include "stdafx.h"', '$&\n#include "../../../../../../../../sdk/ix/GammaGroupResource.h"'],
  [/void ESceneGroupTool::ReloadRefsSelectedObject\(\)\s*\{\s*ObjectList lst\s*= m_Objects;/,
   'unsigned GammaSDK::Prefab::reload(const ObjectList& targets) {\n    ObjectList lst=targets;'],
  [/(ObjectList lst=targets;)\s*int sel_cnt\s*=\s*0;/,'$1'],
  ['if ((*it)->Selected())\n            {\n\t\t\t    sel_cnt++;','if (*it)\n            {'],
  [/bModif\s*= true;\s*\}else\s*\{\s*ELog.Msg\s*\(mtError,"Can.t reload group:[^\n]+/,
   'bModif=true;\n                    ++updated;\n                } else {\n                    Msg("! GRE group reload failed: %s",obj->GetName());'],
  ['ObjectList lst=targets;', '$&\n    unsigned updated=0;'],
  ['if (!sectorsReady || !portalsReady) Msg("! GRE group references could not be refreshed");',
   '$&\n            Scene->GetOTool(OBJCLASS_GROUP)->SetChanged(true);\n            UIObjectList::Refresh();\n            Tools->UpdateProperties(true);'],
  [/if \(0==sel_cnt\)\s*ELog.Msg\s*\(mtError,"Nothing selected."\);(?=\s*\}\s*void ESceneGroupTool::SaveSelectedObject)/,`return updated;
}

void ESceneGroupTool::ReloadRefsSelectedObject() {
    ObjectList targets;
    for (auto* object:m_Objects) if (object->Selected()) targets.push_back(object);
    if (!targets.empty()) GammaSDK::Prefab::reload(targets);`]
  ,null,
  // Reload outer instances first. Reacquire descendants by ID after a
  // parent replaces its member list. Never reuse their old pointers.
  ['ObjectList lst=targets;',`std::vector<std::pair<unsigned,xrGUID>> lst;
    for (auto* target:targets) {
        unsigned level=0;
        for (auto* owner=target->GetOwner();owner;owner=owner->GetOwner()) ++level;
        lst.emplace_back(level,target->GammaId);
    }
    std::stable_sort(lst.begin(),lst.end(),[](auto& a,auto& b){return a.first<b.first;});`],
  [/for \(ObjectIt it=lst.begin\(\); it!=lst.end\(\); \+\+it\)\s*\{\s*if \(\*it\)\s*\{\s*CGroupObject\* obj\s*= smart_cast<CGroupObject\*>\(\*it\);/,`for (const auto& entry:lst) {
            CGroupObject* obj=nullptr;
            for (auto* current:Scene->ListObj(OBJCLASS_GROUP))
                if (current->GammaId==entry.second) { obj=static_cast<CGroupObject*>(current); break; }
            if (obj) {`],
]);
core('EditObjectEditor.cpp',[
  [/(xr_string CEditableObject::GetLODTextureName\(\)\s*\{)/,
   '$1\n    if (!IsDynamic() && m_objectFlags.is(eoUsingLOD) && m_LODs.size() > 8 &&\n        !strncmp(m_LODs.c_str(),"lod\\\\lod_",8) && !m_LODs.c_str()[8+strspn(m_LODs.c_str()+8,"abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-")]) return m_LODs.c_str();'],
  null,
  // The game never draws surfaces whose compiler shader has no rendering, such
  // as invisible walls. Show them with the other helpers.
  ['const float tex_w','namespace GammaSDK { ECORE_API bool allHelpers=false; }\n$&'],
  [/if \(\(priority == pr\) && \(strictB2F == strict\)\)(?=\s*\{\s*\/\/ FX)/,'const auto* compiler = EDevice->ShaderXRLC.Get((*s_it)->_ShaderXRLCName());\n\t\t\t\tif ((priority == pr) && (strictB2F == strict) &&\n\t\t\t\t\t(GammaSDK::allHelpers || !compiler || compiler->flags.bRendering))'],
]);
hook('Editor/Entry/Sector/sector.cpp', [
  ['if( version!=0x0011 ){', 'if (version!=0x0011 && version!=SECTOR_VERSION) {'],
  ['CCustomObject::LoadStream(F);','if (!CCustomObject::LoadStream(F)) return false;'],
]);
// A Lua hash table can iterate in a different order after native undo.
// Preserve the same binary representation for unchanged firing positions.
source('gamedata/scripts/se_smart_cover.script', [
  [/\tlocal n = 0\n\tfor k,v in pairs \(self.loopholes\) do[\s\S]*?packet:w_bool\(v\)\n\tend/,
   '\tlocal ids = {}\n\tfor k in pairs(self.loopholes) do ids[#ids+1] = k end\n\ttable.sort(ids)\n\tpacket:w_u8(#ids)\n\tfor _,k in ipairs(ids) do\n\t\tpacket:w_stringZ(k)\n\t\tpacket:w_bool(self.loopholes[k])\n\tend'],
]);
// A gameplay graph has its own ImNodes context, including pan and selection.
// Route link creation before legacy macro contact handling.
source('src/Editors/xrEUI/ImNodeEditor/imnodes.h',[
  [/^    (?=(?:ImNodesContext\* GetCurrentContext|void\s+SetCurrentContext|void SetNodeGridSpacePos|ImVec2 GetNodeGridSpacePos|int NumSelectedLinks|void GetSelectedLinks|void ClearLinkSelection|void ClearNodeSelection|ImVec2\s+EditorContextGetPanning)\()/gm,'    XREUI_API '],
  // The sheet of a blueprint uses the rest too.
  null,
  [/^    (?=(?:ImNodesIO& GetIO|ImNodesStyle& GetStyle|void\s+EditorContextResetPanning|void\s+EditorContextMoveToNode|void PushStyleVar|void PopStyleVar|void PushAttributeFlag|void PopAttributeFlag|bool IsEditorHovered|void SelectNode|bool IsLinkDestroyed)\()/gm,'    XREUI_API '],
]);
source('src/Editors/xrEProps/NodeBuilder/Builder.h',[
  ['virtual void DrawEnd();', '$&\nprotected:\n    void* GraphContext() const { return Context; }\n    virtual bool RouteLink(int, int) { return false; }'],
  null, ['void* GraphContext()', 'void DrawGraph(bool gameplay);\n    $&'],
]);
source('src/Editors/xrEProps/NodeBuilder/Builder.cpp',[
  ['if (CanCreateLink(start_attr, end_attr))','if (RouteLink(start_attr,end_attr)) return;\n        $&'],
  ['ImNodes::DestroyContext((ImNodesContext*)Context);','if (CurrentViewport==this) CurrentViewport=nullptr;\n    $&'],
  null,
  ['void CNodeViewport::Draw()', '$& { DrawGraph(false); }\nvoid CNodeViewport::DrawGraph(bool gameplay)'],
  ['ImGui::SetWindowFontScale(0.9f);','if (!gameplay) $&'],
  ['ImNodes::MiniMap();','if (!gameplay) $&\n    else if (Nodes.size()>8) ImNodes::MiniMap(0.16f,ImNodesMiniMapLocation_BottomRight);'],
]);
// Save spawns in the version that our engine reads. Only weapons differ.
source('src/xrServerEntities/xrServer_Objects.h',[
  [/#define SPAWN_VERSION\s+u16\(135\)/,'#define SPAWN_VERSION u16(128)'],
]);
source('src/xrServerEntities/xrServer_Objects_ALife_Items.cpp',[
  [/(void CSE_ALifeItemWeapon::STATE_Read[\s\S]*?)const u16 PackedAmmo = tNetPacket\.r_u16\(\);\n\s*a_elapsed\.MagazineElapsed = PackedAmmo & 0xff;\n\s*a_elapsed\.GrenadesElapsed = PackedAmmo >> 8;/,'$1tNetPacket.r_u16(a_elapsed.MagazineElapsed);\n\t\ta_elapsed.GrenadesElapsed = 0;'],
  [/(void CSE_ALifeItemWeapon::STATE_Read[\s\S]*?if \(m_wVersion > 122\)\n\t\{\n)\t\ttNetPacket\.r_u8\(\);/,'$1\t\t// Two bits of grenade type and six of count.\n\t\tconst u8 packed = tNetPacket.r_u8();\n\t\tif (m_wVersion <= 134) a_elapsed.GrenadesElapsed = packed;'],
  [/(void CSE_ALifeItemWeapon::STATE_Write[\s\S]*?)\ttNetPacket\.w_u16\(a_elapsed\.GrenadesElapsed\);\n([\s\S]*?)\ttNetPacket\.w_u8\(0\);\n[\s\S]*?a_chamber_elapsed\);\n/,'$1$2\ttNetPacket.w_u8(u8(a_elapsed.GrenadesElapsed));\n'],
  ['\tP.w_u8(m_bGrenadeMode ? 1 : 0);\n',''],
]);
// Play runs in our engine, so the editor needs no game menu of its own.
source('src/xrGame/GamePersistent.cpp',[
  [/\tm_pMainMenu\s*= new CMainMenu\(\);\n/,''],
  ['if(m_pMainMenu->IsActive())','if(m_pMainMenu && m_pMainMenu->IsActive())'],
  null,
  ['if (!m_pMainMenu->IsActive()) {','if (m_pMainMenu && !m_pMainMenu->IsActive()) {'],
  ['return MainMenu()->OnRenderPPUI_query();','return MainMenu() && MainMenu()->OnRenderPPUI_query();'],
  ['MainMenu()->OnRenderPPUI_main();','if (MainMenu()) $&'],
  ['MainMenu()->OnRenderPPUI_PP();','if (MainMenu()) $&'],
]);
source('src/xrUI/UICursor.cpp',[
  ['g_btnHint->OnRender();','if (g_btnHint) $&'],
  ['g_statHint->OnRender();','if (g_statHint) $&'],
]);
source('src/xrEngine/CameraManager.cpp',[
  ['g_pGamePersistent && g_pGamePersistent->m_pMainMenu->IsActive()','g_pGamePersistent && g_pGamePersistent->m_pMainMenu && g_pGamePersistent->m_pMainMenu->IsActive()'],
]);
// Some GAMMA weathers give only the sun height.
source('src/xrEngine/Environment_misc.cpp',[
  ['sun_longitude = config.r_float(identifier, "sun_longitude");','if (config.line_exist(identifier, "sun_longitude")) $&'],
]);
// GAMMA has helper sections with $spawn and without a class.
hook('Editor/Tools/Spawn/ESceneSpawnTools.cpp',[
  ['if (sect.line_exist\t("$spawn",&val))','if (sect.line_exist("$$spawn",&val) && sect.line_exist("class",&val))'],
]);
// Read an installed game in place. Packs and mod folders keep their own files,
// lookups see them below the project's gamedata. The newest mount wins.
source('src/xrCore/LocatorAPI.cpp',[
  ['void CLocatorAPI::Register(','static xr_string gammaLayer, gammaTarget;\n\n$&'],
  ['xr_string TempPath = name;\n\txr_strlwr(TempPath);\n\n\tfile desc;',
   'xr_string TempPath = name;\n\txr_strlwr(TempPath);\n\n\tfile desc;\n\tif (!gammaLayer.empty() && 0 == strncmp(TempPath.c_str(), gammaLayer.c_str(), gammaLayer.size()))\n\t{\n\t\tdesc.wrap = xr_strdup(TempPath.c_str());\n\t\tTempPath = gammaTarget + (TempPath.c_str() + gammaLayer.size());\n\t}'],
  [/if \(strext\(N\) (&& \(0 == strncmp\(strext\(N\), "\.db", 3\) \|\| 0 == strncmp\(strext\(N\), "\.xdb", 4\)\)\)\n\t\t\t\t\{)/,'if (gammaLayer.empty() && strext(N) $1'],
  ['bNoRecurse = !(fl & FS_Path::flRecurse);\n','$&\t\t\tif (!strncmp(id, "$gre_pack_", 10))\n\t\t\t{\n\t\t\t\tProcessArchive(root);\n\t\t\t\txr_delete(P);\n\t\t\t\tcontinue;\n\t\t\t}\n\t\t\tif (!strncmp(id, "$gre_layer_", 11))\n\t\t\t{\n\t\t\t\tgammaLayer = P->m_Path;\n\t\t\t\tgammaTarget = pathes.find("$fs_root$")->second->m_Path;\n\t\t\t\tgammaTarget += "gamedata\\\\";\n\t\t\t\txr_strlwr(gammaTarget);\n\t\t\t\tconst bool found = Recurse(P->m_Path);\n\t\t\t\tgammaLayer.clear();\n\t\t\t\tR_ASSERT2(found, root);\n\t\t\t\txr_delete(P);\n\t\t\t\tcontinue;\n\t\t\t}\n'.replaceAll('$gre','$$$$gre').replaceAll('$fs','$$$$fs')],
  ['if (entry.vfs != 0xFFFFFFFF)','if (entry.vfs != 0xFFFFFFFF || entry.wrap)'],
  null,
  // The optional fourth column is the folder below gamedata.
  ['gammaLayer = P->m_Path;','gammaLayer = root;'],
  ['xr_strlwr(gammaTarget);\n\t\t\t\tconst bool found = Recurse(P->m_Path);','if (lp_add) gammaTarget += lp_add;\n\t\t\t\txr_strlwr(gammaTarget);\n\t\t\t\tconst bool found = Recurse(root);'],
  null,
  // A game of its own takes only pictures, models, sounds and shaders from GAMMA, the same in our engine
  ['static xr_string gammaLayer, gammaTarget;\n','$&static bool gammaLibrary = false;\nstatic bool GammaAsset(const char* name)\n{\n\tconst char* at = strstr(name, "gamedata\\\\");\n\tif (!at) return true;\n\tname = at + 9;\n\tif (!strncmp(name, "configs\\\\ui\\\\", 11) || !strncmp(name, "configs\\\\models\\\\", 15)) return true;\n\tconst char* rest = strchr(name, 92);\n\tif (!rest) return strstr(name, ".xr") != nullptr;\n\tfor (const char* kind : {"textures", "meshes", "sounds", "anims", "shaders", "particles", "materials", "ai"})\n\t\tif (size_t(rest - name) == strlen(kind) && !strncmp(name, kind, rest - name)) return true;\n\treturn false;\n}\n'],
  ['\tif (IsAddonPhase && !IsArchivePhase)\n','\tif (gammaLibrary && !GammaAsset(TempPath.c_str())) return;\n\n$&'],
  ['\t\t\tif (!strncmp(id, "$gre_pack_", 10))\n','\t\t\tif (!strncmp(id, "$$gre_library", 12))\n\t\t\t{\n\t\t\t\tgammaLibrary = fl & FS_Path::flRecurse;\n\t\t\t\txr_delete(P);\n\t\t\t\tcontinue;\n\t\t\t}\n$&'],
]);
// Covers of GAMMA may lack a direction or be unknown to the editor. Such a loophole is not drawn, the scene stays.
source('src/xrServerEntities/xrServer_Objects_Alife_Smartcovers.cpp',[
  ['\t\tm_draw_data.resize\t\t(m_draw_data.size()+1);','\t\tbool complete = true;\n\t\tfor (const char* key : {"id", "fov_position", "fov_direction", "enter_direction", "fov", "range"})\n\t\t\tif (luabind::object field = table[key]; luabind::get_type(field) == LUA_TNIL) complete = false;\n\t\tif (!complete)\n\t\t\tcontinue;\n$&'],
]);
// A model whose motions could not be read stands still and does not close the editor.
source('src/Layers/xrRender/SkeletonAnimated.cpp',[
  [/(MotionID CKinematicsAnimated::ID_Cycle_Safe[^}]*?&m_Motions\[k\]\.motions;)/,'$1\n\t\tif (!s_mots->cycle()) continue;'],
]);
// Weather of GAMMA is made for a picture with an exposure. Without one the lit scene of the editor is almost black.
for (const name of ['deffer_base','deffer_impl']) source(`gamedata/shaders/editor/${name}.ps.hlsl`,[
  ['    O.Color.xyz += Light.w * Gloss + Specular;\n\n    float fog','    O.Color.xyz += Light.w * Gloss + Specular;\n    O.Color.xyz = 1.0f - exp(-O.Color.xyz * 5.0f);\n\n    float fog'],
]);
for(const name of git('diff','HEAD','--name-only','-z').split('\0')){
  if(name && !hooks.has(name)) throw Error('Unexpected IX-Ray source changes: '+name);
}
for(const [name,{current,after,encoding}] of hooks){
  if(current!==after) writeFileSync(resolve(root,name),after.replaceAll('\n','\r\n'),encoding);
}
