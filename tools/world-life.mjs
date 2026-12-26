// The places of the author in the world: ground to walk on, ways between them, the packed spawn. The editor runs it
// (window Places), the MCP server through the editor.
//   node tools/world-life.mjs <places.ltx> ground          after places were put or moved
//   node tools/world-life.mjs <places.ltx> find <count> <metres apart> <out.json>    new clearings, nothing else changes
// Says "step 2/6 words" as it goes. The world has to stand still: no game may run from it.
import fs from 'node:fs';
import {spawnSync} from 'node:child_process';
import path from 'node:path';
const [PLACES,WHAT,COUNT='10',APART='250',OUT]=process.argv.slice(2),root=path.join(import.meta.dirname,'..'),at=(...p)=>path.join(root,...p),W=at('.build/world'),GAME=at('.build/gre-one/gamedata'),LEVEL=path.join(GAME,'levels/l01_escape');
const run=(name,args,memory=0)=>{const r=spawnSync(name,args,{cwd:root,encoding:'latin1',maxBuffer:1<<26,windowsHide:true}),said=(r.stdout??'')+(r.stderr??'');for(const l of said.split(/\r?\n/))if(/^! place_/.test(l))console.log(l);if(r.status!==0)throw Error(`${path.basename(args[0]??name)}: ${said.trim().split('\n').slice(-3).join(' ').slice(-500)}`);return said.trim();};
const node=(memory,tool,...args)=>run(process.execPath,[`--max-old-space-size=${memory}`,at('tools',tool),...args]);
const steps=[];
try{
    if(WHAT==='find')steps.push(['Looking for clearings',()=>node(6000,'world-wild.mjs',`${W}/world.json`,`${W}/land`,`${GAME}/levels`,OUT,PLACES,COUNT,APART)]);
    else if(WHAT==='ground'){
        const old=`${W}/spawn-original`;if(!fs.existsSync(old))throw Error('The unpacked spawn of the pack is not in .build/world/spawn-original');
        steps.push(['Ground of the places',()=>node(6000,'world-wild.mjs',`${W}/world.json`,`${W}/land`,`${GAME}/levels`,`${W}/wild.json`,PLACES)],
            ['Navigation of the land',()=>node(9000,'world-ai.mjs',`${W}/src`,`${W}/world.json`,`${LEVEL}/world.ai`,`${W}/cells`,`${W}/land`)],
            ['Navigation under the ground',()=>node(3000,'world-below.mjs',`${W}/src`,`${W}/world.json`,LEVEL,`${W}/cells`,old)],
            ['Ways without gaps',()=>node(3000,'world-check-nav.mjs',`${LEVEL}/world.ai`,`${W}/cells`,`${W}/land`,'fix')],
            ['Things of the world',()=>node(7000,'world-spawn-all.mjs',old,`${W}/world.json`,`${LEVEL}/world.ai`,`${W}/cells`,`${W}/spawn`,`${W}/objects.json`)],
            ['Ways to the places',()=>node(6000,'world-place-graph.mjs',PLACES,`${W}/world.json`,`${LEVEL}/world.ai`,`${W}/spawn`)],
            ['Packing',()=>{const x=at('.build/xrf-tools/target/release/xrf-cli.exe');run(x,['spawn','pack',`${W}/spawn`,'--dest',`${GAME}/spawns/all.spawn`,'-f']);run(x,['spawn','verify',`${GAME}/spawns/all.spawn`]);fs.copyFileSync(`${W}/spawn/vertices.bin`,`${LEVEL}/vertices.bin`);return '';}]);
    }else throw Error('ground or find');
    for(const [i,[name,f]] of steps.entries()){console.log(`step ${i+1}/${steps.length} ${name}`);const t=Date.now(),said=f().split('\n').at(-1);console.log(`  ${Math.round((Date.now()-t)/1000)} s ${said.slice(0,160)}`);}
    console.log('done');
}catch(e){console.log('failed '+e.message);process.exitCode=1;}
