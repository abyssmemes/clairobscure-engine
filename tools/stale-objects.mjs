// MSBuild with /MP credits a shared header to one source of a batch, so an edit
// of that header leaves the other objects with the old class layout. Compare
// every object with its real include tree and mark the outdated sources.
import {existsSync,readFileSync,readdirSync,statSync,utimesSync} from 'node:fs';
import {basename,dirname,join,resolve} from 'node:path';
import {fileURLToPath} from 'node:url';

const root=resolve(fileURLToPath(new URL('..',import.meta.url)),'.build/axr/SourcesAXR');
const folders={xrRender_R4:'Layers/xrRenderPC_R4'};
const files=new Map(),names=new Map();
for(const entry of readdirSync(root,{recursive:true,withFileTypes:true})){
  if(!entry.isFile()||!/\.(cpp|cxx|cc|c|h|hpp|hxx|inl)$/i.test(entry.name))continue;
  const path=join(entry.parentPath,entry.name),key=path.toLowerCase(),name=entry.name.toLowerCase();
  files.set(key,path);
  if(/xrServerEntities(CS|SoC)/i.test(path))continue;
  if(!names.has(name))names.set(name,[]);
  names.get(name).push(key);
}
const parsed=new Map();
function read(key){
  let found=parsed.get(key);
  if(found)return found;
  const path=files.get(key),text=readFileSync(path,'latin1'),includes=[];
  for(const match of text.matchAll(/^[ \t]*#[ \t]*include[ \t]*["<]([^">]+)[">]/gm))includes.push(match[1].replaceAll('\\','/'));
  parsed.set(key,found={time:statSync(path).mtimeMs,includes});
  return found;
}
for(const project of process.argv.slice(2)){
  if(!existsSync(join(root,folders[project]??project)))throw Error('Unknown module '+project);
  const home=join(root,folders[project]??project),objects=join(root,'../OutputDirectory/Intermediate/Release',project);
  const vcx=join(home,project+'.vcxproj');
  if(!existsSync(objects)) continue;
  const search=[home,join(root,'xrServerEntities'),root,join(root,'xrEngine'),join(root,'Layers/xrRender')];
  const pch=join(objects,project+'.pch'),sources=[];
  for(const match of readFileSync(vcx,'utf8').matchAll(/<ClCompile Include="([^"]+)"(?:\s*\/>|[^>]*>([\s\S]*?)<\/ClCompile>)/g)){
    // Sources that share a name write to an object named in the project.
    const own=[...(match[2]??'').matchAll(/<ObjectFileName([^>]*)>([^<]+)</g)].find(x=>!x[1].includes('Condition')||x[1].includes("'Release|x64'"));
    const source=resolve(home,match[1].replaceAll('\\','/')),plain=basename(source).replace(/\.\w+$/,'.obj');
    const named=own&&basename(own[2].replace('$(IntDir)','').replaceAll('\\','/').replaceAll('%(Filename)',basename(source).replace(/\.\w+$/,'')));
    const object=join(objects,named&&/\.obj$/i.test(named)?named:plain);
    if(files.has(source.toLowerCase())&&existsSync(object))sources.push({source,built:statSync(object).mtimeMs});
  }
  const newer=({source,built})=>{
    const seen=new Set([source.toLowerCase()]),queue=[...seen];
    while(queue.length){
      const key=queue.pop(),file=read(key);
      if(file.time>built)return basename(files.get(key));
      for(const name of file.includes){
        const next=[dirname(files.get(key)),...search].map(d=>resolve(d,name).toLowerCase()).find(p=>files.has(p));
        // An unknown search folder: take every header of this name.
        for(const p of next?[next]:names.get(basename(name).toLowerCase())??[])if(!seen.has(p)){seen.add(p);queue.push(p);}
      }
    }
  };
  // The linker rejects objects made with an earlier precompiled header.
  const creator=sources.find(x=>/^stdafx\.cpp$/i.test(basename(x.source)));
  const header=creator&&newer(creator),pchTime=header?Infinity:existsSync(pch)?statSync(pch).mtimeMs:0;
  let marked=0,cause='';
  for(const item of sources){
    const why=newer(item)??(pchTime>item.built&&item!==creator?header??basename(pch):undefined);
    if(!why)continue;
    const now=new Date();
    utimesSync(item.source,now,now);
    marked++;cause=why;
  }
  if(marked)console.log(`${project}: ${marked} objects are outdated, for example ${cause}`);
}
