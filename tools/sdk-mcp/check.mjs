import {Client} from '@modelcontextprotocol/sdk/client/index.js';
import {StdioClientTransport} from '@modelcontextprotocol/sdk/client/stdio.js';
import {join} from 'node:path';
import {readFile,writeFile} from 'node:fs/promises';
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
  assert.equal(tools.length,42);
  const plan=await call('sdk_progress',{stage:0});
  assert.equal(plan.stages.length,11);
  assert.equal(plan.stages[0].items.length,plan.stages[0].total);
  const delivery=await call('sdk_progress',{stage:10});
  assert.equal(delivery.stages[10].items.length,plan.stages[10].total);
  assert.equal(plan.percent,Number((100*plan.done/plan.total).toFixed(1)));
  console.log(JSON.stringify({done:plan.done,total:plan.total,percent:plan.percent,stages:plan.stages.map(s=>[s.done,s.total])}));
  const file=join(import.meta.dirname,'../../design/sdk-roadmap.md');
  const source=await readFile(file,'utf8');
  const block=/<!-- sdk-progress -->[\s\S]*?<!-- \/sdk-progress -->/g;
  assert.equal(source.match(block)?.length,1,'Expected one roadmap summary');
  const active=plan.stages.find(s=>s.done<s.total);
  const summary=[
    '<!-- sdk-progress -->',
    '**Выполнено '+plan.done+' из '+plan.total+' пунктов ('+plan.percent.toFixed(1).replace('.',',')+'%).**',
    '',
    '| Этап | Принято | Состояние |',
    '| --- | ---: | --- |',
    ...plan.stages.map(s=>'| '+s.stage+'. '+s.name+' | '+s.done+' / '+s.total+' | '+
      (s.done===s.total?'Завершён':s===active?'В работе':s.done?'Частично':'Запланирован')+' |'),
    '<!-- /sdk-progress -->'
  ].join(source.includes('\r\n')?'\r\n':'\n');
  const updated=source.replace(block,()=>summary);
  if(updated!==source && process.argv.includes('--update'))await writeFile(file,updated,'utf8');
  else assert.ok(updated===source,'Stale SDK roadmap summary. Run node tools/sdk-mcp/check.mjs --update');
  assert.ok(tools.filter(t=>t.name.startsWith('sdk_')).every(t=>t.annotations.readOnlyHint && !t.annotations.destructiveHint));
  assert.match((await call('sdk_inventory')).repositories['.'],/^[a-f0-9]{40}$/);
  const weather=await call('sdk_weather',{filter:'Azimuth'});
  assert.ok(weather.fields.some(f=>f.name==='Azimuth' && f.presets.length===5));
  assert.ok((await call('sdk_find',{scope:'gamma',symbol:'GammaDatabase'})).hits.length);
  assert.match((await call('sdk_read',{scope:'gamma',file:'sdk/cook/GammaPaths.h',count:30})).lines.flat().join(' '),/namespace GammaCore/);
  for(const file of ['sdk/ix/../README.md','sdk/ix/.git/config','sdk/ix/C:/users/a.h','README.md','sdk/ix/file.h:stream'])
    await call('sdk_read',{scope:'gamma',file},true);
  await call('sdk_verify',{level:'../zaton',dataset:'built'},true);
  if(process.argv.includes('--local')){
    const formats=await call('sdk_formats');
    assert.equal(formats.versions.monolith.XRCL_PRODUCTION_VERSION,14);
    const hit=await call('sdk_find',{scope:'ix',symbol:'CLSID_EDITOR_LEVEL'});
    assert.ok(hit.hits.some(s=>s.includes('scene.cpp')));
    const {datasets,layers}=await call('sdk_level',{level:'zaton'});
    assert.ok(layers.includes('scene_object.part'));
    for(const dataset of ['source','built']){
      assert.equal(datasets[dataset]['level.ai'].version,formats.versions.monolith.XRAI_CURRENT_VERSION);
      const check=await call('sdk_verify',{level:'zaton',dataset});
      assert.match(check.report,/Verification of the level: passed/);
    }
    console.log(JSON.stringify({formats,datasets,layers:layers.length}));
  }
  console.log('SDK MCP checks passed');
}finally{await client.close();}
