// Joins the grass of the two locations and grows it along the road between them.
//   node tools/world-grass.mjs <first folder> <second folder> <world project>
// Each folder holds level.details, build_details.dds and build_details_bump.dds of one location.
import fs from 'node:fs';
import {chunks,chunk,readObject,groundGrid,roadCentre} from './world-lib.mjs';

const [A,B,W]=process.argv.slice(2),a='l01_escape',b='l02_garbage',OFF=[74.9,17.5,1438.5],MOVE=[37,719],EMPTY=63;
const read=p=>{const d=fs.readFileSync(`${p}/level.details`),get=id=>chunks(d).find(c=>c.id===id),h=get(0).s,H=[...Array(6)].map((_,i)=>d.readInt32LE(h+i*4));return {H,models:chunks(d,get(1).s,get(1).e).map(c=>Buffer.from(d.subarray(c.s,c.e))),slots:d.subarray(get(2).s,get(2).e)};};
const one=read(A),two=read(B);
if(one.H[0]!==3||two.H[0]!==3||one.models.length+two.models.length>EMPTY)throw Error('Too many kinds of grass');
// The second atlas goes below the first one.
const shiftUv=(m,add)=>{let o=m.indexOf(0)+1;o=m.indexOf(0,o)+1;const n=m.readUInt32LE(o+12);for(let i=0;i<n;i++){const p=o+20+i*20+16;m.writeFloatLE(m.readFloatLE(p)/2+add,p);}return m;};
const models=[...one.models.map(m=>shiftUv(m,0)),...two.models.map(m=>shiftUv(m,.5))];
const x0=-one.H[2],z0=-one.H[3],x1=Math.max(x0+one.H[4],two.H[4]-two.H[2]+MOVE[0]),z1=two.H[5]-two.H[3]+MOVE[1],w=x1-x0,h=z1-z0;
const slots=Buffer.alloc(w*h*16);
const get=(s,p)=>{const v=s.readUInt32LE(p),q=s.readUInt32LE(p+4);return {base:v&4095,high:v>>>12&255,id:[v>>>20&63,v>>>26&63,q&63,q>>>6&63],rest:q>>>12,pal:[8,10,12,14].map(k=>s.readUInt16LE(p+k))};};
const put=(p,s)=>{slots.writeUInt32LE((s.base|s.high<<12|s.id[0]<<20|s.id[1]<<26)>>>0,p);slots.writeUInt32LE((s.id[2]|s.id[3]<<6|s.rest<<12)>>>0,p+4);s.pal.forEach((v,k)=>slots.writeUInt16LE(v,p+8+k*2));};
const none={base:0,high:0,id:[EMPTY,EMPTY,EMPTY,EMPTY],rest:0,pal:[0,0,0,0]};
for(let i=0;i<w*h;i++)put(i*16,none);
for(let z=0;z<one.H[5];z++)one.slots.copy(slots,z*w*16,z*one.H[4]*16,(z+1)*one.H[4]*16);
const up=s=>({...s,base:Math.min(4095,s.base+87),high:Math.min(255,s.high+1),id:s.id.map(i=>i===EMPTY?i:i+one.models.length)});
for(let z=0;z<two.H[5];z++)for(let x=0;x<two.H[4];x++){const Z=z-two.H[3]+MOVE[1]-z0,X=x-two.H[2]+MOVE[0]-x0;if(X>=0&&X<w&&Z>=0)put((Z*w+X)*16,up(get(two.slots,(z*two.H[4]+x)*16)));}

// New land: every cell takes the grass found at the same distance from the road,
// from the first location near its end and from the second one near its own.
const root=`${W}/rawdata/objects/levels`,G=groundGrid([[readObject(`${root}/${a}/${a}_sector_30.object`),[0,0,0]],[readObject(`${root}/${b}/${b}_sector_0.object`),OFF]],x0*2,z0*2,w*2,h*2,1),C=roadCentre(G,NaN);
let seed=7;const rnd=()=>(seed=seed*16807%2147483647)/2147483647;
const from=690,to=1050,smooth=t=>{t=Math.max(0,Math.min(1,t));return t*t*(3-2*t);};let grown=0;
for(let z=from/2;z<to/2;z++)for(let x=-60;x<120;x++){
    const X=x-x0,Z=z-z0,p=(Z*w+X)*16,road=C[Z*2]/2+x0;if(get(slots,p).id.some(i=>i!==EMPTY)||Math.abs(x-road)>45)continue;
    let lo=1e9,hi=-1e9,on=0;for(let j=0;j<=2;j++)for(let i=0;i<=2;i++){const q=(Z*2+j)*G.w+X*2+i;if(isNaN(G.y[q]))continue;lo=Math.min(lo,G.y[q]);hi=Math.max(hi,G.y[q]);on+=G.hard[q];}
    if(hi<lo||on>3||hi-lo>5)continue;
    const second=rnd()<smooth((z*2-740)/280);
    for(let tries=0;tries<12;tries++){const sz=second?Math.floor(lerp(1062,1150)/2):Math.floor(lerp(600,680)/2),sr=C[(sz-z0)*2]/2+x0,sx=Math.round(sr+(x-road)+(rnd()-.5)*6*(1+tries/3)),q=((sz-z0)*w+sx-x0)*16;if(sx<x0||sx>=x1)continue;const s=get(slots,q);if(s.id.every(i=>i===EMPTY))continue;
        const base=Math.max(0,Math.floor((lo-.2+200)/.2));put(p,{...s,base,high:Math.min(255,Math.ceil((hi-lo+.8)/.1))});grown++;break;}
}
function lerp(p,q){return p+(q-p)*rnd();}
const head=Buffer.alloc(24);[3,models.length,-x0,-z0,w,h].forEach((v,i)=>head.writeInt32LE(v,i*4));
fs.writeFileSync(`${W}/rawdata/levels/${a}/level.details`,Buffer.concat([chunk(1,...models.map((m,i)=>chunk(i,m))),chunk(2,slots),chunk(0,head)]));
console.log('kinds',models.length,'cells',w,'x',h,'grown',grown);

// Both atlases are square DXT5 of one size, so their blocks simply follow each other.
function stack(name,out){const p=[A,B].map(f=>fs.readFileSync(`${f}/${name}`)),size=p[0].readUInt32LE(16);if(p.some(t=>t.toString('latin1',84,88)!=='DXT5'||t.readUInt32LE(16)!==size||t.readUInt32LE(12)!==size))throw Error(`${name}: different textures`);
    const head=Buffer.from(p[0].subarray(0,128)),parts=[];let at=128,mips=0;for(let s=size;s>=4;s>>=1){const n=(s/4)**2*16;for(const t of p)parts.push(t.subarray(at,at+n));at+=n;mips++;}
    head.writeUInt32LE(size*2,12);head.writeUInt32LE(size*size*2,20);head.writeUInt32LE(mips,28);fs.writeFileSync(out,Buffer.concat([head,...parts]));}
stack('build_details.dds',`${W}/rawdata/levels/${a}/build_details.dds`);
fs.mkdirSync(`${W}/gamedata/textures/levels/${a}`,{recursive:true});stack('build_details_bump.dds',`${W}/gamedata/textures/levels/${a}/build_details_bump.dds`);
