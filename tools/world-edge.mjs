// Hills with forest behind the edge of the map: only heights and flat pictures of trees, nothing to touch.
//   node tools/world-edge.mjs <unpacked locations> <work folder> <game data folder>
import fs from 'node:fs';
import {CELL,X0,Z0,NX,NZ} from './world-cut.mjs';
const [SRC,TMP,OUT]=process.argv.slice(2),D='l01_escape',dir=`${SRC}/${D}/gamedata/levels/${D}`;
const STEP=16,PATCH=128,AWAY=4096,WX=NX*CELL,WZ=NZ*CELL,GX=(WX+2*AWAY)/STEP+1,GZ=(WZ+2*AWAY)/STEP+1,ox=X0-AWAY,oz=Z0-AWAY;
const raw=fs.readFileSync(`${TMP}/height.bin`),Y=new Float32Array(raw.buffer,raw.byteOffset,raw.length/4);
const clamp=(v,a,b)=>v<a?a:v>b?b:v,lerp=(a,b,t)=>a+(b-a)*t,soft=(a,b,v)=>{v=clamp((v-a)/(b-a),0,1);return v*v*(3-2*v);};
const hash=(i,j)=>{let h=Math.imul(i,374761393)+Math.imul(j,668265263)|0;h=Math.imul(h^h>>>13,1274126177);return ((h^h>>>16)>>>0)/4294967295;};
const noise=(x,z)=>{const i=Math.floor(x),j=Math.floor(z),u=soft(0,1,x-i),v=soft(0,1,z-j);return lerp(lerp(hash(i,j),hash(i+1,j),u),lerp(hash(i,j+1),hash(i+1,j+1),u),v);};
const layers=(x,z,n)=>{let s=0,a=.5,t=0;for(let k=0;k<n;k++){s+=noise(x+k*17.3,z-k*9.1)*a;t+=a;a*=.5;const c=x*1.6-z*1.2;z=x*1.2+z*1.6;x=c;}return s/t;};
const land=(x,z)=>Y[clamp(Math.round((z-Z0)/CELL),0,NZ-1)*NX+clamp(Math.round((x-X0)/CELL),0,NX-1)];
// --- heights: go on from the edge of the land and grow into hills
const away=(x,z)=>Math.hypot(Math.max(0,X0-x,x-X0-WX),Math.max(0,Z0-z,z-Z0-WZ));
const height=(x,z)=>{const d=away(x,z),cx=clamp(x,X0,X0+WX),cz=clamp(z,Z0,Z0+WZ);let low=1e9,sum=0,w=0;
    for(let k=-4;k<=4;k++)low=Math.min(low,x===cx?land(cx+k*CELL,cz):z===cz?land(cx,cz+k*CELL):land(cx,cz));
    const r=d*.8,sx=z!==cz?1:0,sz=x!==cx?1:0;for(let k=-6;k<=6;k++){const g=Math.exp(-k*k/12);sum+=land(cx+k/6*r*sx,cz+k/6*r*sz)*g;w+=g;}
    const base=lerp(low-.4,sum/w,soft(0,260,d)),hills=layers(x/900,z/900,5),ridge=1-Math.abs(layers(x/1700+40,z/1700,3)*2-1);
    return base+soft(10,420,d)*(8+34*hills)+soft(250,2600,d)*(-12+110*hills*ridge+46*ridge);};
const forest=(x,z)=>{const d=away(x,z);return clamp((layers(x/420+7,z/420-3,4)-.40)*7+.35*(1-soft(60,360,d)),0,1)*soft(6,16,d);};
const red=(x,z)=>soft(900,-200,Math.hypot(Math.max(0,x-900),Math.max(0,3950-z,z-4900)));
const H=new Float32Array(GX*GZ),grid=Buffer.alloc(GX*GZ*4);
for(let j=0;j<GZ;j++)for(let i=0;i<GX;i++){const x=ox+i*STEP,z=oz+j*STEP,q=j*GX+i;if(!away(x,z)&&x>X0&&x<X0+WX&&z>Z0&&z<Z0+WZ)continue;H[q]=height(x,z);
    grid.writeUInt16LE(clamp(Math.round((H[q]+200)*64),0,65535),q*4);grid[q*4+2]=forest(x,z)*255;grid[q*4+3]=red(x,z)*255;}
const top=(x,z)=>{const u=(x-ox)/STEP,v=(z-oz)/STEP,i=Math.floor(u),j=Math.floor(v),a=u-i,b=v-j,q=j*GX+i;return lerp(lerp(H[q],H[q+1],a),lerp(H[q+GX],H[q+GX+1],a),b);};
// --- pictures of the trees, from the location itself
const chunks=(d,s=0,e=d.length)=>{const r=[];while(s+8<=e){const id=d.readUInt32LE(s)&0x7fffffff,k=d.readUInt32LE(s+4);r.push({id,s:s+8,e:s+8+k});s+=8+k;}return r;};
const d=fs.readFileSync(`${dir}/level`),t=chunks(d).find(c=>c.id===3),seen=new Map();
for(const c of chunks(d,t.s,t.e)){const p=chunks(d,c.s,c.e),h=p.find(e=>e.id===1).s,l=p.find(e=>e.id===11);if(d[h+1]!==6||!l)continue;
    const b=[4,8,12,16,20,24].map(o=>d.readFloatLE(h+o)),high=b[4]-b[1],wide=Math.max(b[3]-b[0],b[5]-b[2]);if(high<13||high>40||wide>24)continue;
    const f=[...Array(8)].map((_,k)=>{const v=[...Array(4)].map((_,n)=>{const o=l.s+(k*4+n)*28;return {p:[0,4,8].map(e=>d.readFloatLE(o+e)),u:d.readFloatLE(o+12),v:d.readFloatLE(o+16),hemi:d[o+23]};});
        const up=[...v].sort((a,b)=>a.p[1]-b.p[1]),low=up.slice(0,2),hi=up.slice(2),ax=[low[1].p[0]-low[0].p[0],low[1].p[2]-low[0].p[2]],side=(a)=>a.p[0]*ax[0]+a.p[2]*ax[1];low.sort((a,b)=>side(a)-side(b));hi.sort((a,b)=>side(a)-side(b));
        return {uv:[...low,...hi].flatMap(e=>[e.u,e.v]),w:Math.hypot(...ax),h:hi[0].p[1]-low[0].p[1],hemi:v.reduce((s,e)=>s+e.hemi,0)/4};});
    const key=f[0].uv.map(v=>v.toFixed(4)).join();let e=seen.get(key);if(!e)seen.set(key,e={n:0,f,high,hemi:0});e.n++;e.hemi=Math.max(e.hemi,f[0].hemi);}
// Green ones by the border, where the forest of the map is green; the brown ones belong to the Red Forest.
const dds=fs.readFileSync(`${dir}/level_lods.dds`),tw=dds.readUInt32LE(16),th=dds.readUInt32LE(12);
const green=e=>{const u=e.f[0].uv,U=[0,2,4,6].map(k=>u[k]*tw),V=[1,3,5,7].map(k=>u[k]*th);let g=0,w=0;for(let y=Math.min(...V);y<Math.max(...V);y+=4)for(let x=Math.min(...U);x<Math.max(...U);x+=4){const o=128+((y>>2)*(tw>>2)+(x>>2))*16;if(dds[o]<128&&dds[o+1]<128)continue;for(const c of [dds.readUInt16LE(o+8),dds.readUInt16LE(o+10)]){g+=(c>>5&63)*4-(c>>11)*8;w++;}}return g/w;};
const all=[...seen.values()].filter(e=>e.n>20).sort((a,b)=>b.n-a.n).map(e=>Object.assign(e,{green:green(e)})),order=[...all].sort((a,b)=>b.green-a.green);
const sorts=[...order.slice(0,6),...order.slice(-2)],looks=[];
for(const s of sorts)for(const f of s.f.slice(0,8))if(f.w>2&&f.h>8)looks.push(f);
console.log('sorts',sorts.map(s=>`${s.n}x ${s.high.toFixed(0)} m, green ${s.green.toFixed(1)}`).join('; '),'pictures',looks.length);
// --- places: thick by the edge, wider apart where nobody can tell
const parts=[];let count=0;const px=(GX-1)*STEP/PATCH,pz=(GZ-1)*STEP/PATCH;let salt=1;const rnd=()=>hash(salt++,77);
for(let j=0;j<pz;j++)for(let i=0;i<px;i++){const x=ox+i*PATCH,z=oz+j*PATCH;if(x>=X0&&x<X0+WX&&z>=Z0&&z<Z0+WZ)continue;
    const mid=away(x+PATCH/2,z+PATCH/2),gap=mid<350?9:mid<900?12:mid<2000?18:26,grow=mid<900?1:mid<2000?1.15:1.35,list=[];let lo=1e9,hi=-1e9;
    for(let b=0;b<=8;b++)for(let a=0;a<=8;a++){const h=H[((z-oz)/STEP+b)*GX+(x-ox)/STEP+a];lo=Math.min(lo,h);hi=Math.max(hi,h);}
    for(let b=gap/2;b<PATCH;b+=gap)for(let a=gap/2;a<PATCH;a+=gap){const u=x+clamp(a+(rnd()-.5)*gap,0,PATCH-.1),v=z+clamp(b+(rnd()-.5)*gap,0,PATCH-.1),f=forest(u,v);if(rnd()>f*1.1+.012||away(u,v)<9)continue;
        const s=Math.floor(clamp(layers(u/260+3,v/260,2)*1.8-.4,0,.999)*6),w=red(u,v),k=((rnd()<w*.7?6+Math.floor(rnd()*2):rnd()<.6?s:Math.floor(rnd()*6))*8+Math.floor(rnd()*8))%looks.length;
        const r=Buffer.alloc(16);r.writeFloatLE(u,0);r.writeFloatLE(top(u,v)-.4,4);r.writeFloatLE(v,8);r[12]=k;r[13]=clamp((.75+rnd()*.5)*grow*100,0,255);r[14]=90+rnd()*165;r[15]=red(u,v)*255;list.push(r);}
    parts.push({x,z,lo,hi:hi+34,first:count,n:list.length,list});count+=list.length;}
const head=Buffer.alloc(48);head.write('GEDG',0,'latin1');[1,STEP,PATCH,GX,GZ,looks.length,parts.length,count].forEach((v,k)=>head.writeUInt32LE(v,4+k*4));head.writeFloatLE(ox,36);head.writeFloatLE(oz,40);
const look=Buffer.alloc(looks.length*48);looks.forEach((f,k)=>[...f.uv,f.w,f.h,.62,0].forEach((v,e)=>look.writeFloatLE(v,k*48+e*4)));
const list=Buffer.alloc(parts.length*24);parts.forEach((p,k)=>{[p.x,p.z,p.lo,p.hi].forEach((v,e)=>list.writeFloatLE(v,k*24+e*4));list.writeUInt32LE(p.first,k*24+16);list.writeUInt32LE(p.n,k*24+20);});
fs.writeFileSync(`${OUT}/levels/${D}/world.edge`,Buffer.concat([head,look,list,grid,...parts.flatMap(p=>p.list)]));
console.log('patches',parts.length,'trees',count,'size',((48+look.length+list.length+grid.length+count*16)/1048576).toFixed(1),'MB');
