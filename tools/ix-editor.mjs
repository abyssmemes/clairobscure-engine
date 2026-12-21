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
  const path = 'src/Editors/LevelEditor/'+file;
  const before = git('show','HEAD:'+path);
  let after = before;
  for (const [match,replace] of edits) {
    const patched = after.replace(match,replace);
    if (patched===after) throw Error('IX-Ray hook missing: '+match);
    after=patched;
  }
  const current = readFileSync(resolve(root,path),'latin1').replaceAll('\r\n','\n');
  if(current!==before && current!==after) throw Error('Local IX-Ray changes in '+path);
  hooks.set(path,{current,after});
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
]);
hook('Editor/Entry/Group/GroupObject.cpp', [
  ['#include "stdafx.h"','$&\n#include "../../../../../../../../sdk/ix/GammaIdentity.h"'],
  ['if(LoadStream(*R))','GammaSDK::Instantiate createPlacements;\n\t\t$&'],
]);
hook('Editor/Entry/StaticObject/SceneObjectIO.cpp', [
  [/CCustomObject::LoadLTX\s*\(ini, sect_name\);/,'if (!CCustomObject::LoadLTX(ini, sect_name)) return false;'],
  ['CCustomObject::LoadStream(F);','if (!CCustomObject::LoadStream(F)) return false;'],
]);
hook('LevelEditor.cpp', [
  ['ECORE_API extern bool bIsLevelEditor;', '#include "../../../../../sdk/ix/GammaIdentityCheck.h"\n$&'],
  ['bIsLevelEditor = true;', '$&\n\tif (!strcmp(pCmdLine, "-gamma-verify-ids")) {\n\t\tCore._initialize("GRE", nullptr, false);\n\t\tconst int status = GammaSDK::checkPlacements();\n\t\tCore._destroy();\n\t\treturn status;\n\t}'],
]);
hook('UI/UIMainMenuForm.cpp', [
  ['#include "IconsFontAwesome6.h"','$&\n'+include],
  [/if \(ImGui::BeginMenu\("Windows"\)\)\s*\{/, '$&\n\t\t\tGammaSDK::menu();'],
  ['ImGui::PopStyleVar(1);','$&\n\tGammaSDK::draw();'],
]);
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
for(const name of git('diff','HEAD','--name-only','-z').split('\0')){
  if(name && !hooks.has(name)) throw Error('Unexpected IX-Ray source changes: '+name);
}
for(const [name,{current,after}] of hooks){
  if(current!==after) writeFileSync(resolve(root,name),after.replaceAll('\n','\r\n'),'latin1');
}
