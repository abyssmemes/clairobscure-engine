// Where the global map draws every location and which passages lead between them.
//   node tools/world-links.mjs <folder with game_maps_single.ltx and spawn, the unpacked all.spawn> [GAMMA folder]
// Writes links.json there. The unpacker comes from tools/editor-forge.ps1.
import {libraryRoot} from './library-root.mjs';
import {readFileSync as R,writeFileSync as W,readdirSync} from 'node:fs';
import {spawnSync} from 'node:child_process';
const D=process.argv[2]+'/',A=libraryRoot(process.argv[3])+'/Anomaly/db/levels';
for(const f of readdirSync(A)){const n=f.match(/^level_(.+)\.db0$/)?.[1];if(n)spawnSync('.build/xrf-tools/target/release/xrf-cli.exe',['archive','extract',A,'--file','levels\\'+n+'\\level.ltx','--dest',D+'lv/'+n+'.ltx','-s','-f']);}
const ini=t=>{const o={};let c;for(const l of t.split(/\r?\n/)){const s=l.replace(/;.*/,'').trim();let m;if(m=s.match(/^\[([^\]]+)\]/))c=o[m[1]]={};else if(c&&(m=s.match(/^([^=]+?)\s*=\s*(.*)$/)))c[m[1]]=m[2];}return o;};
const maps=ini(R(D+'game_maps_single.ltx','latin1')),L={};
const nums=s=>s.split(',').map(parseFloat);
for(const f of readdirSync(D+'lv')){const n=f.slice(0,-4),br=Object.values(ini(R(D+'lv/'+f,'latin1'))).map(v=>v.bound_rect).find(Boolean)??maps[n]?.bound_rect;
 if(!maps[n]?.global_rect||!br){console.log('no rect',n);continue;}const g=nums(maps[n].global_rect),b=nums(br);L[n]={g,b,mpp:[(b[2]-b[0])/(g[2]-g[0]),(b[3]-b[1])/(g[3]-g[1])].map(v=>+v.toFixed(2))};}
const lvl={};for(const v of Object.values(ini(R(D+'spawn/graphs_levels.ltx','latin1'))))lvl[v.id]=v.name;
const vert=ini(R(D+'spawn/graphs_vertices.ltx','latin1'));
const at=(n,x,z)=>{const {g,b}=L[n];return [g[0]+(x-b[0])/(b[2]-b[0])*(g[2]-g[0]),g[3]-(z-b[1])/(b[3]-b[1])*(g[3]-g[1])];};
const out=[];
for(const o of R(D+'spawn/alife_spawns.ltx','latin1').split(/\r?\n(?=\[\d+\])/)){if(!/section = level_changer/.test(o))continue;const v=k=>o.match(new RegExp('^'+k.replaceAll('.','\\.')+' = (.*)$','m'))?.[1];
 const from=lvl[vert[v('abstract.game_vertex_id')]?.level_id],to=v('level_changer.dest_level_name'),p=nums(v('position')),q=nums(v('level_changer.dest_position'));
 out.push({name:v('name'),from,to,p,q,on:v('level_changer.enabled'),a:L[from]&&at(from,p[0],p[2]),c:L[to]&&at(to,q[0],q[2])});}
W(D+'links.json',JSON.stringify({L,out}));
for(const [n,l] of Object.entries(L))console.log(n,'g',l.g.map(Math.round).join(','),'m',(l.b[2]-l.b[0]).toFixed(0)+'x'+(l.b[3]-l.b[1]).toFixed(0),'m/px',l.mpp.join('/'));
for(const o of out)console.log(o.from,'->',o.to,'|',o.a?.map(Math.round).join(','),'=>',o.c?.map(Math.round).join(','),o.a&&o.c?'gap '+Math.hypot(o.a[0]-o.c[0],o.a[1]-o.c[1]).toFixed(0):'',o.on,o.name);
