// Trees of the locations that lost the ground under them when the locations were joined: they hang in the air and are hidden.
// Run after world-rims.mjs, the land must have its last heights.
//   node tools/world-trees.mjs <unpacked locations> <world.json> <level folder with .cut> <work folder> [land.json]
// Changes the .cut lists. What was hidden is kept in trees.json and comes back first when the script runs again.
import fs from 'node:fs';
import {CELL,X0,Z0,NX,NZ} from './world-cut.mjs';
const [SRC,WORLD,CUT,TMP,RULES]=process.argv.slice(2),W=JSON.parse(fs.readFileSync(WORLD,'utf8')).locations,mats=JSON.parse(fs.readFileSync(`${TMP}/materials.json`,'utf8'));
const raw=fs.readFileSync(`${TMP}/height.bin`),H=new Float32Array(raw.buffer,raw.byteOffset,raw.length/4),memo=`${TMP}/trees.json`,was=fs.existsSync(memo)?JSON.parse(fs.readFileSync(memo,'utf8')):{},now={};
const chunks=(d,s=0,e=d.length)=>{const r=[];while(s+8<=e){const id=d.readUInt32LE(s)&0x7fffffff,k=d.readUInt32LE(s+4);r.push({id,s:s+8,e:s+8+k});s+=8+k;}return r;};
const land=(x,z)=>{const u=(x-X0)/CELL,v=(z-Z0)/CELL,i=Math.floor(u),j=Math.floor(v);if(i<0||j<0||i>=NX-1||j>=NZ-1)return -1e9;const q=j*NX+i,a=u-i,b=v-j;return (H[q]*(1-a)+H[q+1]*a)*(1-b)+(H[q+NX]*(1-a)+H[q+NX+1]*a)*b;};
const STEP=[4,8,12,16,4,4,4,8,4,4,8,4,4],GAP=(RULES&&fs.existsSync(RULES)?JSON.parse(fs.readFileSync(RULES,'utf8')).trees:0)||1.1;let sum=0;
for(const n of Object.keys(W)){const file=`${CUT}/${n}.cut`;if(n.startsWith('land_')||!fs.existsSync(file))continue;
    const o=W[n].offset,dir=`${SRC}/${n}/gamedata/levels/${n}`,cut=fs.readFileSync(file),faces=8+((cut.readUInt32LE(0)+7)>>3),hid=i=>cut[8+(i>>3)]>>(i&7)&1,put=(b,i,v)=>{const p=b+(i>>3);cut[p]=v?cut[p]|1<<(i&7):cut[p]&~(1<<(i&7));};
    if(was[n]){for(const i of was[n].v)put(8,i,0);for(const i of was[n].f)put(faces,i,0);}
    const d=fs.readFileSync(`${dir}/level`),t=chunks(d).find(c=>c.id===3),g=fs.readFileSync(`${dir}/level.geom`),vis=chunks(d,t.s,t.e).map(v=>{const c=chunks(d,v.s,v.e);return {c,type:d[c.find(e=>e.id===1).s+1]};}),vb=[],ib=[],trees=[],grid=new Map(),part=new Set();
    for(const c of chunks(g)){let q=c.s;if(c.id===9){for(let k=g.readUInt32LE(q),i=(q+=4,0);i<k;i++){let e=q,s=0;while(g.readUInt16LE(e)!==255){s=Math.max(s,g.readUInt16LE(e+2)+STEP[g[e+4]]);e+=8;}e+=8;const v=g.readUInt32LE(e);vb.push({p:e+4,s});q=e+4+v*s;}}
        if(c.id===10){for(let k=g.readUInt32LE(q),i=(q+=4,0);i<k;i++){ib.push(q+4);q+=4+g.readUInt32LE(q)*2;}}}
    const add=(ids,one)=>{let x=0,y=1e9,z=0;for(const i of one){const m=vis[i].c.find(e=>e.id===12);if(!m)return;const p=[48,52,56].map(e=>d.readFloatLE(m.s+e));if(p[1]<y)[x,y,z]=p;}
        const T={ids,x:x+o[0],y:y+o[1],z:z+o[2],best:1e9};trees.push(T);const k=`${Math.floor(T.x/2)},${Math.floor(T.z/2)}`;if(!grid.has(k))grid.set(k,[]);grid.get(k).push(T);};
    vis.forEach((v,i)=>{if(v.type!==6)return;const l=v.c.find(e=>e.id===10);if(!l)return;const kids=[...Array(d.readUInt32LE(l.s))].map((_,j)=>d.readUInt32LE(l.s+4+j*4));for(const k of kids)part.add(k);if(!hid(i))add([i,...kids],kids);});
    vis.forEach((v,i)=>{if((v.type===7||v.type===11)&&!part.has(i)&&!hid(i))add([i],[i]);});
    // the nearest surface to the foot of every tree
    vis.forEach((v,i)=>{if(hid(i)||[1,6,7,11].includes(v.type))return;const m=v.c.find(e=>e.id===21);if(!m)return;const [V,vs,,I,is,ik]=[0,4,8,12,16,20].map(k=>d.readUInt32LE(m.s+k)),b=vb[V],P=ib[I]+is*2,at=k=>{const p=b.p+(vs+g.readUInt16LE(P+k*2))*b.s;return [g.readFloatLE(p)+o[0],g.readFloatLE(p+4)+o[1],g.readFloatLE(p+8)+o[2]];};
        for(let k=0;k+2<ik;k+=3){const A=at(k),B=at(k+1),C=at(k+2),D=(B[2]-C[2])*(A[0]-C[0])+(C[0]-B[0])*(A[2]-C[2]);if(Math.abs(D)<1e-5)continue;
            for(let j=Math.floor(Math.min(A[2],B[2],C[2])/2);j<=Math.floor(Math.max(A[2],B[2],C[2])/2);j++)for(let e=Math.floor(Math.min(A[0],B[0],C[0])/2);e<=Math.floor(Math.max(A[0],B[0],C[0])/2);e++)for(const T of grid.get(`${e},${j}`)??[]){const u=((B[2]-C[2])*(T.x-C[0])+(C[0]-B[0])*(T.z-C[2]))/D,w=((C[2]-A[2])*(T.x-C[0])+(A[0]-C[0])*(T.z-C[2]))/D;if(u<-.02||w<-.02||u+w>1.02)continue;T.best=Math.min(T.best,Math.abs(u*A[1]+w*B[1]+(1-u-w)*C[1]-T.y));}}});
    const bad=trees.filter(T=>T.best>GAP&&T.y-land(T.x,T.z)>GAP),mine={v:[],f:[]};
    if(bad.length){const near=new Map();for(const T of bad)for(let b=-1;b<=1;b++)for(let a=-1;a<=1;a++){const k=`${Math.floor(T.x)+a},${Math.floor(T.z)+b}`;if(!near.has(k))near.set(k,[]);near.get(k).push(T);}
        for(const T of bad)for(const i of T.ids)if(!hid(i)){put(8,i,1);mine.v.push(i);}
        const c=fs.readFileSync(`${dir}/level.cform`),nv=c.readUInt32LE(4),nt=c.readUInt32LE(8),to=36+nv*12;
        for(let i=0;i<nt;i++){if(cut[faces+(i>>3)]>>(i&7)&1)continue;const q=to+i*16;if(!/tree|wood|bush/.test(mats[c.readUInt32LE(q+12)&0x3fff]??''))continue;const p=36+c.readUInt32LE(q)*12,x=c.readFloatLE(p)+o[0],y=c.readFloatLE(p+4)+o[1],z=c.readFloatLE(p+8)+o[2];if((near.get(`${Math.floor(x)},${Math.floor(z)}`)??[]).some(T=>Math.hypot(T.x-x,T.z-z)<1.3&&y>T.y-1)){put(faces,i,1);mine.f.push(i);}}
        now[n]=mine;}
    fs.writeFileSync(file,cut);sum+=bad.length;console.log(n.padEnd(20),'trees',trees.length,'in the air',bad.length,'triangles',mine.f.length);
}
fs.writeFileSync(memo,JSON.stringify(now));console.log('trees taken away',sum);
