// Drive a real editor through MCP on a private copy of the local Cordon
// project. The user's own editor and project are not touched.
import {Client} from '@modelcontextprotocol/sdk/client/index.js';
import {StdioClientTransport} from '@modelcontextprotocol/sdk/client/stdio.js';
import {spawnSync} from 'node:child_process';
import {join, resolve} from 'node:path';
import {cpSync, rmSync, writeFileSync, readFileSync, statSync} from 'node:fs';
import {randomBytes} from 'node:crypto';
import assert from 'node:assert/strict';

const root=resolve(import.meta.dirname,'../..');
const run=join(root,'.build/gre-check-sdk','run-'+randomBytes(6).toString('hex')), project=join(run,'project');
const shots=process.argv[2];
const copied=spawnSync('robocopy',[join(root,'.build/gre-gamma'),project,'/E','/MT:16','/NFL','/NDL','/NJH','/NJS','/XD','logs','temp','screenshots','play'],{windowsHide:true});
assert.ok(copied.status<8,'Cannot copy the project');
const env={...process.env,GRE_BRIDGE:'GammaRayCheck'};
const client=new Client({name:'gamma-editor-check',version:'0.1.0'});
let pid;
async function call(name,args={},reject=false){
  const at=Date.now();
  const reply=await client.callTool({name,arguments:args},undefined,{timeout:300000});
  const body=reply.content[0];
  assert.equal(Boolean(reply.isError),reject,name+' '+(body.text??'').slice(0,900));
  console.log(name,Date.now()-at+'ms',(body.text??'image').slice(0,230));
  return body.type==='image'?Buffer.from(body.data,'base64'):reject?body.text:JSON.parse(body.text);
}
const near=(a,b)=>a.every((v,i)=>Math.abs(v-b[i])<.01);
try{
  await client.connect(new StdioClientTransport({command:process.execPath,args:[join(import.meta.dirname,'server.mjs')],env}));
  await call('editor_status',{},true);
  const begin=await call('editor_start',{project});
  pid=begin.pid;
  assert.equal(resolve(begin.project).toLowerCase(),project.toLowerCase());
  assert.equal(begin.level,'l01_escape');
  assert.equal(begin.unsaved,false);
  const found=await call('editor_find',{type:'scene_object',limit:5});
  assert.ok(found.total>1000 && found.objects.length===5);
  const sample=found.objects.find(o=>!o.group);
  const read=await call('editor_inspect',{id:sample.id});
  assert.ok(read.properties.length>3 && read.box);
  const library=await call('editor_library',{type:'scene_object',text:'tree'});
  assert.ok(library.total);
  const spawns=await call('editor_library',{type:'spawn',text:'wpn_ak74'});
  assert.ok(spawns.names.includes('wpn_ak74'));
  const position=[sample.position[0]+3,sample.position[1],sample.position[2]];
  // One undo step for the whole request.
  const added=await call('editor_edit',{revision:begin.revision,operations:[
    {op:'add',type:'scene_object',reference:sample.reference,name:'gre_mcp_model',position,rotation:[0,90,0],scale:[1.5,1.5,1.5]},
    {op:'add',type:'spawn',reference:'wpn_ak74',position,ground:false},
    {op:'transform',id:sample.id,position}]});
  const [model,spawn]=added.ids;
  let object=await call('editor_inspect',{id:model});
  assert.ok(near(object.position,position) && near(object.rotation,[0,90,0]) && near(object.scale,[1.5,1.5,1.5]));
  assert.ok(near((await call('editor_inspect',{id:sample.id})).position,position));
  const weapon=await call('editor_inspect',{id:spawn});
  console.log(weapon.properties.map(p=>p.key+'='+p.value).join(' | ').slice(0,1500));
  await call('editor_edit',{revision:begin.revision,operations:[{op:'delete',id:model}]},true);
  const flag=weapon.properties.find(p=>typeof p.value==='boolean' && !p.readOnly);
  await call('editor_edit',{operations:[{op:'set',id:spawn,property:flag.key,value:!flag.value}]});
  assert.equal((await call('editor_inspect',{id:spawn})).properties.find(p=>p.key===flag.key).value,!flag.value);
  await call('editor_undo');
  assert.equal((await call('editor_inspect',{id:spawn})).properties.find(p=>p.key===flag.key).value,flag.value);
  // A failed operation restores the ones before it.
  const failed=await call('editor_edit',{operations:[{op:'delete',id:model},{op:'add',type:'scene_object',reference:'no\\such',position}]},true);
  assert.match(failed,/Nothing was changed/);
  await call('editor_inspect',{id:model});
  await call('editor_select',{ids:[model],focus:true});
  assert.equal((await call('editor_find',{selected:true})).objects[0].id,model);
  const {direction}=await call('editor_camera',{position:[0,10,0],target:[30,0,-30]});
  assert.ok(direction[0]>.6 && direction[1]<-.2 && direction[2]<-.6,'Camera looks away from the target');
  await call('editor_select',{ids:[model],focus:true});
  const image=await call('editor_view');
  assert.ok(image.length>50000);
  if(shots)writeFileSync(join(shots,'editor-mcp.png'),image);
  await call('editor_undo');
  assert.ok(near((await call('editor_inspect',{id:sample.id})).position,sample.position));
  await call('editor_inspect',{id:model},true);
  await call('editor_undo',{redo:true});
  await call('editor_open',{level:'l01_escape'},true);
  const part=join(project,'rawdata/levels/l01_escape/scene_object.part'), before=statSync(part).mtimeMs;
  const saved=await call('editor_save');
  assert.equal(saved.unsaved,false);
  assert.ok(statSync(part).mtimeMs>before && readFileSync(part,'latin1').includes(model.toLowerCase()) || readFileSync(part,'latin1').includes(model));
  await call('editor_open',{file:'../../../../README.md'},true);
  await call('editor_open',{file:'rawdata/objects/'+sample.reference.replaceAll('\\','/')+'.object'});
  assert.ok((await call('editor_status')).documents[0].active);
  // Scene edits return to the level tab by themselves.
  await call('editor_edit',{operations:[{op:'rename',id:model,name:'gre_mcp_renamed'}]});
  await call('editor_undo');
  await call('editor_open',{level:'l01_escape'},true);
  await call('editor_save');
  await call('editor_open',{level:'l01_escape'});
  assert.ok(near((await call('editor_inspect',{id:model})).position,position),'Placement lost on reopening');
  console.log('Editor MCP checks passed');
}finally{
  if(pid)try{process.kill(pid);}catch{}
  await client.close();
  await new Promise(r=>setTimeout(r,1500));
  // Keep the logs of the last run.
  try{cpSync(join(project,'logs'),join(root,'.build/gre-check-sdk/last-logs'),{recursive:true});}catch{}
  rmSync(run,{recursive:true,force:true,maxRetries:5,retryDelay:1000});
}
