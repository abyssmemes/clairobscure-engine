// Takes the Ferris wheel of Pripyat with the square around it out of the unpacked location for the scene behind the menu.
//   node tools/menu-scene.mjs <folder with "level", "level.geom", "level.details"> <out file> [folder of textures: the picture of the grass is put there]
// Out: 'CLS1', parts, then for each: name of the texture (64), flags (1 cut out, 2 leaves, 4 bends in the wind, 8 ground, 16 blood), vertices, indices; vertices of 24 bytes; indices u32.
import fs from 'node:fs';
import path from 'node:path';
const [dir,out,pictures]=process.argv.slice(2),HUB=[112,23,206],REACH=170;
// The camera of the menu stands here and looks at the wheel: what it never sees is left out.
const EYE=[21,46],seen=(x,z)=>{x-=HUB[0]+EYE[0];z=HUB[2]+EYE[1]-z;const a=Math.atan2(x,z)*57.3;return Math.hypot(x,z)<14||(a>-64&&a<66);};
// Where on the picture a point is: -1 to 1 from the left to the right, and how far away.
const F=[-18,-46].map(v=>v/Math.hypot(18,46)),onPicture=(x,z)=>{const X=x-EYE[0],Z=z-EYE[1],d=X*F[0]+Z*F[1],r=X*F[1]-Z*F[0];return [r/d/1.026+.3,d];};
// The dead stalker sits here, by the car; bushes between him and the viewer are left out.
const SPOT=[14.6,34.4];
const chunks=(d,s=0,e=d.length)=>{const r=[];while(s+8<=e){const id=d.readUInt32LE(s)&0x7fffffff,k=d.readUInt32LE(s+4);r.push({id,s:s+8,e:s+8+k});s+=8+k;}return r;};
const d=fs.readFileSync(`${dir}/level`),top=chunks(d),get=i=>top.find(c=>c.id===i),vis=chunks(d,get(3).s,get(3).e);
const shaders=[];{let o=get(2).s+4;for(let k=d.readUInt32LE(get(2).s);k--;){const e=d.indexOf(0,o);shaders.push(d.toString('latin1',o,e));o=e+1;}}
const g=fs.readFileSync(`${dir}/level.geom`),vb=[],ib=[],SIZE=[4,8,12,16,4,4,4,8,4,4,8,4,4];
for(const c of chunks(g)){let q=c.s+4,n=g.readUInt32LE(c.s);
    if(c.id===9)while(n--){let e=0,s=0;const at={};while(g.readUInt16LE(q+e)!==255){const off=g.readUInt16LE(q+e+2),type=g[q+e+4],use=g[q+e+6]+':'+g[q+e+7];at[use]={off,type};s=Math.max(s,off+SIZE[type]);e+=8;}e+=8;const v=g.readUInt32LE(q+e);vb.push({p:q+e+4,s,at});q+=e+4+v*s;}
    if(c.id===10)while(n--){const v=g.readUInt32LE(q);ib.push(q+4);q+=4+v*2;}}
const parts=new Map();let faces=0;
// Everything that grows bends from its root as a whole: with each point go the root (x, y, z) and the height, below zero for leaves, all in 1/200 m.
const putRoot=(o,x,y,z,h)=>[x,y,z,h].forEach((a,j)=>o.writeInt16LE(Math.max(-32767,Math.min(32767,Math.round(a*200))),24+j*2));
const plants=new Map(),plant=m=>[12,13,14].map(k=>m[k].toFixed(2)).join();
vis.forEach(v=>{const c=chunks(d,v.s,v.e),h=c.find(e=>e.id===1).s,type=d[h+1];if(type!==7&&type!==11)return;const at=c.find(e=>e.id===12).s,k=plant([...Array(16)].map((_,k)=>d.readFloatLE(at+k*4))),lo=d.readFloatLE(h+8),hi=d.readFloatLE(h+20),p=plants.get(k)??plants.set(k,[lo,hi]).get(k);p[0]=Math.min(p[0],lo);p[1]=Math.max(p[1],hi);});
vis.forEach(v=>{
    const c=chunks(d,v.s,v.e),h=c.find(e=>e.id===1).s,type=d[h+1],mesh=c.find(e=>e.id===21);
    if(!mesh||type===1||type===6)return;
    const [shader,textures]=shaders[d.readUInt16LE(h+2)].split('/'),texture=textures.split(',')[0];
    if(/nosun|level_lods/.test(texture)||/trans$/.test(shader))return;
    const box=[0,1,2,3,4,5].map(k=>d.readFloatLE(h+4+k*4)),near=(k)=>Math.max(box[k]-HUB[k],0,HUB[k]-box[k+3]);
    if(Math.hypot(near(0),near(2))>REACH)return;
    const tree=type===7||type===11,m=tree?[...Array(16)].map((_,k)=>d.readFloatLE(c.find(e=>e.id===12).s+k*4)):null;
    if(tree&&/^flora/.test(shader)){const [x,far]=onPicture((box[0]+box[3])/2-HUB[0],(box[2]+box[5])/2-HUB[2]);if(far>0&&far<31&&x>.12&&x<1.25&&box[4]-box[1]<9)return;}
    if(tree&&![[0,2],[3,2],[0,5],[3,5]].some(([x,z])=>seen(box[x],box[z])))return;
    const [V,vs,vn,I,is,ik]=[0,4,8,12,16,20].map(k=>d.readUInt32LE(mesh.s+k)),b=vb[V];
    const flags=(/aref|leaf/.test(shader)?1:0)|(/leaf/.test(shader)?2:0)|(tree&&/^flora/.test(shader)?4:0)|(/^terrain/.test(texture)?8:0),key=texture+flags,part=parts.get(key)??parts.set(key,{texture,flags,v:[],i:[],n:0}).get(key);
    // A tree with several levels of detail keeps the finest first.
    let from=is,count=ik;const lod=c.find(e=>e.id===6);if(lod){from+=d.readUInt32LE(lod.s+20);count=d.readUInt16LE(lod.s+24)*3;}
    const map=new Map(),point=k=>{let i=map.get(k);if(i!==undefined)return i;
        const q=b.p+(vs+k)*b.s,n=b.at['3:0'],t=b.at['5:0'],T=b.at['6:0'],B=b.at['7:0'];
        let p=[0,4,8].map(o=>g.readFloatLE(q+o)),N=[2,1,0].map(o=>g[q+n.off+o]/127.5-1),uv;
        const s=o=>g.readInt16LE(q+t.off+o);
        if(tree){const w=(a,l)=>[0,1,2].map(j=>a[0]*m[j]+a[1]*m[4+j]+a[2]*m[8+j]+l*m[12+j]);p=w(p,1);N=w(N,0);const l=Math.hypot(...N)||1;N=N.map(x=>x/l);uv=[s(0)/2048,s(2)/2048];}
        else uv=[(s(0)+(T?g[q+T.off+3]/255:0))/1024,(s(2)+(B?g[q+B.off+3]/255:0))/1024];
        const o=Buffer.alloc(32);if(flags&4){const [lo,hi]=plants.get(plant(m));putRoot(o,m[12]-HUB[0],lo,m[14]-HUB[2],(hi-lo)*(flags&1?-1:1));}p.forEach((x,j)=>o.writeFloatLE(x-(j===1?0:HUB[j]),j*4));N.forEach((x,j)=>o.writeInt8(Math.max(-127,Math.min(127,Math.round(x*127))),12+j));o.writeFloatLE(uv[0],16);o.writeFloatLE(uv[1],20);
        part.v.push(o);map.set(k,i=part.n++);return i;};
    for(let k=0;k+2<count;k+=3){const t=[0,2,4].map(o=>g.readUInt16LE(ib[I]+(from+k)*2+o));
        if(!tree){const at=t.map(k=>b.p+(vs+k)*b.s).map(q=>[g.readFloatLE(q),g.readFloatLE(q+8)]);if(Math.hypot(at[0][0]-HUB[0],at[0][1]-HUB[2])>REACH||!at.some(p=>seen(...p)))continue;}
        part.i.push(...t.map(point));faces++;}
});
// --- the lowest floor under a point
const floors=[];
for(const p of parts.values()){if(p.flags&4||!/^(terrain|crete|ston|prop.prop_road)/.test(p.texture))continue;for(let k=0;k<p.i.length;k+=3){const t=[0,1,2].map(j=>p.v[p.i[k+j]]).map(b=>[b.readFloatLE(0),b.readFloatLE(4),b.readFloatLE(8)]);if(Math.min(...t.map(a=>Math.hypot(a[0]-EYE[0],a[2]-EYE[1])))<75)floors.push(t);}}
const cells=new Map();floors.forEach((t,n)=>{const lo=[0,2].map(j=>Math.floor(Math.min(...t.map(a=>a[j]))/4)),hi=[0,2].map(j=>Math.floor(Math.max(...t.map(a=>a[j]))/4));for(let x=lo[0];x<=hi[0];x++)for(let z=lo[1];z<=hi[1];z++){const k=x+','+z;(cells.get(k)??cells.set(k,[]).get(k)).push(n);}});
const floor=(x,z)=>{let y=1e9;for(const n of cells.get(Math.floor(x/4)+','+Math.floor(z/4))??[]){const [a,b,c]=floors[n],D=(b[0]-a[0])*(c[2]-a[2])-(c[0]-a[0])*(b[2]-a[2]);if(Math.abs(D)<1e-6)continue;const u=((x-a[0])*(c[2]-a[2])-(c[0]-a[0])*(z-a[2]))/D,w=((b[0]-a[0])*(z-a[2])-(x-a[0])*(b[2]-a[2]))/D;if(u<-1e-4||w<-1e-4||u+w>1.0001)continue;y=Math.min(y,a[1]+u*(b[1]-a[1])+w*(c[1]-a[1]));}return y;};
const add=(texture,flags,points,order,root)=>{const key=texture+flags,p=parts.get(key)??parts.set(key,{texture,flags,v:[],i:[],n:0}).get(key),from=p.n;for(const [x,y,z,N,u,v] of points){const o=Buffer.alloc(32);if(root)putRoot(o,...root);[x,y,z].forEach((a,j)=>o.writeFloatLE(a,j*4));N.forEach((a,j)=>o.writeInt8(Math.round(a*127),12+j));o.writeFloatLE(u,16);o.writeFloatLE(v,20);p.v.push(o);p.n++;}for(const k of order)p.i.push(from+k);};
// Nothing grows between the viewer and the dead.
const spotOn=onPicture(...SPOT),inTheWay=(x,z)=>{const [a,far]=onPicture(x,z);return far>0&&far<spotOn[1]&&Math.abs(a-spotOn[0])<4.2/spotOn[1]/1.026;};
let seed=7;const rnd=()=>(seed=(seed*16807)%2147483647)/2147483647;
// --- blood follows the ground: place from the dead man, size, turn, picture
const BLOOD=[[0,.45,2.6,.4,'wm_blood_drip_1'],[-.5,1.0,2.0,2.1,'wm_blood_4'],[1.2,1.6,2.4,1.1,'wm_bloodA1'],[-1.5,2.0,2.2,3.4,'wm_bloodA1'],[2.7,1.6,2.0,.2,'wm_blood_drip_1'],[-2.5,1.3,2.2,5.1,'wm_blood_drip_1'],[.4,2.5,1.8,4.2,'wm_bloodA5'],[-.6,3.3,1.5,.9,'wm_blood_4'],[2.2,3.0,1.8,2.6,'wm_bloodA2'],[-2.6,2.6,1.6,.3,'wm_blood_10']];
const toEye=[EYE[0]-SPOT[0],EYE[1]-SPOT[1]],L=Math.hypot(...toEye),fw=toEye.map(v=>v/L),sd=[-fw[1],fw[0]];
BLOOD.forEach(([side,front,size,turn,name],n)=>{const K=10,P=[],I=[],cx=SPOT[0]+sd[0]*side+fw[0]*front,cz=SPOT[1]+sd[1]*side+fw[1]*front;
    for(let j=0;j<=K;j++)for(let i=0;i<=K;i++){const a=(i/K-.5)*size,b=(j/K-.5)*size,x=cx+a*Math.cos(turn)-b*Math.sin(turn),z=cz+a*Math.sin(turn)+b*Math.cos(turn);P.push([x,Math.min(floor(x,z),1e3)+.012+n*.0008,z,[0,1,0],i/K,j/K]);}
    for(let j=0;j<K;j++)for(let i=0;i<K;i++){const q=j*(K+1)+i;I.push(q,q+1,q+K+1,q+1,q+K+2,q+K+1);}
    if(P.every(p=>p[1]<100))add('wm\\'+name,17,P,I);else console.log('no floor under blood',n);});
// --- the grass of the location itself
{const f=fs.readFileSync(`${dir}/level.details`),c=chunks(f),h=c.find(e=>e.id===0).s,[ox,oz,w,H]=[8,12,16,20].map(o=>f.readInt32LE(h+o)),S=c.find(e=>e.id===2).s;
const models=chunks(f,c.find(e=>e.id===1).s,c.find(e=>e.id===1).e).map(m=>{let o=f.indexOf(0,m.s)+1;o=f.indexOf(0,o)+1;const n=f.readUInt32LE(o+12),k=f.readUInt32LE(o+16);return {lo:f.readFloatLE(o+4),hi:f.readFloatLE(o+8),v:[...Array(n)].map((_,i)=>[0,4,8,12,16].map(j=>f.readFloatLE(o+20+i*20+j))),i:[...Array(k)].map((_,i)=>f.readUInt16LE(o+20+n*20+i*2))};});
let blades=0;for(let sz=0;sz<H;sz++)for(let sx=0;sx<w;sx++){const X=(sx-ox)*2-HUB[0],Z=(sz-oz)*2-HUB[2],far=Math.hypot(X-EYE[0],Z-EYE[1]);if(far>62||far<2||!seen(X+HUB[0],Z+HUB[2]))continue;
    const p=S+(sz*w+sx)*16,a=f.readUInt32LE(p),b=f.readUInt32LE(p+4),ids=[a>>>20&63,a>>>26&63,b&63,b>>>6&63];
    ids.forEach((id,k)=>{if(id===63||!models[id])return;const pal=f.readUInt16LE(p+8+k*2),dense=[0,4,8,12].reduce((s,j)=>s+(pal>>>j&15),0)/60,n=dense*(far<30?18:9);
        for(let t=0;t<Math.floor(n+rnd());t++){const x=X+rnd()*2,z=Z+rnd()*2,y=floor(x,z);if(y>100||Math.hypot(x-SPOT[0],z-SPOT[1])<3.2||inTheWay(x,z))continue;const m=models[id],s=(m.lo+(m.hi-m.lo)*rnd())*.62,r=rnd()*6.283,C=Math.cos(r)*s,D=Math.sin(r)*s;
            add('clair\\menu_grass',7,m.v.map(([vx,vy,vz,u,v])=>[x+vx*C-vz*D,y+vy*s,z+vx*D+vz*C,[0,1,0],u,v]),m.i,[x,y,z,-Math.max(...m.v.map(a=>a[1]))*s]);blades++;faces+=m.i.length/3;}});}
console.log('grass',blades);
if(pictures){fs.mkdirSync(pictures+'/clair',{recursive:true});fs.copyFileSync(`${dir}/build_details.dds`,pictures+'/clair/menu_grass.dds');for(const p of parts.values())if(p.flags&8){fs.copyFileSync(`${dir}/terrain/${p.texture.split('\\').pop()}.dds`,pictures+'/clair/menu_ground.dds');p.texture='clair\\menu_ground';}}}
const u32=v=>{const b=Buffer.alloc(4);b.writeUInt32LE(v);return b;},all=[Buffer.from('CLS1'),u32([...parts.values()].filter(p=>p.n).length)];
for(const p of parts.values()){if(!p.n)continue;const name=Buffer.alloc(64);name.write(p.texture,'latin1');const i=Buffer.alloc(p.i.length*4);p.i.forEach((x,k)=>i.writeUInt32LE(x,k*4));all.push(name,u32(p.flags),u32(p.n),u32(p.i.length),Buffer.concat(p.v),i);}
fs.mkdirSync(path.dirname(out),{recursive:true});fs.writeFileSync(out,Buffer.concat(all));
console.log('parts',parts.size,'triangles',faces,'bytes',fs.statSync(out).size);
for(const p of [...parts.values()].sort((a,b)=>b.i.length-a.i.length).slice(0,14))console.log(p.texture,p.flags,p.i.length/3);
