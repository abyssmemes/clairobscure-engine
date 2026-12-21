import {Client} from '@modelcontextprotocol/sdk/client/index.js';
import {StdioClientTransport} from '@modelcontextprotocol/sdk/client/stdio.js';
import {join} from 'node:path';
import assert from 'node:assert/strict';
const client=new Client({name:'gamma-sdk-check',version:'0.1.0'});
async function call(name,args={},reject=false){
  const reply=await client.callTool({name,arguments:args});
  assert.equal(Boolean(reply.isError),reject,name+' '+reply.content[0].text.slice(0,300));
  if(!reject)return JSON.parse(reply.content[0].text);
}
try{
  await client.connect(new StdioClientTransport({command:process.execPath,args:[join(import.meta.dirname,'server.mjs')]}));
  const {tools}=await client.listTools();
  assert.equal(tools.length,8);
  const plan=await call('sdk_progress',{stage:0});
  assert.equal(plan.stages.length,9);
  assert.equal(plan.stages[0].items.length,plan.stages[0].total);
  assert.equal(plan.total,98);
  assert.equal(plan.percent,Number((100*plan.done/plan.total).toFixed(1)));
  console.log(JSON.stringify({done:plan.done,total:plan.total,percent:plan.percent,stages:plan.stages.map(s=>[s.done,s.total])}));
  assert.ok(tools.every(t=>t.annotations.readOnlyHint && !t.annotations.destructiveHint));
  assert.match((await call('sdk_inventory')).repositories['.'],/^[a-f0-9]{40}$/);
  const weather=await call('sdk_weather',{filter:'Azimuth'});
  assert.ok(weather.fields.some(f=>f.name==='Azimuth' && f.presets.length===5));
  assert.ok((await call('sdk_find',{scope:'gamma',symbol:'GammaPlayRun'})).hits.length);
  assert.match((await call('sdk_read',{scope:'gamma',file:'engine/GammaPlay.h',count:10})).lines.flat().join(' '),/namespace GammaPlay/);
  for(const file of ['engine/../README.md','engine/.git/config','engine/C:/users/a.h','README.md','engine/file.h:stream'])
    await call('sdk_read',{scope:'gamma',file},true);
  await call('sdk_verify',{level:'../zaton',dataset:'built'},true);
  if(process.argv.includes('--local')){
    const formats=await call('sdk_formats');
    assert.equal(formats.versions.axr.XRCL_PRODUCTION_VERSION,14);
    const hit=await call('sdk_find',{scope:'ix',symbol:'CLSID_EDITOR_LEVEL'});
    assert.ok(hit.hits.some(s=>s.includes('scene.cpp')));
    const {datasets,layers}=await call('sdk_level',{level:'zaton'});
    assert.ok(layers.includes('scene_object.part'));
    for(const dataset of ['source','built']){
      assert.equal(datasets[dataset]['level.ai'].version,formats.versions.axr.XRAI_CURRENT_VERSION);
      const check=await call('sdk_verify',{level:'zaton',dataset});
      assert.match(check.report,/Verification of the level: passed/);
    }
    console.log(JSON.stringify({formats,datasets,layers:layers.length}));
  }
  console.log('SDK MCP checks passed');
}finally{await client.close();}
