import {createHash} from 'node:crypto';
import {execFileSync} from 'node:child_process';
import {existsSync,readFileSync} from 'node:fs';
import {join} from 'node:path';

// Native dependencies only. The profile's own Lua files are read through VFS.
export function stageGammaLua(base,put,patch) {
  const revision='4770d97207b576c0614969947143df8e5ad42f0e';
  const url='https://raw.githubusercontent.com/themrdemonized/xray-monolith/'+revision+
    '/src/3rd%20party/lua-extensions/script_additional_libs.cpp';
  const digest='e0bbfdcdaaa0edad7774a67a17d62fe6cad6182a27fbcec80fa27ebb87823f11';
  const cache='xrScripts/lmodule/script_additional_libs.cpp';
  const source=join(base,'SourcesAXR',cache);
  const valid=b=>createHash('sha256').update(b).digest('hex')===digest;
  let bytes=existsSync(source)?readFileSync(source):null;
  if(!bytes || !valid(bytes)){
    bytes=Buffer.from(execFileSync('pwsh',['-NoProfile','-Command',
      "[Convert]::ToBase64String((Invoke-WebRequest -TimeoutSec 45 '"+url+"').RawContentStream.ToArray())"
    ],{encoding:'utf8',windowsHide:true}),'base64');
    if(!valid(bytes))throw Error('Unexpected Monolith Lua extension source');
    put('../'+cache,bytes);
  }

  // LuaJIT already implements bit and math. Retain Monolith's generator for
  // table.random and validate its table before selecting an index.
  const src=bytes.toString('utf8').replaceAll('\r\n','\n');
  const part=(start,end)=>{
    const i=src.indexOf(start),j=src.indexOf(end,i);
    if(i<0||j<=i)throw Error('Monolith Lua extension anchors changed');
    return src.slice(i,j);
  };
  const helpers=part('int str_trim(', '/******************** STRING END')+
    part('std::mt19937 intgen;', 'int math_randomseed(').replace('std::uniform_real<float> float_random_01;','')+
    part('inline DWORD C_get_size(', '/******************** TABLE END');
  put('../xrScripts/GammaMonolithLibs.inl',Buffer.from(helpers
    .replaceAll('isspace(*front)','isspace((unsigned char)*front)')
    .replaceAll('const char *end;','')
    .replaceAll('end = &front[size - 1];','')
    .replaceAll('isspace(*end); size--, end--','isspace((unsigned char)front[size - 1]); size--')
    .replaceAll('lua_pushlstring(L, front, (size_t) (end - front) + 1);','lua_pushlstring(L, front, size);')
    .replaceAll('lua_settop(L, 2);','lua_settop(L, 1); lua_pushnil(L);')
    .replace('int i = C_get_size(L);','luaL_checktype(L, 1, LUA_TTABLE);\n    int i = C_get_size(L);\n    if (!i) return 0;')));
  put('../xrScripts/GammaLuaModules.inl',readFileSync('engine/GammaLuaModules.inl'));
  patch('../xrScripts/library_set.cpp',[
    [/#include "stdafx.h"/,s=>s+'\n#include "GammaLuaModules.inl"']
  ]);
  patch('../xrScripts/luajit/lib_init.c',[
    [/#include "lj_arch.h"/,s=>s+'\n#include "../lmodule/marshal.c"\n#include "../lmodule/lfs.c"']
  ]);
}
