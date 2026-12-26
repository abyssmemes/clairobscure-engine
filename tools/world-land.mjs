// The land between the locations made anew: slopes at the edges of the locations, strokes of the author over them, the
// ground, its grass and the ways on it. The editor runs it (window Land), the MCP server through the editor.
//   node tools/world-land.mjs <land.json of the project> join      rules changed: the whole land
//   node tools/world-land.mjs <land.json of the project> strokes   only what the hand has changed
//   node tools/world-land.mjs <land.json of the project> check     looks for holes and steps, changes nothing
// land.json: {"slope":0.5,"high":14,"trees":1.1,"strokes":[[kind,x,z,radius,value],..]}, kinds raise flat calm.
// Says "step 2/6 words" as it goes. The world has to stand still: no game may run from it.
import fs from 'node:fs';
import {createHash} from 'node:crypto';
import {spawnSync} from 'node:child_process';
import path from 'node:path';
import {CELL,X0,Z0,NX,NZ} from './world-cut.mjs';
const [RULES,WHAT]=process.argv.slice(2),root=path.join(import.meta.dirname,'..'),at=(...p)=>path.join(root,...p),W=at('.build/world'),L=`${W}/land`,GAME=at('.build/gre-one/gamedata'),LEVEL=path.join(GAME,'levels/l01_escape'),THM=at('.build/gre-world/gamedata/textures/terrain/terrain_join_01.thm');
const node=(memory,env,tool,...args)=>{const r=spawnSync(process.execPath,[`--max-old-space-size=${memory}`,at('tools',tool),...args],{cwd:root,encoding:'utf8',maxBuffer:1<<26,windowsHide:true,env:{...process.env,...env}}),said=((r.stdout??'')+(r.stderr??'')).trim();if(r.status!==0)throw Error(`${tool}: ${said.split('\n').filter(l=>/Error|failed/.test(l)).slice(0,2).join(' ')||said.slice(-200)}`);return said;};
const T=224,TX=NX/T,TZ=NZ/T,EDGE=34;
// A piece of the land is made again only when something in it or close by has changed.
const code=['world-tiles.mjs','world-grass-all.mjs','world-biome.mjs'].map(f=>fs.readFileSync(at('tools',f)));
const marks=()=>{const out={},big=[['height.bin',4],['known.bin',1],['cover.bin',1]].map(([n,s])=>[fs.readFileSync(`${L}/${n}`),s]),rims=fs.readFileSync(`${L}/rims.bin`),R=new Float32Array(rims.buffer,rims.byteOffset,rims.length/4),patch=fs.existsSync(`${L}/patches.json`)?JSON.parse(fs.readFileSync(`${L}/patches.json`,'utf8')):[],edge=new Map();
    for(let k=0;k<R.length;k+=6){const i=Math.floor(((R[k]+R[k+3])/2-X0)/CELL/T),j=Math.floor(((R[k+2]+R[k+5])/2-Z0)/CELL/T),t=`${i}_${j}`;if(!edge.has(t))edge.set(t,[]);edge.get(t).push(rims.subarray(k*4,k*4+24));}
    for(let j=0;j<TZ;j++)for(let i=0;i<TX;i++){const h=createHash('sha1');for(const c of code)h.update(c);for(const e of patch)if(e.at?.includes(`${i}_${j}`))h.update(`${e.n} ${e.i} ${e.tris}`);const a=Math.max(0,i*T-EDGE),b=Math.min(NX,(i+1)*T+EDGE);for(let z=Math.max(0,j*T-EDGE);z<Math.min(NZ,(j+1)*T+EDGE);z++)for(const [d,s] of big)h.update(d.subarray((z*NX+a)*s,(z*NX+b)*s));for(const e of edge.get(`${i}_${j}`)??[])h.update(e);out[`${i}_${j}`]=h.digest('hex');}
    return out;};
const changed=what=>{const memo=`${L}/made-${what}.json`,o=fs.existsSync(memo)?JSON.parse(fs.readFileSync(memo,'utf8')):{},n=marks();return [Object.keys(n).filter(k=>n[k]!==o[k]),()=>fs.writeFileSync(memo,JSON.stringify(n))];};
const tiles=()=>{const [list,keep]=changed('land');if(!list.length)return 'nothing has changed';const s=node(4000,{LAND_ONLY:list.join()},'world-tiles.mjs',`${W}/src`,`${W}/world.json`,L,`${W}/map/map.dds`,GAME,THM);keep();return s;};
const rims=['Slopes at the edges',()=>node(8000,{},'world-rims.mjs',`${W}/src`,`${W}/world.json`,LEVEL,L,RULES)],ways=['Ways on the new ground',()=>node(3000,{},'world-check-nav.mjs',`${LEVEL}/world.ai`,`${W}/cells`,L,'fix')],
    look=['Looking for holes and steps',()=>node(8000,{},'world-check-seams.mjs',`${W}/src`,LEVEL,`${GAME}/levels`,L,`${W}/seams.json`)],
    grass=['Grass',()=>{const [list,keep]=changed('grass');if(!list.length)return 'nothing has changed';const s=node(4000,{LAND_ONLY:list.join()},'world-grass-all.mjs',`${W}/src`,`${W}/world.json`,L,GAME);keep();return s;}];
const steps={
    join:[rims,['Trees in the air',()=>node(8000,{},'world-trees.mjs',`${W}/src`,`${W}/world.json`,LEVEL,L,RULES)],['The land',()=>{fs.rmSync(`${L}/patches.json`,{force:true});return tiles();}],
        ['Ground without a picture',()=>node(8000,{},'world-check-picture.mjs',`${W}/src`,LEVEL,`${GAME}/levels`,L,`${W}/picture.json`,`${L}/patches.json`)],['The land with its patches',tiles],['Shutters',()=>node(8000,{},'world-hom.mjs',`${W}/src`,`${W}/world.json`,LEVEL,`${GAME}/levels`,L)],grass,ways,look],
    strokes:[rims,['The land',tiles],grass,ways,look],check:[look]}[WHAT];
try{
    if(!steps)throw Error('join, strokes or check');
    for(const [i,[name,f]] of steps.entries()){console.log(`step ${i+1}/${steps.length} ${name}`);const t=Date.now(),said=f().split('\n').at(-1);console.log(`  ${Math.round((Date.now()-t)/1000)} s ${said.slice(0,160)}`);}
    console.log('done');
}catch(e){console.log('failed '+e.message);process.exitCode=1;}
