// Looks for ground that holds the player and is not drawn: there the sky is seen under the feet.
//   node --max-old-space-size=8000 tools/world-check-picture.mjs <unpacked locations> <world folder: *.cut, world.ltx> <levels folder> <land folder> [report.json] [patches.json]
// The second list names the triangles of the hidden pictures that belong there; world-tiles.mjs draws them. Make it over land that has no patches yet.
import fs from 'node:fs';
import {CELL,X0,Z0,NX,NZ} from './world-cut.mjs';
const [SRC,HOME,LEVELS,LAND,OUT,FIX]=process.argv.slice(2),W=NX*CELL,D=NZ*CELL,N=W*D; // squares of a metre
const b0=fs.readFileSync(`${LAND}/height.bin`),H=new Float32Array(b0.buffer,b0.byteOffset,b0.length/4);
const list=fs.readFileSync(`${HOME}/world.ltx`,'latin1').replaceAll('\r\n','\n').split('\n[').map(s=>({n:s.replace(/^\[/,'').split(']')[0].trim(),o:s.match(/^offset = (.*)$/m)?.[1].split(',').map(Number)})).filter(l=>l.o);
const chunks=(d,s=0,e=d.length)=>{const r=[];while(s+8<=e){const id=d.readUInt32LE(s)&0x7fffffff,k=d.readUInt32LE(s+4);r.push({id,s:s+8,e:s+8+k});s+=8+k;}return r;};
const land=(x,z)=>{const u=(x+.5)/CELL,v=(z+.5)/CELL,i=Math.min(NX-2,u|0),j=Math.min(NZ-2,v|0),a=u-i,c=v-j,q=j*NX+i;return (H[q]*(1-a)+H[q+1]*a)*(1-c)+(H[q+NX]*(1-a)+H[q+NX+1]*a)*c;};
const fill=(p,q,r,f)=>{const ax=p[0]-X0-.5,az=p[2]-Z0-.5,bx=q[0]-X0-.5,bz=q[2]-Z0-.5,cx=r[0]-X0-.5,cz=r[2]-Z0-.5,x0=Math.max(0,Math.ceil(Math.min(ax,bx,cx))),x1=Math.min(W-1,Math.floor(Math.max(ax,bx,cx))),z0=Math.max(0,Math.ceil(Math.min(az,bz,cz))),z1=Math.min(D-1,Math.floor(Math.max(az,bz,cz)));if(x0>x1||z0>z1)return;
    const d=(bz-cz)*(ax-cx)+(cx-bx)*(az-cz);if(Math.abs(d)<1e-6)return;for(let z=z0;z<=z1;z++)for(let x=x0;x<=x1;x++){const u=((bz-cz)*(x-cx)+(cx-bx)*(z-cz))/d,v=((cz-az)*(x-cx)+(ax-cx)*(z-cz))/d;if(u<-1e-3||v<-1e-3||u+v>1.001)continue;f(z*W+x,u*p[1]+v*q[1]+(1-u-v)*r[1],x,z);}};
const got=new Float32Array(N).fill(1e9),who=new Uint8Array(N).fill(255),near=new Float32Array(N).fill(1e9),pic=new Uint8Array(N).fill(255),STEP=[4,8,12,16,4,4,4,8,4,4,8,4,4];
const file=(l,f)=>[`${LEVELS}/${l.n}/${f}`,`${SRC}/${l.n}/gamedata/levels/${l.n}/${f}`].find(p=>fs.existsSync(p));
const cutOf=l=>{const c=`${HOME}/${l.n}.cut`;return fs.existsSync(c)?fs.readFileSync(c):null;};
list.forEach((l,k)=>{const f=file(l,'level.cform');if(!f)return;const b=fs.readFileSync(f),nv=b.readUInt32LE(4),nt=b.readUInt32LE(8),V=new Float32Array(b.buffer.slice(b.byteOffset+36,b.byteOffset+36+nv*12)),T=new Uint32Array(b.buffer.slice(b.byteOffset+36+nv*12,b.byteOffset+36+nv*12+nt*16)),c=cutOf(l),faces=c?8+((c.readUInt32LE(0)+7)>>3):0,at=i=>[V[i*3]+l.o[0],V[i*3+1]+l.o[1],V[i*3+2]+l.o[2]];
    for(let t=0;t<nt;t++){if(c&&c[faces+(t>>3)]>>(t&7)&1)continue;fill(at(T[t*4]),at(T[t*4+1]),at(T[t*4+2]),(q,y,x,z)=>{const h=land(x,z);if(Math.abs(y-h)<Math.abs(got[q]-h)){got[q]=y;who[q]=k;}});}});
const pictures=run=>list.forEach((l,k)=>{const f=file(l,'level'),g0=file(l,'level.geom');if(!f||!g0)return;const d=fs.readFileSync(f),g=fs.readFileSync(g0),t=chunks(d).find(c=>c.id===3),c0=cutOf(l),vb=[],ib=[],sh=[];{const s=chunks(d).find(c=>c.id===2);let p=s.s+4;for(let i=0,n=d.readUInt32LE(s.s);i<n;i++){const e=d.indexOf(0,p);sh.push(d.toString('latin1',p,e));p=e+1;}}
    for(const c of chunks(g)){let q=c.s;if(c.id===9)for(let n=g.readUInt32LE(q),i=(q+=4,0);i<n;i++){let e=q,s=0;while(g.readUInt16LE(e)!==255){s=Math.max(s,g.readUInt16LE(e+2)+STEP[g[e+4]]);e+=8;}e+=8;const v=g.readUInt32LE(e);vb.push({p:e+4,s});q=e+4+v*s;}
        if(c.id===10)for(let n=g.readUInt32LE(q),i=(q+=4,0);i<n;i++){ib.push(q+4);q+=4+g.readUInt32LE(q)*2;}}
    chunks(d,t.s,t.e).forEach((v,i)=>{const hidden=!!(c0&&c0[8+(i>>3)]>>(i&7)&1),c=chunks(d,v.s,v.e),h=c.find(e=>e.id===1).s,type=d[h+1],m=c.find(e=>e.id===21);if(!m||[1,6,7,11].includes(type))return;
        const [B,vs,,I,is,all]=[0,4,8,12,16,20].map(e=>d.readUInt32LE(m.s+e)),b=vb[B],w=c.find(e=>e.id===6),from=w?d.readUInt32LE(w.s+20):0,ik=w?d.readUInt16LE(w.s+24)*3:all,P=ib[I]+(is+from)*2,at=n=>{const p=b.p+(vs+g.readUInt16LE(P+n*2))*b.s;return [g.readFloatLE(p)+l.o[0],g.readFloatLE(p+4)+l.o[1],g.readFloatLE(p+8)+l.o[2]];};
        run({l,k,i,hidden,name:sh[d.readUInt16LE(h+2)]??'',ik,at});});});
pictures(({k,hidden,ik,at})=>{if(!hidden)for(let n=0;n+2<ik;n+=3)fill(at(n),at(n+1),at(n+2),(q,y)=>{const e=Math.abs(y-got[q]);if(e<near[q]){near[q]=e;pic[q]=k;}});});
// A metre with a floor and no picture within 80 cm of it.
const bad=new Uint8Array(N);for(let q=0;q<N;q++)if(got[q]<1e8&&near[q]>.8)bad[q]=1;
const seen=new Uint8Array(N),places=[];for(let s=0;s<N;s++){if(!bad[s]||seen[s])continue;const g=[s];seen[s]=1;for(let h=0;h<g.length;h++)for(const e of [1,-1,W,-W]){const r=g[h]+e;if(r>=0&&r<N&&bad[r]&&!seen[r]){seen[r]=1;g.push(r);}}if(g.length<3)continue;
    const m=g[g.length>>1],w={};for(const q of g)w[list[who[q]].n]=(w[list[who[q]].n]||0)+1;places.push({m2:g.length,x:X0+m%W+.5,z:Z0+(m/W|0)+.5,y:+got[m].toFixed(1),who:Object.entries(w).sort((a,b)=>b[1]-a[1]).map(e=>e[0])});}
places.sort((a,b)=>b.m2-a.m2);const by={};for(const p of places)by[p.who[0]]=(by[p.who[0]]||0)+p.m2;
console.log('places',places.length,'m2',places.reduce((s,p)=>s+p.m2,0));for(const [k,v] of Object.entries(by).sort((a,b)=>b[1]-a[1]))console.log(' ',k,v);for(const p of places.slice(0,30))console.log(`  ${p.m2} m2 at ${p.x} ${p.y} ${p.z}: ${p.who}`);
if(OUT)fs.writeFileSync(OUT,JSON.stringify(places));
if(FIX){const GROUND=/terrain\\|\\(grnd|ground|asph|asf|road|water)/i,out=[];let count=0;
    pictures(({l,i,hidden,name,ik,at})=>{if(!hidden||/fake/.test(name)||!GROUND.test(name))return;const tris=[],where=new Set();
        for(let n=0;n+2<ik;n+=3){const T=[at(n),at(n+1),at(n+2)];let hit=false;const see=(q,y)=>{if(bad[q]&&Math.abs(y-got[q])<.8)hit=true;};fill(...T,see);
            // small ones between the middles of the metres
            if(!hit)for(const p of [...T,[0,1,2].map(e=>(T[0][e]+T[1][e]+T[2][e])/3)]){const x=Math.floor(p[0]-X0),z=Math.floor(p[2]-Z0);if(x>=0&&z>=0&&x<W&&z<D)see(z*W+x,p[1]);}
            if(hit){tris.push(n/3);where.add(`${Math.floor(((T[0][0]+T[1][0]+T[2][0])/3-X0)/896)}_${Math.floor(((T[0][2]+T[1][2]+T[2][2])/3-Z0)/896)}`);}}
        if(tris.length){out.push({n:l.n,i,tris,at:[...where]});count+=tris.length;}});
    fs.writeFileSync(FIX,JSON.stringify(out));console.log('patches: pictures',out.length,'triangles',count);}
