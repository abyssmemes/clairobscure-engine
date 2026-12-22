// Joins two imported locations into one level. The strip between them follows the
// world map of GAMMA, see design/world-map.md.
//   node tools/world-join.mjs <first project> <second project> <world project> <work folder>
import fs from 'node:fs';
import path from 'node:path';
import {readObject,writeObject,DEAD,readTexture,sample,writeTexture} from './world-lib.mjs';

const [A,B,W,TMP]=process.argv.slice(2),a='l01_escape',b='l02_garbage';
// Multiples of the 0.7 m navigation cell, so both navigation maps share one lattice.
export const OFF=[74.9,17.5,1438.5];
const Z0=815,Z1=1015,X0=-518,X1=548;
// Centre of the road on the map, from its bright line.
const ROAD=[[840,32],[860,33],[880,35],[900,41],[920,48],[940,56],[960,61],[980,67],[1000,72]];
const models=(p,l)=>`${p}/rawdata/objects/levels/${l}`,dest=models(W,a),scene=`${W}/rawdata/levels/${a}`;
const smooth=t=>{t=Math.min(1,Math.max(0,t));return t*t*(3-2*t);};
const lerp=(p,q,t)=>p+(q-p)*t;

// --- ground of one location on a 1 m grid: height, texture coordinate, road
function ground(o,off,z0,z1){
    const w=X1-X0+1,h=z1-z0+1,y=new Float32Array(w*h).fill(NaN),u=new Float32Array(w*h),v=new Float32Array(w*h),r=new Uint8Array(w*h),mat=new Map(o.surfaces.map(s=>[s.name,s]));
    for(const m of o.meshes){const P=m.P.a,T=m.T.a,p=m.p.a,U=m.uv.a;for(let f=0;f<m.S.n;f++){
        const s=mat.get(m.surf[m.S.a[f]]);if(!s.texture.startsWith('terrain\\'))continue;
        const q=[0,1,2].map(k=>{const i=P[f*3+k]*3,t=T[f*3+k]*2;return [p[i]+off[0]-X0,p[i+1]+off[1],p[i+2]+off[2]-z0,U[t],U[t+1]];});
        const zs=q.map(e=>e[2]);if(Math.max(...zs)<0||Math.min(...zs)>h)continue;
        const xs=q.map(e=>e[0]),d=(q[1][0]-q[0][0])*(q[2][2]-q[0][2])-(q[2][0]-q[0][0])*(q[1][2]-q[0][2]);if(Math.abs(d)<1e-6)continue;
        for(let z=Math.max(0,Math.ceil(Math.min(...zs)));z<=Math.min(h-1,Math.max(...zs));z++)for(let x=Math.max(0,Math.ceil(Math.min(...xs)));x<=Math.min(w-1,Math.max(...xs));x++){
            const k=((x-q[0][0])*(q[2][2]-q[0][2])-(q[2][0]-q[0][0])*(z-q[0][2]))/d,l=((q[1][0]-q[0][0])*(z-q[0][2])-(x-q[0][0])*(q[1][2]-q[0][2]))/d;if(k<-1e-4||l<-1e-4||k+l>1.0001)continue;
            const at=j=>q[0][j]+k*(q[1][j]-q[0][j])+l*(q[2][j]-q[0][j]),i=z*w+x,Y=at(1);if(!(Y<=y[i])){y[i]=Y;u[i]=at(3);v[i]=at(4);r[i]=/asphalt/.test(s.material)?1:0;}
        }
    }}
    // Past its own edge a location continues with its last known column.
    for(let z=0;z<h;z++)for(const dir of [1,-1]){let last=-1;for(let n=0;n<w;n++){const x=dir>0?n:w-1-n,i=z*w+x;if(!isNaN(y[i])){last=i;continue;}if(last<0)continue;y[i]=y[last];u[i]=u[last];v[i]=v[last];}}
    return {y,u,v,r,w,z0,z1,at(F,x,z){x=Math.min(w-1.001,Math.max(0,x-X0));z=Math.min(h-1.001,Math.max(0,z-z0));const i=x|0,j=z|0,c=x-i,d=z-j,q=j*w+i;return (F[q]*(1-c)+F[q+1]*c)*(1-d)+(F[q+w]*(1-c)+F[q+w+1]*c)*d;}};
}
function centre(g,z,near){z=Math.round(Math.min(g.z1,Math.max(g.z0,z)))-g.z0;let s=0,n=0;for(let x=near-45;x<=near+45;x++)if(g.r[z*g.w+x-X0]){s+=x;n++;}return n?s/n:NaN;}
const track=(g,near)=>{const c=[];for(let z=g.z0,last=near;z<=g.z1;z++){const v=centre(g,z,Math.round(last));c.push(isNaN(v)?last:last=lerp(last,v,.35));}return z=>{const t=Math.min(c.length-1.001,Math.max(0,z-g.z0)),i=t|0;return lerp(c[i],c[i+1],t-i);};};

console.time('models');
const oa=readObject(`${models(A,a)}/${a}_sector_30.object`),ob=readObject(`${models(B,b)}/${b}_sector_0.object`);
const ga=ground(oa,[0,0,0],780,964),gb=ground(ob,OFF,952,1050);
const ca=track(ga,22),cbUp=(()=>{// The second road is followed from its far end, where it is known.
    const c=[];let last=110;for(let z=gb.z1;z>=gb.z0;z--){const v=centre(gb,z,Math.round(last));if(!isNaN(v))last=lerp(last,v,.5);c[z-gb.z0]=last;}return z=>{const t=Math.min(c.length-1.001,Math.max(0,z-gb.z0)),i=t|0;return lerp(c[i],c[i+1],t-i);};})();
const line=[[Z0,ca(Z0)],...ROAD,[Z1,cbUp(Z1)]];
const road=z=>{let i=0;while(i<line.length-2&&z>line[i+1][0])i++;const p=line[Math.max(0,i-1)],q=line[i],r=line[i+1],s=line[Math.min(line.length-1,i+2)],t=Math.min(1,Math.max(0,(z-q[0])/(r[0]-q[0])));return .5*(2*q[1]+(r[1]-p[1])*t+(2*p[1]-5*q[1]+4*r[1]-s[1])*t*t+(3*q[1]-p[1]-3*r[1]+s[1])*t**3);};
for(const z of [815,850,900,950,1000,1015])console.log('road',z,'first',ca(z).toFixed(1),'second',cbUp(z).toFixed(1),'map',road(z).toFixed(1));

// How far each location's ground slides sideways so that its road lies on the map's one.
const fade=d=>smooth(1-(Math.abs(d)-12)/190);
const slideA=(x,z)=>(road(z)-ca(z))*fade(x-road(z)),slideB=(x,z)=>(road(z)-cbUp(z))*fade(x-road(z));
const part=z=>smooth((z-Z0)/(Z1-Z0));
const ha=(x,z)=>ga.at(ga.y,x-slideA(x,z),z),hb=(x,z)=>gb.at(gb.y,x-slideB(x,z),z);
export const height=(x,z)=>z<=Z0?ga.at(ga.y,x,z):z>=Z1?gb.at(gb.y,x,z):lerp(ha(x,z),hb(x,z),part(z));
// New place of a point that stood on the old ground.
function carry(x,y,z,second){
    if(second?z>=Z1:z<=Z0)return [x,y,z];
    const g=second?gb:ga,slide=second?slideB:slideA;let X=x;for(let i=0;i<8;i++)X=x+slide(X,z);
    return [X,y+height(X,z)-g.at(g.y,x,z),z];
}

// --- cut the ground at the strip, move everything else that stands in it
function cut(o,off,second){
    let thin=0;const edge=[],mat=new Map(o.surfaces.map(s=>[s.name,s])),plane=(second?Z1:Z0)-off[2],inside=z=>second?z>=plane:z<=plane;
    for(const m of o.meshes){
        const count=m.S.n,p=m.p;const moved=new Map();
        for(let f=0;f<count;f++){
            const ids=[0,1,2].map(k=>m.P.a[f*3+k]),zs=ids.map(i=>p.a[i*3+2]),inn=zs.map(inside);if(inn.every(Boolean))continue;
            const s=m.S.a[f];
            if(!mat.get(m.surf[s]).texture.startsWith('terrain\\')){
                for(let k=0;k<3;k++){const i=ids[k];let j=moved.get(i);if(j===undefined){const x=p.a[i*3],y=p.a[i*3+1],z=p.a[i*3+2],c=carry(x+off[0],y+off[1],z+off[2],second);p.push(c[0]-off[0],c[1]-off[1],z);j=p.n/3-1;moved.set(i,j);}m.P.a[f*3+k]=j;}
                const v=[0,1,2].map(k=>{const i=m.P.a[f*3+k]*3;return [p.a[i],p.a[i+1],p.a[i+2]];}),e=v[1].map((q,i)=>q-v[0][i]),g=v[2].map((q,i)=>q-v[0][i]),n=Math.hypot(e[1]*g[2]-e[2]*g[1],e[2]*g[0]-e[0]*g[2],e[0]*g[1]-e[1]*g[0]),long=Math.max(Math.hypot(...e),Math.hypot(...g));
                if(n<2e-3*long*long||n<1e-6||ids.every((i,k)=>Math.abs(p.a[m.P.a[f*3+k]*3+2]+off[2]-(second?950.1:966.38))<.3)){m.S.a[f]=DEAD;thin++;}
                continue;
            }
            m.S.a[f]=DEAD;if(!inn.some(Boolean))continue;
            // Clip one triangle against the edge of the strip.
            const poly=[];for(let k=0;k<3;k++){const n=(k+1)%3,get=c=>{const i=ids[c]*3,t=m.T.a[f*3+c]*2,q=f*9+c*3;return [p.a[i],p.a[i+1],p.a[i+2],m.uv.a[t],m.uv.a[t+1],m.nr.a[q],m.nr.a[q+1],m.nr.a[q+2]];},c=get(k),d=get(n);if(inn[k])poly.push(c);if(inn[k]!==inn[n]){const t=(plane-c[2])/(d[2]-c[2]),e=c.map((v,i)=>lerp(v,d[i],t));e[2]=plane;poly.push(e);edge.push([e[0]+off[0],e[1]+off[1]]);}}
            for(let k=1;k+1<poly.length;k++){for(const c of [poly[0],poly[k],poly[k+1]]){m.P.push(p.n/3);m.T.push(m.uv.n/2);p.push(c[0],c[1],c[2]);m.uv.push(c[3],c[4]);m.nr.push(c[5],c[6],c[7]);}m.S.push(s);m.sg.push(m.sg.a[f]);}
        }
    }
    console.log('thin faces dropped',thin);
    edge.sort((p,q)=>p[0]-q[0]);
    // Points on the ground itself, without layers above it.
    const out=[];for(const e of edge){const l=out[out.length-1];if(l&&e[0]-l[0]<.02){l[1]=Math.min(l[1],e[1]);continue;}out.push([...e]);}
    return out;
}
// The checkpoint gate of the first location is part of its model and shut. Both leaves
// turn a quarter outwards around their posts, the lock between them goes.
function openGate(o,box,hinges){
    const [lo,hi]=box,mat=new Map(o.surfaces.map(s=>[s.name,s]));let turned=0,gone=0;
    for(const m of o.meshes){
        const p=m.p.a,root=new Map(),own=[],key=i=>[0,1,2].map(k=>Math.round(p[i*3+k]*1000)).join(),find=v=>{while(root.get(v)!==v)v=root.get(v);return v;};
        for(let f=0;f<m.S.n;f++){
            const s=m.S.a[f];if(s===DEAD||mat.get(m.surf[s]).texture.startsWith('terrain\\'))continue;
            const ids=[0,1,2].map(k=>m.P.a[f*3+k]);if(!ids.every(i=>lo.every((v,k)=>p[i*3+k]>=v&&p[i*3+k]<=hi[k])))continue;
            const ks=ids.map(key);for(const v of ks)if(!root.has(v))root.set(v,v);root.set(find(ks[0]),find(ks[1]));root.set(find(ks[2]),find(ks[1]));own.push([f,ids,ks[0]]);
        }
        const part=new Map();for(const [,ids,k] of own){const r=find(k),e=part.get(r)??[1e9,-1e9];for(const i of ids){e[0]=Math.min(e[0],p[i*3]);e[1]=Math.max(e[1],p[i*3]);}part.set(r,e);}
        const moved=new Map(),middle=(hinges[0][0]+hinges[1][0])/2;
        for(const [f,ids,k] of own){
            const [x0,x1]=part.get(find(k));if(x1-x0<.35&&Math.abs((x0+x1)/2-middle)<.3){m.S.a[f]=DEAD;gone++;continue;}
            const left=(x0+x1)/2<middle,[hx,hz]=hinges[left?0:1],turn=(x,z)=>left?[-z,x]:[z,-x];turned++;
            for(let c=0;c<3;c++){const i=ids[c];let j=moved.get(i);if(j===undefined){const q=m.p.a,[x,z]=turn(q[i*3]-hx,q[i*3+2]-hz);m.p.push(hx+x,q[i*3+1],hz+z);j=m.p.n/3-1;moved.set(i,j);}m.P.a[f*3+c]=j;const n=f*9+c*3,[u,v]=turn(m.nr.a[n],m.nr.a[n+2]);m.nr.a[n]=u;m.nr.a[n+2]=v;}
        }
    }
    console.log('gate faces turned',turned,'lock faces removed',gone);
    if(!turned)throw Error('The gate is not where it was');
}
openGate(oa,[[10.3,16.9,687.3],[19.6,20.8,688.1]],[[10.4,687.7],[19.5,687.7]]);
const south=cut(oa,[0,0,0],false),north=cut(ob,OFF,true);
console.log('edges',south.length,south[0],south.at(-1),north.length,north[0],north.at(-1));

// --- the strip: columns run along the road
const us=[];for(let u=-900;u<=540;){us.push(u);const d=Math.abs(u<0?u+.01:u);u+=d<5.5?2.75:d<40?3:d<150?5:9;}
const mid=us.map(u=>u);{const i=mid.findIndex(u=>u>-5.6);mid.splice(i,mid.findIndex(u=>u>5.4)-i,-5.5,-2.75,0,2.75,5.5);}
const cols=[...new Set(mid.map(v=>+v.toFixed(3)))].sort((p,q)=>p-q).filter((v,i,l)=>!i||v-l[i-1]>1.2);
const rows=[];for(let z=Z0+4;z<Z1-2;z+=4)rows.push(z);
const colX=(u,z)=>Math.min(X1,Math.max(X0,u+lerp(28,road(z),fade(u))));
const pts=[],tris=[];const add=(x,y,z)=>pts.push([x,y,z])-1;
// The strip keeps the outer borders of the two locations.
const lo=X0,hi=z=>lerp(405,X1,smooth((z-Z0)/60));
const grid=rows.map(z=>{const l=[];let last=-1e9;for(const u of cols){const x=Math.min(hi(z),Math.max(lo,colX(u,z)));if(x-last<.3)continue;last=x;l.push(add(x,height(x,z),z));}return l;});
const border=(e,z)=>e.map(([x,y])=>add(x,y,z));
const lines=[border(south,Z0),...grid,border(north,Z1)];
for(let i=0;i+1<lines.length;i++){const p=lines[i],q=lines[i+1];let s=0,t=0;while(s+1<p.length||t+1<q.length){const ps=pts[p[s]],qt=pts[q[t]];
    const next=t+1>=q.length||(s+1<p.length&&pts[p[s+1]][0]<=pts[q[t+1]][0]);
    if(next){tris.push([p[s],q[t],p[s+1]]);s++;}else{tris.push([p[s],q[t],q[t+1]]);t++;}}}
const area=t=>{const [p,q,r]=t.map(i=>pts[i]);return Math.abs((q[0]-p[0])*(r[2]-p[2])-(r[0]-p[0])*(q[2]-p[2]));};
const faces=tris.filter(t=>area(t)>1e-4);
const nr=pts.map(()=>[0,0,0]);for(const t of faces){const [p,q,r]=t.map(i=>pts[i]),e=q.map((v,i)=>v-p[i]),f=r.map((v,i)=>v-p[i]);let n=[e[1]*f[2]-e[2]*f[1],e[2]*f[0]-e[0]*f[2],e[0]*f[1]-e[1]*f[0]];if(n[1]<0){n=n.map(v=>-v);[t[1],t[2]]=[t[2],t[1]];}for(const i of t)for(let k=0;k<3;k++)nr[i][k]+=n[k];}
for(const n of nr){const l=Math.hypot(...n)||1;for(let k=0;k<3;k++)n[k]/=l;}
console.log('strip',pts.length,'points',faces.length,'faces');

// --- its own texture: neighbours at the edges, the map in the middle
const TX=X0-8,TW=X1+8-TX,TZ=Z0-8,TH=Z1+8-TZ,w=2048,h=512,uv=(x,z)=>[(x-TX)/TW,1-(z-TZ)/TH];
const tex={ea:readTexture(`${TMP}/t/e.rgba.dds`),eb:readTexture(`${TMP}/t/g.rgba.dds`),ma:readTexture(`${TMP}/t/em.rgba.dds`),mb:readTexture(`${TMP}/t/gm.rgba.dds`)};
const map=fs.readFileSync(`${TMP}/../map/map.dds`),mw=4096,mh=8192,mo=map.length-mw*mh*4,bgr=map.readUInt32LE(92)===0xff0000;
const mapAt=(x,z)=>{const X=(358+(x+335)/3.64)/1024*mw,Y=(2434-(z+630)/3.64)/2634*mh,i=X|0,j=Y|0,c=X-i,d=Y-j,q=mo+(j*mw+i)*4,r=[0,0,0];for(let k=0;k<3;k++){const s=bgr?2-k:k;r[k]=(map[q+s]*(1-c)+map[q+4+s]*c)*(1-d)+(map[q+mw*4+s]*(1-c)+map[q+mw*4+4+s]*c)*d;}return r;};
let mean=[0,0,0],mn=0;for(let z=Z0;z<Z1;z+=5)for(let x=-400;x<400;x+=5){const c=mapAt(x,z);for(let k=0;k<3;k++)mean[k]+=c[k];mn++;}mean=mean.map(v=>v/mn);
const col=Buffer.alloc(w*h*4),msk=Buffer.alloc(w*h*4),wood=new Float32Array(w*h);
const look=(g,x,z,t,m)=>{const u=g.at(g.u,x,z),v=g.at(g.v,x,z);return [sample(t,u,v),sample(m,u,v)];};
for(let j=0;j<h;j++)for(let i=0;i<w;i++){
    const x=TX+(i+.5)/w*TW,z=TZ+(1-(j+.5)/h)*TH,zc=Math.min(Z1,Math.max(Z0,z)),t=part(zc),p=(j*w+i)*4;
    const [c1,m1]=look(ga,x-slideA(x,zc),z,tex.ea,tex.ma),[c2,m2]=look(gb,x-slideB(x,zc),z,tex.eb,tex.mb),M=mapAt(x,zc),lum=(M[0]+M[1]+M[2])/(mean[0]+mean[1]+mean[2]);
    const d=Math.abs(x-road(zc)),off=smooth((d-6)/8),mids=smooth((zc-Z0)/35)*smooth((Z1-zc)/35)*off;wood[j*w+i]=lum;
    for(let k=0;k<3;k++){const c=lerp(c1[k],c2[k],t),tone=M[k]/mean[k];col[p+k]=Math.max(0,Math.min(255,c*lerp(1,Math.min(1.6,Math.max(.45,tone)),mids*.8)));}
    col[p+3]=255;
    // red grass, green asphalt, blue earth. Bright spots of the map are bare earth.
    const bare=mids*smooth((lum-1.12)/.45);const ms=[0,1,2,3].map(k=>lerp(m1[k],m2[k],t));
    ms[0]*=1-bare*.8;ms[2]=Math.max(ms[2],bare*200);
    if(mids>0)ms[1]*=1-mids; // no old road away from the new one
    for(let k=0;k<4;k++)msk[p+k]=Math.min(255,ms[k]);
}
fs.mkdirSync(`${TMP}/out`,{recursive:true});
writeTexture(`${TMP}/out/terrain_join_01.rgba.dds`,w,h,col);writeTexture(`${TMP}/out/terrain_join_01_mask.rgba.dds`,w,h,msk);

// --- the strip as part of the first location's outdoor model
const name='terrain_join_01',base=oa.surfaces.find(s=>s.name==='terrain_escape'),hard=oa.surfaces.find(s=>s.name==='terrain_escape_1');
for(const [s,n] of [[base,name],[hard,name+'_road']])oa.surfaces.push({...s,name:n,texture:`terrain\\${name}`,flags:0});
const m=oa.meshes[0],sGrass=m.surf.push(name)-1,sRoad=m.surf.push(name+'_road')-1,p0=m.p.n/3,t0=m.uv.n/2;
for(const [x,y,z] of pts){m.p.push(x,y,z);m.uv.push(...uv(x,z));}
let roads=0;
for(const t of faces){const c=t.reduce((s,i)=>[s[0]+pts[i][0]/3,s[1]+pts[i][2]/3],[0,0]),on=Math.abs(c[0]-road(c[1]))<5.2;roads+=on;for(const i of t){m.P.push(p0+i);m.T.push(t0+i);m.nr.push(...nr[i]);}m.S.push(on?sRoad:sGrass);m.sg.push(0);}
console.log('road faces',roads);

// --- write models
fs.rmSync(dest,{recursive:true,force:true});fs.cpSync(models(A,a),dest,{recursive:true});fs.cpSync(models(B,b),models(W,b),{recursive:true,force:true});
writeObject(`${dest}/${a}_sector_30.object`,oa);writeObject(`${models(W,b)}/${b}_sector_0.object`,ob);
for(const [l,off,second] of [[a,[0,0,0],false],[b,OFF,true]])for(const kind of ['collision','hom','som']){
    const file=`${models(W,l)}/${l}_${kind}.object`;if(!fs.existsSync(file))continue;const o=readObject(file);let gone=0,moved=0;
    for(const q of o.meshes){const seen=new Set();for(let f=0;f<q.S.n;f++){const ids=[0,1,2].map(k=>q.P.a[f*3+k]),z=ids.map(i=>q.p.a[i*3+2]+off[2]),x=ids.map(i=>q.p.a[i*3]+off[0]);
        const into=second?Math.min(...z)<Z1+60:Math.max(...z)>Z0-60,s=q.surf[q.S.a[f]];
        // Nothing may hide or block the passage: occluders near the strip and invisible walls over the road.
        const wall=/fake|kollision/.test(s)&&(second?Math.min(...z)<1120:Math.max(...z)>690)&&Math.min(...x)<200&&Math.max(...x)>-60;
        if((into&&kind!=='collision')||wall){q.S.a[f]=DEAD;gone++;continue;}
        for(const i of ids)seen.add(i);}
        for(const i of seen){const c=carry(q.p.a[i*3]+off[0],q.p.a[i*3+1]+off[1],q.p.a[i*3+2]+off[2],second);if(c[0]!==q.p.a[i*3]+off[0]||c[1]!==q.p.a[i*3+1]+off[1]){q.p.a[i*3]=c[0]-off[0];q.p.a[i*3+1]=c[1]-off[1];moved++;}}
    }
    o.meshes=o.meshes.filter(q=>q.S.done().some(s=>s!==DEAD));
    console.log(l,kind,'removed',gone,'moved points',moved,'meshes',o.meshes.length);
    if(o.meshes.length)writeObject(file,o);else fs.rmSync(file);
}
console.timeEnd('models');

// --- scene parts are plain text
// An object keeps its attached shapes and spawn data, which follow it.
const parse=p=>{const [head,...all]=fs.readFileSync(p,'latin1').replaceAll('\r\n','\n').split(/\n(?=\[object_\d+(?:_\w+)?\]\s*\n)/).map(s=>s.trimEnd()),own=new Map();
    for(const s of all){const [,n,sub]=s.match(/^\[object_(\d+)(_?)/);const l=own.get(+n)??[];if(sub)l.push(s);else l.unshift(s);own.set(+n,l);}
    return {head:[head],list:[...own].sort((x,y)=>x[0]-y[0]).map(e=>e[1].join('\n'))};};
const num=s=>s.split(',').map(Number),fix=v=>v.map(x=>x.toFixed(6)).join(', ');
const rename=s=>s.replace(/^(\s*(?:name|sector_back|sector_front)\s*=\s*)((?:sector|portal|light|glow|shape|sound|ps|fog|wallmark)[\w.-]*)$/gm,(_,k,n)=>`${k}gar_${n}`);
const place=(s,off,second)=>s.replace(/^(\s*(?:position|vertex_\d+|000006)\s*=\s*)(-?[\d.]+, -?[\d.]+, -?[\d.]+)\s*$/gm,(_,k,v)=>{const p=num(v).map((x,i)=>x+off[i]);return k+fix(carry(p[0],p[1],p[2],second));});
const field=(s,k)=>num(s.match(new RegExp(`^\\s*${k}\\s*=\\s*(.+)$`,'m'))[1]);
// One box around both locations.
const bounds=(p,q)=>{const e=[p,q].map(s=>{const c=field(s,'shape_matrix_c_0'),i=field(s,'shape_matrix_i_0')[0],j=field(s,'shape_matrix_j_0')[1],k=field(s,'shape_matrix_k_0')[2],o=field(s,'position');return [i,j,k].map((h,n)=>[o[n]+c[n]-h/2,o[n]+c[n]+h/2]);}),lo=e[0].map((v,n)=>Math.min(v[0],e[1][n][0])),hi=e[0].map((v,n)=>Math.max(v[1],e[1][n][1])),size=hi.map((v,n)=>v-lo[n]),c=hi.map((v,n)=>(v+lo[n])/2);console.log('level box',lo,hi);
    return p.replace(/^(\s*position\s*=).*$/m,'$1 0.000000, 0.000000, 0.000000').replace(/^(\s*shape_matrix_c_0\s*=).*$/m,`$1 ${fix(c)}`).replace(/^(\s*shape_matrix_i_0\s*=).*$/m,`$1 ${fix([size[0],0,0])}`).replace(/^(\s*shape_matrix_j_0\s*=).*$/m,`$1 ${fix([0,size[1],0])}`).replace(/^(\s*shape_matrix_k_0\s*=).*$/m,`$1 ${fix([0,0,size[2]])}`);};
const still=/levels\\l0\d_\w+\\l0\d_\w+_(?:sector_\d+|collision|hom|som)\s*$/m;
fs.rmSync(scene,{recursive:true,force:true});fs.mkdirSync(scene,{recursive:true});
for(const f of fs.readdirSync(`${A}/rawdata/levels/${a}`)){if(f==='ai_map.part'||!f.endsWith('.part'))continue;
    const one=parse(`${A}/rawdata/levels/${a}/${f}`),two=fs.existsSync(`${B}/rawdata/levels/${b}/${f}`)?parse(`${B}/rawdata/levels/${b}/${f}`):{list:[]};
    let list=one.list.map(s=>still.test(s)?s:place(s,[0,0,0],false)),more=two.list.map(s=>{
        if(f==='sector.part')return s;
        if(still.test(s))return s.replace(/^(\s*position\s*=\s*).+$/m,(_,k)=>k+fix(OFF));
        // Breakable things are numbered per location.
        return (/^(?:glow|light|ps|sound_src|fog_volume)/.test(f)?rename:t=>t)(place(s,OFF,true)).replace(/brkbl#(\d+)/g,(_,n)=>`brkbl#${+n+100}`);});
    if(f==='sector.part'){
        // Both locations are one open space, so they share the outdoor sector.
        const items=[];for(const s of more)for(const q of s.matchAll(/item_object_name_\d+\s*=\s*(.+)/g))items.push(q[1].trim());more=[];
        list=list.map(s=>{if(!/^\s*name\s*=\s*sector_0030\s*$/m.test(s))return s;let n=+s.match(/items_count\s*=\s*(\d+)/)[1];const add=items.map(q=>{const i=String(n++).padStart(4,'0');return `        item_mesh_name_${i}              = mesh\n        item_object_name_${i}            = ${q}`;});return s.replace(/^\s*items_count.*$/m,l=>add.join('\n')+'\n'+l.replace(/\d+\s*$/,n)).replace(/^(\s*default\s*=\s*)off/m,'$1on');});
        console.log('outdoor items',items.length);
    }
    if(f==='shape.part'){list=[bounds(list[0],more[0])];more=[];}
    const names=new Set(list.map(s=>s.match(/^\s*name\s*=\s*(.*)$/m)?.[1]));for(const s of more){const n=s.match(/^\s*name\s*=\s*(.*)$/m)?.[1];if(n&&names.has(n))console.log('same name',f,n);}
    const all=[...list,...more].map((s,i)=>s.replace(/^\[object_\d+/gm,`[object_${i}`));
    fs.writeFileSync(`${scene}/${f}`,[...one.head.map(s=>s.replace(/(objects_count\s*=\s*)\d+/,`$1${all.length}`)),...all].join('\n').replaceAll('\n','\r\n')+'\r\n','latin1');
    console.log(f,list.length,'+',more.length);
}
for(const f of fs.readdirSync(`${B}/rawdata/levels/${b}`))if(f.endsWith('.part')&&!fs.existsSync(`${scene}/${f}`)&&f!=='ai_map.part')console.log('only in second:',f);
fs.copyFileSync(`${A}/rawdata/levels/${a}.level`,`${W}/rawdata/levels/${a}.level`);
fs.cpSync(`${B}/gamedata/textures`,`${W}/gamedata/textures`,{recursive:true});
