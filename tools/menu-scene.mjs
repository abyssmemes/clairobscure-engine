// Takes the Ferris wheel of Pripyat with the square around it out of the unpacked location for the scene behind the menu.
//   node tools/menu-scene.mjs <folder with "level" and "level.geom"> <out file>
// Out: 'CLS1', parts, then for each: name of the texture (64), flags (1 cut out, 2 leaves, 4 bends in the wind), vertices, indices; vertices of 24 bytes; indices u32.
import fs from 'node:fs';
import path from 'node:path';
const [dir,out]=process.argv.slice(2),HUB=[112,23,206],REACH=170;
// The camera of the menu stands here and looks at the wheel: what it never sees is left out.
const EYE=[21,46],seen=(x,z)=>{x-=HUB[0]+EYE[0];z=HUB[2]+EYE[1]-z;const a=Math.atan2(x,z)*57.3;return Math.hypot(x,z)<14||(a>-64&&a<66);};
const chunks=(d,s=0,e=d.length)=>{const r=[];while(s+8<=e){const id=d.readUInt32LE(s)&0x7fffffff,k=d.readUInt32LE(s+4);r.push({id,s:s+8,e:s+8+k});s+=8+k;}return r;};
const d=fs.readFileSync(`${dir}/level`),top=chunks(d),get=i=>top.find(c=>c.id===i),vis=chunks(d,get(3).s,get(3).e);
const shaders=[];{let o=get(2).s+4;for(let k=d.readUInt32LE(get(2).s);k--;){const e=d.indexOf(0,o);shaders.push(d.toString('latin1',o,e));o=e+1;}}
const g=fs.readFileSync(`${dir}/level.geom`),vb=[],ib=[],SIZE=[4,8,12,16,4,4,4,8,4,4,8,4,4];
for(const c of chunks(g)){let q=c.s+4,n=g.readUInt32LE(c.s);
    if(c.id===9)while(n--){let e=0,s=0;const at={};while(g.readUInt16LE(q+e)!==255){const off=g.readUInt16LE(q+e+2),type=g[q+e+4],use=g[q+e+6]+':'+g[q+e+7];at[use]={off,type};s=Math.max(s,off+SIZE[type]);e+=8;}e+=8;const v=g.readUInt32LE(q+e);vb.push({p:q+e+4,s,at});q+=e+4+v*s;}
    if(c.id===10)while(n--){const v=g.readUInt32LE(q);ib.push(q+4);q+=4+v*2;}}
const parts=new Map();let faces=0;
vis.forEach(v=>{
    const c=chunks(d,v.s,v.e),h=c.find(e=>e.id===1).s,type=d[h+1],mesh=c.find(e=>e.id===21);
    if(!mesh||type===1||type===6)return;
    const [shader,textures]=shaders[d.readUInt16LE(h+2)].split('/'),texture=textures.split(',')[0];
    if(/nosun|level_lods/.test(texture)||/trans$/.test(shader))return;
    const box=[0,1,2,3,4,5].map(k=>d.readFloatLE(h+4+k*4)),near=(k)=>Math.max(box[k]-HUB[k],0,HUB[k]-box[k+3]);
    if(Math.hypot(near(0),near(2))>REACH)return;
    const tree=type===7||type===11,m=tree?[...Array(16)].map((_,k)=>d.readFloatLE(c.find(e=>e.id===12).s+k*4)):null;
    if(tree&&![[0,2],[3,2],[0,5],[3,5]].some(([x,z])=>seen(box[x],box[z])))return;
    const [V,vs,vn,I,is,ik]=[0,4,8,12,16,20].map(k=>d.readUInt32LE(mesh.s+k)),b=vb[V];
    const flags=(/aref|leaf/.test(shader)?1:0)|(/leaf/.test(shader)?2:0)|(tree?4:0),key=texture+flags,part=parts.get(key)??parts.set(key,{texture,flags,v:[],i:[],n:0}).get(key);
    // A tree with several levels of detail keeps the finest first.
    let from=is,count=ik;const lod=c.find(e=>e.id===6);if(lod){from+=d.readUInt32LE(lod.s+20);count=d.readUInt16LE(lod.s+24)*3;}
    const map=new Map(),point=k=>{let i=map.get(k);if(i!==undefined)return i;
        const q=b.p+(vs+k)*b.s,n=b.at['3:0'],t=b.at['5:0'],T=b.at['6:0'],B=b.at['7:0'];
        let p=[0,4,8].map(o=>g.readFloatLE(q+o)),N=[2,1,0].map(o=>g[q+n.off+o]/127.5-1),uv;
        const s=o=>g.readInt16LE(q+t.off+o);
        if(tree){const w=(a,l)=>[0,1,2].map(j=>a[0]*m[j]+a[1]*m[4+j]+a[2]*m[8+j]+l*m[12+j]);p=w(p,1);N=w(N,0);const l=Math.hypot(...N)||1;N=N.map(x=>x/l);uv=[s(0)/2048,s(2)/2048];}
        else uv=[(s(0)+(T?g[q+T.off+3]/255:0))/1024,(s(2)+(B?g[q+B.off+3]/255:0))/1024];
        const o=Buffer.alloc(24);p.forEach((x,j)=>o.writeFloatLE(x-(j===1?0:HUB[j]),j*4));N.forEach((x,j)=>o.writeInt8(Math.max(-127,Math.min(127,Math.round(x*127))),12+j));o.writeFloatLE(uv[0],16);o.writeFloatLE(uv[1],20);
        part.v.push(o);map.set(k,i=part.n++);return i;};
    for(let k=0;k+2<count;k+=3){const t=[0,2,4].map(o=>g.readUInt16LE(ib[I]+(from+k)*2+o));
        if(!tree){const at=t.map(k=>b.p+(vs+k)*b.s).map(q=>[g.readFloatLE(q),g.readFloatLE(q+8)]);if(Math.hypot(at[0][0]-HUB[0],at[0][1]-HUB[2])>REACH||!at.some(p=>seen(...p)))continue;}
        part.i.push(...t.map(point));faces++;}
});
const u32=v=>{const b=Buffer.alloc(4);b.writeUInt32LE(v);return b;},all=[Buffer.from('CLS1'),u32([...parts.values()].filter(p=>p.n).length)];
for(const p of parts.values()){if(!p.n)continue;const name=Buffer.alloc(64);name.write(p.texture,'latin1');const i=Buffer.alloc(p.i.length*4);p.i.forEach((x,k)=>i.writeUInt32LE(x,k*4));all.push(name,u32(p.flags),u32(p.n),u32(p.i.length),Buffer.concat(p.v),i);}
fs.mkdirSync(path.dirname(out),{recursive:true});fs.writeFileSync(out,Buffer.concat(all));
console.log('parts',parts.size,'triangles',faces,'bytes',fs.statSync(out).size);
for(const p of [...parts.values()].sort((a,b)=>b.i.length-a.i.length).slice(0,14))console.log(p.texture,p.flags,p.i.length/3);
