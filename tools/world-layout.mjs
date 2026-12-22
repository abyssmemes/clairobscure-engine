// Places every surface location of GAMMA in one world: the global map says where, the
// walkable ground says how much room each one needs. Writes world.json for the other tools.
//   node tools/world-layout.mjs <unpacked locations> <global map rectangles> <world.json>
import fs from 'node:fs';
const [SRC,MAP,OUT]=process.argv.slice(2),R=JSON.parse(fs.readFileSync(MAP,'utf8')).L;
export const SCALE=3.64,CELL=4,GAP=90;
// These were cut out of one place and keep their common coordinates.
const PAIRS={l06_rostok:'l05_bar',l12_stancia_2:'l12_stancia'};
const names=fs.readdirSync(SRC).filter(n=>R[n]),L={};
for(const n of names){
    const b=fs.readFileSync(`${SRC}/${n}/gamedata/levels/${n}/level.ai`),count=b.readUInt32LE(4),size=b.readFloatLE(8),sy=b.readFloatLE(12),lo=[16,20,24].map(o=>b.readFloatLE(o)),hi=[28,32,36].map(o=>b.readFloatLE(o));
    const row=Math.floor((hi[2]-lo[2])/size+1e-5+1.5),cells=new Map();
    // header 56 bytes, vertex 23: links 12, covers 4, plane 2, position 5
    for(let i=0,o=56;i<count;i++,o+=23){const xz=b.readUIntLE(o+18,3),x=lo[0]+Math.floor(xz/row)*size,z=lo[2]+xz%row*size,k=Math.floor(x/CELL)*100000+Math.floor(z/CELL),y=lo[1]+b.readUInt16LE(o+21)/65535*sy;const e=cells.get(k);if(e){e.n++;e.y+=y;}else cells.set(k,{n:1,y});}
    // Rare cells far away are leftovers of the editor.
    const c=[...cells].filter(([,e])=>e.n>4).map(([k,e])=>[Math.floor(k/100000+.5)*CELL,(k-Math.floor(k/100000+.5)*100000)*CELL,e.y/e.n]);
    const r=R[n],g=r.g,bb=r.b,mid=[(g[0]+g[2])/2,(g[1]+g[3])/2],own=[(bb[0]+bb[2])/2,(bb[1]+bb[3])/2];
    L[n]={count,cells:c,want:[(mid[0]-358)*SCALE-335-own[0],870-(mid[1]-2022)*SCALE-own[1]]};
}
for(const [a,b] of Object.entries(PAIRS)){const m=[0,1].map(k=>(L[a].want[k]+L[b].want[k])/2);L[a].want=m;L[b].want=m;}
// Bodies: a location or a pair, with its ground on a coarse grid.
const STEP=24,bodies=names.filter(n=>!PAIRS[n]).map(n=>{const parts=[n,...Object.keys(PAIRS).filter(k=>PAIRS[k]===n)],s=new Set();for(const p of parts)for(const [x,z] of L[p].cells)s.add(`${Math.round(x/STEP)},${Math.round(z/STEP)}`);const pts=[...s].map(k=>k.split(',').map(v=>v*STEP));return {n,parts,pts,at:[...L[n].want],want:L[n].want,mass:pts.length,fixed:n==='l01_escape'};});
const box=b=>b.pts.reduce((e,[x,z])=>[Math.min(e[0],x),Math.min(e[1],z),Math.max(e[2],x),Math.max(e[3],z)],[1e9,1e9,-1e9,-1e9]);for(const b of bodies)b.box=box(b);
const grid=new Map();
for(let turn=0;turn<900;turn++){
    let worst=0;grid.clear();const Q=GAP;
    bodies.forEach((b,i)=>{b.push=[0,0];b.hits=0;for(const [x,z] of b.pts){const X=x+b.at[0],Z=z+b.at[1],k=Math.floor(X/Q)*10000+Math.floor(Z/Q);let l=grid.get(k);if(!l)grid.set(k,l=[]);l.push([X,Z,i]);}});
    const deep=new Map();
    for(const [k,l] of grid)for(let dx=-1;dx<=1;dx++)for(let dz=-1;dz<=1;dz++){const m=grid.get(k+dx*10000+dz);if(!m)continue;for(const p of l)for(const q of m){if(p[2]>=q[2])continue;const d=Math.hypot(p[0]-q[0],p[1]-q[1]);if(d<GAP){const id=p[2]*100+q[2],e=deep.get(id)??[0,0];e[0]++;e[1]=Math.max(e[1],GAP-d);deep.set(id,e);}}}
    for(const [id,[count,depth]] of deep){const a=bodies[Math.floor(id/100)],b=bodies[id%100],mid=q=>[q.at[0]+(q.box[0]+q.box[2])/2,q.at[1]+(q.box[1]+q.box[3])/2],p=mid(a),q=mid(b);let d=[q[0]-p[0],q[1]-p[1]];const n=Math.hypot(...d)||1,push=Math.min(30,2+count*.02+depth*.05);worst=Math.max(worst,depth);d=d.map(v=>v/n*push);const wa=a.fixed?0:b.fixed?1:b.mass/(a.mass+b.mass),wb=1-wa;for(let k=0;k<2;k++){a.at[k]-=d[k]*wa;b.at[k]+=d[k]*wb;}}
    // Pull back to the map, weaker as time goes.
    const pull=turn<700?.012:0;for(const b of bodies)if(!b.fixed)for(let k=0;k<2;k++)b.at[k]+=(b.want[k]-b.at[k])*pull;
    if(turn>700&&worst===0){console.log('settled after',turn);break;}
    if(turn===899)console.log('still close',worst.toFixed(0));
}
// 14 m is both 20 cells of navigation and 7 squares of grass.
const snap=v=>+(Math.round(v/14)*14).toFixed(1),world={cell:CELL,locations:{}};
for(const b of bodies)for(const n of b.parts){const at=b.fixed?[0,0]:b.at.map(snap);world.locations[n]={offset:[at[0],0,at[1]],moved:Math.round(Math.hypot(b.at[0]-b.want[0],b.at[1]-b.want[1])),nodes:L[n].count};}
fs.writeFileSync(OUT,JSON.stringify(world,null,1));
fs.writeFileSync(OUT.replace(/\.json$/,'.ground.json'),JSON.stringify(Object.fromEntries(names.map(n=>[n,L[n].cells.map(c=>c.map(v=>+v.toFixed(1)))]))));
let lo=[1e9,1e9],hi=[-1e9,-1e9];for(const n of names)for(const [x,z] of L[n].cells){const o=world.locations[n].offset;lo=[Math.min(lo[0],x+o[0]),Math.min(lo[1],z+o[2])];hi=[Math.max(hi[0],x+o[0]),Math.max(hi[1],z+o[2])];}
for(const [n,v] of Object.entries(world.locations))console.log(n.padEnd(20),v.offset.join(', ').padEnd(24),'moved from the map',v.moved);
console.log('world',lo.map(Math.round),hi.map(Math.round),'size',Math.round(hi[0]-lo[0]),'x',Math.round(hi[1]-lo[1]),'m');
