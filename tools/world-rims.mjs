// Open edges of the ground of the locations: there it ends in the air and the sky is seen under it.
// world-tiles.mjs hangs earth from them down into the land.
//   node tools/world-rims.mjs <unpacked locations> <world.json> <level folder with .cut> <work folder>
// Writes rims.bin: x0 y0 z0 x1 y1 z1 as floats, places of the world.
import fs from 'node:fs';
import {CELL,X0,Z0,NX,NZ} from './world-cut.mjs';
const [SRC,WORLD,CUT,TMP]=process.argv.slice(2),W=JSON.parse(fs.readFileSync(WORLD,'utf8')).locations;
const raw=fs.readFileSync(`${TMP}/height.bin`),H=new Float32Array(raw.buffer,raw.byteOffset,raw.length/4),known=fs.readFileSync(`${TMP}/known.bin`),cover=fs.readFileSync(`${TMP}/cover.bin`);
const chunks=(d,s=0,e=d.length)=>{const r=[];while(s+8<=e){const id=d.readUInt32LE(s)&0x7fffffff,k=d.readUInt32LE(s+4);r.push({id,s:s+8,e:s+8+k});s+=8+k;}return r;};
// Squares not further than three from the land.
const close=new Uint8Array(NX*NZ);for(let j=3;j<NZ-3;j++)for(let i=3;i<NX-3;i++){const q=j*NX+i;if(!known[q]&&(cover[q]&7)<4)for(let b=-3;b<=3;b++)for(let a=-3;a<=3;a++)close[q+b*NX+a]=1;}
const cell=(x,z)=>{const i=Math.floor((x-X0)/CELL),j=Math.floor((z-Z0)/CELL);return i<0||j<0||i>=NX-1||j>=NZ-1?-1:j*NX+i;};
const land=(x,z)=>{const q=cell(x,z);if(q<0)return NaN;const u=(x-X0)/CELL-q%NX,v=(z-Z0)/CELL-(q/NX|0);return (H[q]*(1-u)+H[q+1]*u)*(1-v)+(H[q+NX]*(1-u)+H[q+NX+1]*u)*v;};
const GROUND=/(^|,|\/)(terrain|levels)\\|\\(grnd|ground|terrain|asph|asf|road|trava|zeml|sand|gravel|dirt|earth)/i;
const STEP=[4,8,12,16,4,4,4,8,4,4,8,4,4],out=[],by=new Map();
for(const n of Object.keys(W)){if(n.startsWith('land_'))continue;
    const o=W[n].offset,dir=`${SRC}/${n}/gamedata/levels/${n}`;if(!fs.existsSync(`${CUT}/${n}.cut`))continue;const cut=fs.readFileSync(`${CUT}/${n}.cut`),hid=i=>cut[8+(i>>3)]>>(i&7)&1;
    const d=fs.readFileSync(`${dir}/level`),top=chunks(d),t=top.find(c=>c.id===3),g=fs.readFileSync(`${dir}/level.geom`),vb=[],ib=[],sh=[];
    {const s=top.find(c=>c.id===2);let p=s.s+4;for(let i=0,k=d.readUInt32LE(s.s);i<k;i++){const e=d.indexOf(0,p);sh.push(d.toString('latin1',p,e));p=e+1;}}
    for(const c of chunks(g)){let q=c.s;if(c.id===9){for(let k=g.readUInt32LE(q),i=(q+=4,0);i<k;i++){let e=q,s=0;while(g.readUInt16LE(e)!==255){s=Math.max(s,g.readUInt16LE(e+2)+STEP[g[e+4]]);e+=8;}e+=8;const v=g.readUInt32LE(e);vb.push({p:e+4,s});q=e+4+v*s;}}
        if(c.id===10){for(let k=g.readUInt32LE(q),i=(q+=4,0);i<k;i++){ib.push(q+4);q+=4+g.readUInt32LE(q)*2;}}}
    const edges=new Map();
    chunks(d,t.s,t.e).forEach((v,i)=>{if(hid(i))return;const c=chunks(d,v.s,v.e),h=c.find(e=>e.id===1).s,type=d[h+1],name=sh[d.readUInt16LE(h+2)]??'',m=c.find(e=>e.id===21);if(!m||[1,6,7,11].includes(type)||!GROUND.test(name))return;
        const [V,vs,,I,is,ik]=[0,4,8,12,16,20].map(k=>d.readUInt32LE(m.s+k)),b=vb[V],P=ib[I]+is*2,at=k=>{const p=b.p+(vs+g.readUInt16LE(P+k*2))*b.s;return [g.readFloatLE(p)+o[0],g.readFloatLE(p+4)+o[1],g.readFloatLE(p+8)+o[2]];};
        for(let k=0;k+2<ik;k+=3){const T=[at(k),at(k+1),at(k+2)],q=cell(T[0][0],T[0][2]);if(q<0||!close[q])continue;
            const a=[0,1,2].map(e=>T[1][e]-T[0][e]),f=[0,1,2].map(e=>T[2][e]-T[0][e]),nx=a[1]*f[2]-a[2]*f[1],ny=a[2]*f[0]-a[0]*f[2],nz=a[0]*f[1]-a[1]*f[0];if(Math.abs(ny)<.5*Math.hypot(nx,ny,nz))continue;
            const K=T.map(p=>p.map(e=>Math.round(e*50)).join());
            for(const [x,y] of [[0,1],[1,2],[2,0]]){if(K[x]===K[y])continue;const key=K[x]<K[y]?K[x]+'|'+K[y]:K[y]+'|'+K[x],was=edges.get(key);if(was)was.n++;else edges.set(key,{n:1,p:T[x],q:T[y],name});}}});
    let count=0;for(const e of edges.values()){if(e.n>1)continue;const x=(e.p[0]+e.q[0])/2,z=(e.p[2]+e.q[2])/2,h=(e.p[1]+e.q[1])/2-land(x,z);if(!(h>-.8&&h<4))continue;out.push(...e.p,...e.q);count++;const k=e.name.split('/')[1]?.split(',')[0]??e.name;by.set(k,(by.get(k)||0)+1);}
    console.log(n,'open edges',count);
}
fs.writeFileSync(`${TMP}/rims.bin`,Buffer.from(new Float32Array(out).buffer));
console.log('edges',out.length/6);for(const [k,v] of [...by].sort((a,b)=>b[1]-a[1]).slice(0,60))console.log(v,k);
