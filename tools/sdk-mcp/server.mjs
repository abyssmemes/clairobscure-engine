import {McpServer} from '@modelcontextprotocol/sdk/server/mcp.js';
import {StdioServerTransport} from '@modelcontextprotocol/sdk/server/stdio.js';
import {z} from 'zod';
import {execFile} from 'node:child_process';
import {promisify} from 'node:util';
import {join, relative, isAbsolute, sep} from 'node:path';
import {registerEditor} from './editor.mjs';
import {readdir, realpath, readFile, open, stat} from 'node:fs/promises';

const run = promisify(execFile);
const root = await realpath(join(import.meta.dirname, '../..'));
const ix = '.build/ix', axr = 'Advanced-X-Ray', lab = '.build/gre-sdk';
const scopes = {
  ix: [ix, 'src/Editors', 'src/xrEngine', 'src/xrGame', 'src/utils/xrLevelBuilder'],
  axr: [axr, 'SourcesAXR/xrEngine', 'SourcesAXR/xrGame', 'SourcesAXR/xrPhysics'],
  monolith: ['.', 'monolith/src'],
  gamma: ['.', 'engine', 'sdk/ix'],
  design: ['.', 'design']
};
const sources = z.enum(['ix','monolith','axr','gamma','design']);
const level = z.string().regex(/^[a-z][a-z0-9_]{0,63}$/);
const server = new McpServer({name:'gamma-ray-sdk', version:'0.1.0'});
function tool(name, description, inputSchema, operation) {
  server.registerTool(name, {description, inputSchema, annotations:{
    readOnlyHint:true, destructiveHint:false, openWorldHint:false
  }}, async args => {
    try {
      const data = await operation(args);
      return {content:[{type:'text', text:JSON.stringify(data)}]};
    } catch (err) {
      return {isError:true,content:[{type:'text',text:String(err.message).slice(0,1200)}]};
    }
  });
}
async function under(base, ...parts) {
  const path = await realpath(join(base,...parts));
  const rel = relative(base,path);
  if (isAbsolute(rel) || rel === '..' || rel.startsWith('..'+sep)) throw Error('Outside scope');
  return path;
}
async function git(dir, args) {
  return (await run('git',['--no-pager','-c','color.ui=false',...args],{
    cwd:await under(root,dir),windowsHide:true,timeout:15000,maxBuffer:4194304,
    env:{...process.env,GIT_OPTIONAL_LOCKS:'0',GIT_NO_LAZY_FETCH:'1'}
  })).stdout.trimEnd();
}
const decoder = new TextDecoder('utf8',{fatal:true});
async function readSource(scope, file) {
  const [dir,...paths] = scopes[scope];
  if (!/^[a-z0-9_.+/-]+$/i.test(file) || file.split('/').some(p=>!p||p.startsWith('.')) ||
      !/\.(h|hpp|c|cpp|inl|hlsl|inc|cs|md|cmake|txt)$/i.test(file)) throw Error('Invalid source path');
  const prefix = paths.find(p=>file.startsWith(p+'/'));
  if (!prefix) throw Error('Outside source scope');
  const base = await under(root,dir,prefix);
  const path = await under(base,file.slice(prefix.length+1));
  const info = await stat(path);
  if (!info.isFile() || info.size>4*1024*1024) throw Error('Expected source file up to 4 MiB');
  const bytes = await readFile(path);
  try {return decoder.decode(bytes);} catch {return new TextDecoder('windows-1251').decode(bytes);}
}
tool('sdk_inventory','Inspect installed editor tools and Git revisions. Presence does not imply runtime integration.',{},async()=>{
  const repositories = {}, artifacts = {};
  for (const dir of ['.',axr,ix,'.build/xrf-tools']) {
    try {
      if (dir!=='.') await under(root,dir,'.git');
      repositories[dir]=await git(dir,['rev-parse','HEAD']);
    } catch {repositories[dir]=null;}
  }
  for (const file of ['GammaRayEditor','ActorEditor','ShaderEditor','ParticleEditor','xrLevelBuilder']){
    try {artifacts[file]=(await stat(await under(root,'.build/ix-out/bin/RelWithDebInfo',file+'.exe'))).size;}
    catch {artifacts[file]=null;}
  }
  return {repositories, executableBytes:artifacts, searchScopes:scopes};
});
tool('sdk_find','Literal symbol lookup in tracked working sources. Paths are relative to the selected repository.',{
  scope:sources, symbol:z.string().min(3).max(100).regex(/^[^\x00-\x1f]+$/)
},async({scope,symbol})=>{
  const [dir,...paths]=scopes[scope];
  let output;
  try {output=await git(dir,['grep','-n','-I','-F','-m','3','-e',symbol,'--',...paths]);}
  catch(e){if(e.code===1 && !e.stderr)output='';else throw e;}
  const hits=output?output.split(/\r?\n/):[];
  return {scope,trackedOnly:true,perFile:3,truncated:hits.length>50,hits:hits.slice(0,50).map(l=>l.slice(0,320))};
});
tool('sdk_read','Read numbered lines of local source under a listed SDK scope. Use forward slashes.',{
  scope:sources, file:z.string().min(1).max(250), start:z.number().int().positive().default(1),
  count:z.number().int().min(1).max(100).default(30)
},async({scope,file,start,count})=>{
  const all=(await readSource(scope,file)).split(/\r?\n/);
  return {file,total:all.length,lines:all.slice(start-1,start-1+count).map((s,i)=>[start+i,s.slice(0,520)])};
});
tool('sdk_formats','Compare AXR and IX-Ray level and AI constants in the checked out headers.',{},async()=>{
  const versions={};
  for (const [scope,file] of [['axr','SourcesAXR/xrEngine/xrLevel.h'],['ix','src/xrEngine/xrLevel.h']]){
    const src=await readSource(scope,file);
    versions[scope]={};
    for(const key of ['XRCL_CURRENT_VERSION','XRCL_PRODUCTION_VERSION','XRAI_CURRENT_VERSION']){
      const match=src.match(new RegExp('^\\s*(?:const|constexpr)\\s+u32\\s+'+key+'\\s*=\\s*(\\d+)','m'));
      if(!match)throw Error('Unknown declaration '+file+' '+key);
      versions[scope][key]=Number(match[1]);
    }
  }
  return {versions,mismatches:Object.keys(versions.ix).filter(k=>versions.ix[k]!==versions.axr[k]),
    scope:'Header comparison only. Check actual level, graph, cross table, GUIDs and spawn separately.'};
});
tool('sdk_weather','Read the authoritative GammaWeather.inc parameter ranges and five presets. No editor launch.',{
  filter:z.string().max(64).default('')
},async({filter})=>{
  const src=await readSource('gamma','engine/GammaWeather.inc');
  const fields=src.split(/\r?\n/).filter(s=>s.startsWith('FIELD(')).map(s=>{
    const [name,...v]=s.slice(6,s.indexOf(')')).split(',').map(x=>x.trim());
    if(v.length!==7 || v.some(x=>!x || !Number.isFinite(Number(x))))throw Error('Unknown field '+name);
    return {name,min:+v[0],max:+v[1],presets:v.slice(2).map(Number)};
  });
  return {total:fields.length,fields:fields.filter(f=>f.name.toLowerCase().includes(filter.toLowerCase()))};
});
tool('sdk_level','Read existing level headers, sizes and authoring layers in the local SDK workspace. No rebuild.',{
  level
},async({level})=>{
  const base=await under(root,lab);
  const result={level,layers:[],datasets:{}};
  try{result.layers=(await readdir(await under(base,'rawdata/levels',level))).filter(f=>f.endsWith('.part')).sort();}
  catch(e){if(e.code!=='ENOENT')throw e;}
  for(const [key,dir] of [['source','source/gamedata'],['built','gamedata']]){
    const ds=result.datasets[key]={};
    for(const f of ['level','level.geom','level.cform','level.ai','level.spawn','level.game','level.details','build_details.dds']){
      let handle;
      try{
        handle=await open(await under(base,dir,'levels',level,f),'r');
        const {size}=await handle.stat();
        const entry=ds[f]={bytes:size};
        const buf=Buffer.alloc(16);
        const {bytesRead}=await handle.read(buf,0,16,0);
        if(f==='level' && bytesRead>=12 && buf.readUInt32LE(0)===1 && buf.readUInt32LE(4)===4){
          entry.version=buf.readUInt16LE(8);entry.quality=buf.readUInt16LE(10);
        }
        if((f==='level.ai'||f==='level.cform') && bytesRead>=12){
          entry.version=buf.readUInt32LE(0);
          if(f==='level.ai')entry.nodes=buf.readUInt32LE(4);
          else entry.triangles=buf.readUInt32LE(8);
        }
      }catch(e){if(e.code!=='ENOENT')throw e;}
      finally{await handle?.close();}
    }
  }
  if(!result.layers.length && !Object.values(result.datasets).some(d=>Object.keys(d).length))throw Error('Level not found');
  return result;
});
tool('sdk_verify','Run the existing X-Ray Forge level verifier on one local dataset. Does not compile, edit, or start the game.',{
  level, dataset:z.enum(['source','built'])
},async({level,dataset})=>{
  const exe=await under(root,'.build/xrf-tools/target/release/xrf-cli.exe');
  const dir=await under(await under(root,lab),dataset==='source'?'source/gamedata':'gamedata','levels',level);
  const {stdout,stderr}=await run(exe,['level','verify',dir],{cwd:root,windowsHide:true,timeout:45000,maxBuffer:1048576});
  return {level,dataset,report:stdout.slice(-4000),messages:stderr.slice(-1200)};
});
tool('sdk_progress','Read current roadmap completion by stage. Optionally include the tasks for one stage.',{
  stage:z.number().int().min(0).max(10).optional()
},async({stage})=>{
  const plan=await readSource('design','design/sdk-roadmap.md');
  const stages=[];
  for(const line of plan.split(/\r?\n/)){
    const header=line.match(/^## (\d+)\. (.+)$/);
    if(header){
      if(+header[1]!==stages.length) throw Error('Unexpected roadmap order');
      stages.push({stage:+header[1],name:header[2],done:0,total:0});
    }
    const item=line.match(/^- \[([ xX])\] (.+)$/);
    if(!item)continue;
    const current=stages.at(-1);
    if(!current)throw Error('Task outside stage');
    const done=item[1]!==' ';
    current.total++; if(done)current.done++;
    if(current.stage===stage)(current.items??=[]).push({done,task:item[2]});
  }
  if(stages.length!==11 || stages.some(s=>!s.total))throw Error('Incomplete roadmap');
  const done=stages.reduce((n,s)=>n+s.done,0), total=stages.reduce((n,s)=>n+s.total,0);
  return {done,total,percent:Number((100*done/total).toFixed(1)),stages};
});
registerEditor(server, root);
await server.connect(new StdioServerTransport());
