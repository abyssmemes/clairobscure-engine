// Open edges of the ground of the locations: there it ends in the air and the sky is seen under it.
// The land climbs to them as a slope, and world-tiles.mjs hangs earth into the cracks that are left.
// Roofs and tops of rocks at the border do not pull the land up.
//   node tools/world-rims.mjs <unpacked locations> <world.json> <level folder with .cut> <work folder> [land.json]
// land.json holds the rules and the strokes of the author, see world-land.mjs. height.auto.bin is the land without the strokes.
// Reads height.cover.bin, known.cover.bin and cover.cover.bin of world-cover.mjs, writes height.bin, known.bin, cover.bin and
// rims.bin: x0 y0 z0 x1 y1 z1 as floats, places of the world.
import fs from 'node:fs';
import {CELL,X0,Z0,NX,NZ} from './world-cut.mjs';
const [SRC,WORLD,CUT,TMP,RULES]=process.argv.slice(2),rule={slope:.5,high:14,strokes:[],...(RULES&&fs.existsSync(RULES)?JSON.parse(fs.readFileSync(RULES,'utf8')):{})},W=JSON.parse(fs.readFileSync(WORLD,'utf8')).locations;
const raw=fs.readFileSync(`${TMP}/height.cover.bin`),H=new Float32Array(raw.buffer,raw.byteOffset,raw.length/4),known=fs.readFileSync(`${TMP}/known.cover.bin`),cover=fs.readFileSync(`${TMP}/cover.cover.bin`),water=fs.readFileSync(`${TMP}/water.bin`);
const rr=fs.readFileSync(`${TMP}/road.bin`),road=new Float32Array(rr.buffer,rr.byteOffset,rr.length/4),N=NX*NZ,RING=[1,-1,NX,-NX,NX+1,NX-1,1-NX,-1-NX];
// Every triangle of the ground that is left of the locations, over the corners of the squares: corner, height, material
const each=f=>{for(const n of Object.keys(W)){const file=`${SRC}/${n}/gamedata/levels/${n}/level.cform`;if(n.startsWith('land_')||!fs.existsSync(`${CUT}/${n}.cut`)||!fs.existsSync(file))continue;
    const cut=fs.readFileSync(`${CUT}/${n}.cut`),gone=cut.subarray(8+((cut.readUInt32LE(0)+7)>>3)),b=fs.readFileSync(file),nv=b.readUInt32LE(4),nt=b.readUInt32LE(8),V=new Float32Array(b.buffer.slice(b.byteOffset+36,b.byteOffset+36+nv*12)),T=new Uint32Array(b.buffer.slice(b.byteOffset+36+nv*12,b.byteOffset+36+nv*12+nt*16)),o=W[n].offset,X=k=>(V[k]+o[0]-X0)/CELL,Z=k=>(V[k+2]+o[2]-Z0)/CELL;
    for(let t=0;t<nt;t++){if(gone[t>>3]>>(t&7)&1)continue;const m=T[t*4+3]&0x3fff;const a=T[t*4]*3,q=T[t*4+1]*3,r=T[t*4+2]*3,ax=X(a),az=Z(a),qx=X(q),qz=Z(q),rx=X(r),rz=Z(r),D=(qz-rz)*(ax-rx)+(rx-qx)*(az-rz);if(Math.abs(D)<1e-7)continue;
        for(let z=Math.max(0,Math.ceil(Math.min(az,qz,rz))),z1=Math.min(NZ-1,Math.floor(Math.max(az,qz,rz)));z<=z1;z++)for(let x=Math.max(0,Math.ceil(Math.min(ax,qx,rx))),x1=Math.min(NX-1,Math.floor(Math.max(ax,qx,rx)));x<=x1;x++){const u=((qz-rz)*(x-rx)+(rx-qx)*(z-rz))/D,w=((rz-az)*(x-rx)+(ax-rx)*(z-rz))/D;if(u<-1e-3||w<-1e-3||u+w>1.001)continue;f(z*NX+x,u*V[a+1]+w*V[q+1]+(1-u-w)*V[r+1]+o[1],m);}}}};
// Corners whose height really is earth, grass or sand of a location. The others are roofs, floors and walls; roofs are of asphalt.
const SOIL=new Set([7,8,10,15,16,93,94]),soil=new Uint8Array(N);each((q,y,m)=>{if(SOIL.has(m)&&Math.abs(y-H[q])<1.2)soil[q]=1;});
// Beside the land a corner may keep the height of ground that lies under a hill of another location or was cut away.
// It takes the upper ground, the one that is seen. Near the roads nothing moves: there are tunnels and passages.
{const up=new Float32Array(N).fill(-1e9),near=new Uint8Array(N),b=fs.readFileSync(`${TMP}/road.bin`),way=new Float32Array(b.buffer,b.byteOffset,b.length/4);
    each((q,y,m)=>{if(SOIL.has(m)&&y>up[q])up[q]=y;if(Math.abs(y-H[q])<1.5)near[q]=1;});let n=0;const moved=[];
    for(let q=NX*3;q<N-NX*3;q++){if(!known[q]||way[q]<10||up[q]<-1e8||Math.abs(up[q]-H[q])<1.5||Math.abs(up[q]-H[q])>40||(near[q]&&up[q]<H[q]))continue;
        let by=false;for(let b=-2;b<=2&&!by;b++)for(let a=-2;a<=2;a++)if((cover[q+b*NX+a]&7)<4){by=true;break;}if(!by)continue;moved.push([q%NX*CELL+X0,(q/NX|0)*CELL+Z0,H[q],up[q]]);H[q]=up[q];soil[q]=1;n++;}
    console.log('corners put on the ground that is seen',n);if(process.env.MOVED)fs.writeFileSync(process.env.MOVED,JSON.stringify(moved));}
// The ground without everything narrower than r squares both ways: poles, single corners, long thin tops
const flat=(A,r)=>{let a=A;for(const f of [Math.min,Math.max])for(const e of [1,NX]){const b=new Float32Array(N);for(let q=0;q<N;q++){let v=a[q];for(let k=1;k<=r;k++){const l=q-k*e,h=q+k*e;if(l>=0)v=f(v,a[l]);if(h<N)v=f(v,a[h]);}b[q]=v;}a=b;}return a;};
// --- roofs and tops of rocks: small islands high above the ground next to them, at the border of the land
{
    const seen=new Uint8Array(N),level=flat(H,3),gone=[],open=q=>!known[q]&&(cover[q]&7)<4;let islands=0;
    for(let q0=NX*3;q0<N-NX*3;q0++){if(!known[q0]||seen[q0])continue;const g=[q0];seen[q0]=1;
        for(let k=0;k<g.length;k++)for(const e of [1,-1,NX,-NX]){const r=g[k]+e;if(r>=NX*3&&r<N-NX*3&&known[r]&&!seen[r]&&Math.abs(H[r]-H[g[k]])<3.2){seen[r]=1;g.push(r);}}
        let ground=0;for(const q of g)ground+=soil[q];if(g.length>400&&ground>g.length*.3)continue;let border=false,low=0,up=0;const mine=new Set(g);
        for(const q of g){if(!border)for(let b=-2;b<=2&&!border;b++)for(let a=-2;a<=2;a++)if(open(q+b*NX+a)){border=true;break;}
            for(let b=-4;b<=4;b++)for(let a=-4;a<=4;a++){const r=q+b*NX+a;if(r<0||r>=N||!known[r]||mine.has(r))continue;if(H[r]<H[q]-3)low++;else up++;}}
        if(border&&low>up*2&&low>5){for(const q of g)gone.push(q);islands++;}}
    // what sticks out of its surroundings beside the land, a pole or the corner of a roof
    {const was=new Set(gone);for(let q=NX*3;q<N-NX*3;q++){if(!known[q]||was.has(q)||H[q]-level[q]<(soil[q]?5:2.5))continue;let by=false;for(let b=-3;b<=3&&!by;b++)for(let a=-3;a<=3;a++)if(!known[q+b*NX+a]){by=true;break;}if(by)gone.push(q);}}
    const free=new Uint8Array(N);for(const q of gone){known[q]=0;for(let b=-9;b<=9;b++)for(let a=-9;a<=9;a++){const r=q+b*NX+a;if(r>=NX&&r<N-NX&&a*a+b*b<=81)free[r]=1;}}
    for(let q=0;q<N;q++)if(known[q]||water[q]||road[q]<9)free[q]=0;const list=[];for(let q=0;q<N;q++)if(free[q])list.push(q);for(const q of gone)if(!known[q])if(!free[q]){free[q]=1;list.push(q);}
    // first the height of the nearest place that keeps its own, then calm
    {let wave=list.filter(q=>true),left=new Set(wave);while(left.size){const now=[];for(const q of left){let s=0,n=0;for(const e of RING)if(!left.has(q+e)){s+=H[q+e];n++;}if(n)now.push([q,s/n]);}if(!now.length)break;for(const [q,y] of now){H[q]=y;left.delete(q);}}}
    for(let turn=0;turn<300;turn++)for(const q of list)H[q]+=((H[q-1]+H[q+1]+H[q-NX]+H[q+NX])/4-H[q])*1.4;
    console.log('islands of roofs and rocks',islands,'corners',gone.length,'laid anew',list.length);
}
const chunks=(d,s=0,e=d.length)=>{const r=[];while(s+8<=e){const id=d.readUInt32LE(s)&0x7fffffff,k=d.readUInt32LE(s+4);r.push({id,s:s+8,e:s+8+k});s+=8+k;}return r;};
// Squares not further than three from the land.
const close=new Uint8Array(NX*NZ);for(let j=3;j<NZ-3;j++)for(let i=3;i<NX-3;i++){const q=j*NX+i;if(!known[q]&&(cover[q]&7)<4)for(let b=-3;b<=3;b++)for(let a=-3;a<=3;a++)close[q+b*NX+a]=1;}
const cell=(x,z)=>{const i=Math.floor((x-X0)/CELL),j=Math.floor((z-Z0)/CELL);return i<0||j<0||i>=NX-1||j>=NZ-1?-1:j*NX+i;};
const land=(x,z)=>{const q=cell(x,z);if(q<0)return NaN;const u=(x-X0)/CELL-q%NX,v=(z-Z0)/CELL-(q/NX|0);return (H[q]*(1-u)+H[q+1]*u)*(1-v)+(H[q+NX]*(1-u)+H[q+NX+1]*u)*v;};
const GROUND=/(^|,|\/)(terrain|levels)\\|\\(grnd|ground|terrain|asph|asf|road|trava|zeml|sand|gravel|dirt|earth)/i;
const STEP=[4,8,12,16,4,4,4,8,4,4,8,4,4],all=[],top4=new Float32Array(N).fill(-1e9),seen=new Float32Array(N).fill(-1e9); // ground of the locations at the corners
for(const n of Object.keys(W)){if(n.startsWith('land_'))continue;
    const o=W[n].offset,dir=`${SRC}/${n}/gamedata/levels/${n}`;if(!fs.existsSync(`${CUT}/${n}.cut`))continue;const cut=fs.readFileSync(`${CUT}/${n}.cut`),hid=i=>cut[8+(i>>3)]>>(i&7)&1;
    const d=fs.readFileSync(`${dir}/level`),top=chunks(d),t=top.find(c=>c.id===3),g=fs.readFileSync(`${dir}/level.geom`),vb=[],ib=[],sh=[];
    {const s=top.find(c=>c.id===2);let p=s.s+4;for(let i=0,k=d.readUInt32LE(s.s);i<k;i++){const e=d.indexOf(0,p);sh.push(d.toString('latin1',p,e));p=e+1;}}
    for(const c of chunks(g)){let q=c.s;if(c.id===9){for(let k=g.readUInt32LE(q),i=(q+=4,0);i<k;i++){let e=q,s=0;while(g.readUInt16LE(e)!==255){s=Math.max(s,g.readUInt16LE(e+2)+STEP[g[e+4]]);e+=8;}e+=8;const v=g.readUInt32LE(e);vb.push({p:e+4,s});q=e+4+v*s;}}
        if(c.id===10){for(let k=g.readUInt32LE(q),i=(q+=4,0);i<k;i++){ib.push(q+4);q+=4+g.readUInt32LE(q)*2;}}}
    const edges=new Map(),walls=new Set(); // walls: places where a rock or a house comes down, half a metre each
    chunks(d,t.s,t.e).forEach((v,i)=>{if(hid(i))return;const c=chunks(d,v.s,v.e),h=c.find(e=>e.id===1).s,type=d[h+1],name=sh[d.readUInt16LE(h+2)]??'',m=c.find(e=>e.id===21);if(!m||[1,6,7,11].includes(type))return;const soil=GROUND.test(name);
        // a model with levels of detail keeps them all in one list, the first one is the full model
        const sw=c.find(e=>e.id===6),[V,vs,,I,is,all0]=[0,4,8,12,16,20].map(k=>d.readUInt32LE(m.s+k)),ik=sw?d.readUInt16LE(sw.s+24)*3:all0,b=vb[V],P=ib[I]+(is+(sw?d.readUInt32LE(sw.s+20):0))*2,at=k=>{const p=b.p+(vs+g.readUInt16LE(P+k*2))*b.s;return [g.readFloatLE(p)+o[0],g.readFloatLE(p+4)+o[1],g.readFloatLE(p+8)+o[2]];};
        for(let k=0;k+2<ik;k+=3){const T=[at(k),at(k+1),at(k+2)],q=cell(T[0][0],T[0][2]);if(q<0||!close[q])continue;
            const a=[0,1,2].map(e=>T[1][e]-T[0][e]),f=[0,1,2].map(e=>T[2][e]-T[0][e]),nx=a[1]*f[2]-a[2]*f[1],ny=a[2]*f[0]-a[0]*f[2],nz=a[0]*f[1]-a[1]*f[0];if(Math.abs(ny)<.5*Math.hypot(nx,ny,nz)){const lo=Math.min(T[0][1],T[1][1],T[2][1]),hi=Math.max(T[0][1],T[1][1],T[2][1]);if(hi-lo<1)continue;
                for(const [x,y] of [[0,1],[1,2],[2,0]]){const w=Math.min(60,Math.ceil(Math.hypot(T[y][0]-T[x][0],T[y][2]-T[x][2])*2)+1);for(let e=0;e<=w;e++){const u=e/w,p=[0,1,2].map(a=>T[x][a]+(T[y][a]-T[x][a])*u);if(p[1]>lo+.7)walls.add(`${Math.round(p[0]*2)},${Math.round(p[2]*2)},${Math.round(p[1])}`);}}continue;}
            if(!soil)continue;
            // the ground at the corners of the squares
            {const X=T.map(p=>(p[0]-X0)/CELL),Z=T.map(p=>(p[2]-Z0)/CELL),D=(Z[1]-Z[2])*(X[0]-X[2])+(X[2]-X[1])*(Z[0]-Z[2]);if(Math.abs(D)>1e-7)for(let z=Math.max(0,Math.ceil(Math.min(...Z)));z<=Math.min(NZ-1,Math.floor(Math.max(...Z)));z++)for(let x=Math.max(0,Math.ceil(Math.min(...X)));x<=Math.min(NX-1,Math.floor(Math.max(...X)));x++){const u=((Z[1]-Z[2])*(x-X[2])+(X[2]-X[1])*(z-Z[2]))/D,w=((Z[2]-Z[0])*(x-X[2])+(X[0]-X[2])*(z-Z[2]))/D;if(u<-1e-3||w<-1e-3||u+w>1.001)continue;const y=u*T[0][1]+w*T[1][1]+(1-u-w)*T[2][1],c=z*NX+x;if(y>top4[c]&&y<H[c]+16)top4[c]=y;if(y>seen[c]&&y<H[c]+40&&name.includes('terrain\\terrain_'))seen[c]=y;}}
            const K=T.map(p=>p.map(e=>Math.round(e*50)).join());
            for(const [x,y] of [[0,1],[1,2],[2,0]]){if(K[x]===K[y])continue;const key=K[x]<K[y]?K[x]+'|'+K[y]:K[y]+'|'+K[x],was=edges.get(key);if(was)was.n++;else edges.set(key,{n:1,p:T[x],q:T[y],name});}}});
    let count=0;for(const e of edges.values()){if(e.n>1)continue;const x=(e.p[0]+e.q[0])/2,y=(e.p[1]+e.q[1])/2,z=(e.p[2]+e.q[2])/2;
        let held=false;const a0=Math.round(x*2),b0=Math.round(z*2),c0=Math.round(y);for(let b=-1;b<=1&&!held;b++)for(let a=-1;a<=1&&!held;a++)for(let c=-1;c<=1;c++)if(walls.has(`${a0+a},${b0+b},${c0+c}`)){held=true;break;}
        if(held)continue;all.push(e);count++;}
    console.log(n,'open edges',count);
}
// --- the land climbs to the open edges
// a hill whose picture is left while its firm ground is cut away: the land takes the place under the picture
{const firm=new Uint8Array(N);each((q,y)=>{if(Math.abs(y-seen[q])<1.5)firm[q]=1;});let n=0;for(let q=0;q<N;q++)if(known[q]&&close[q]&&!water[q]&&road[q]>=10&&seen[q]>H[q]+1.5&&!firm[q]){known[q]=0;H[q]=seen[q]-.35;n++;}console.log('corners under a picture without ground',n);}
const lift=new Float32Array(N).fill(-1e9);let under=0;
for(let q=0;q<N;q++)if(!known[q]&&!water[q]&&close[q]&&top4[q]>H[q]&&top4[q]<H[q]+rule.high)lift[q]=top4[q]-.35;
for(const e of all){const l=Math.hypot(e.q[0]-e.p[0],e.q[2]-e.p[2]),n=Math.max(1,Math.ceil(l/3));for(let k=0;k<=n;k++){const u=k/n,x=e.p[0]+(e.q[0]-e.p[0])*u,y=e.p[1]+(e.q[1]-e.p[1])*u,z=e.p[2]+(e.q[2]-e.p[2])*u,h=y-land(x,z);if(!(h>-.1&&h<rule.high))continue;
    const R=Math.ceil((h/rule.slope+6)/CELL),ci=Math.round((x-X0)/CELL),cj=Math.round((z-Z0)/CELL);for(let j=Math.max(1,cj-R);j<=Math.min(NZ-2,cj+R);j++)for(let i=Math.max(1,ci-R);i<=Math.min(NX-2,ci+R);i++){const q=j*NX+i;if(known[q]||water[q]||top4[q]>-1e8)continue;const d=Math.hypot(X0+i*CELL-x,Z0+j*CELL-z),t=y-.12-Math.max(0,d-4)*rule.slope;if(t>lift[q])lift[q]=t;}}}
// a single corner of a slab or a step of a stair is no edge to climb to
{const A=new Float32Array(N);for(let q=0;q<N;q++)A[q]=known[q]?H[q]:Math.max(H[q],lift[q]);const F=flat(A,2);for(let q=0;q<N;q++)if(!known[q]&&lift[q]>F[q]+1.2)lift[q]=F[q]+1.2;}
// a road keeps its way between the slopes
for(let q=0;q<N;q++)if(lift[q]>-1e8){const t=Math.min(lift[q],H[q]+Math.max(0,road[q]-5)*.75);if(t>H[q]){H[q]=t;under++;}}
{const F=flat(H,1);let n=0;for(let q=0;q<N;q++)if(!known[q]&&!water[q]&&H[q]>F[q]+1.5){H[q]=F[q]+1.5;n++;}console.log('spikes taken down',n);}
console.log('corners raised to the edges',under);
fs.writeFileSync(`${TMP}/height.auto.bin`,Buffer.from(H.buffer,H.byteOffset,H.byteLength));
// --- the hand of the author, one stroke over another. GammaLand.h shows the same in the editor
for(const [kind,x,z,r,v] of rule.strokes){const i0=Math.max(1,Math.ceil((x-r-X0)/CELL)),i1=Math.min(NX-2,Math.floor((x+r-X0)/CELL)),j0=Math.max(1,Math.ceil((z-r-Z0)/CELL)),j1=Math.min(NZ-2,Math.floor((z+r-Z0)/CELL)),put=[];
    for(let j=j0;j<=j1;j++)for(let i=i0;i<=i1;i++){const q=j*NX+i,d=Math.hypot(X0+i*CELL-x,Z0+j*CELL-z)/r;if(d>=1||known[q])continue;const t=1-d,w=t*t*(3-2*t);put.push([q,kind==='raise'?H[q]+v*w:kind==='flat'?H[q]+(v-H[q])*Math.min(1,w*2):H[q]+((H[q-1]+H[q+1]+H[q-NX]+H[q+NX])/4-H[q])*w]);}
    for(const [q,y] of put)H[q]=y;}
// --- a square is marked as ground of a location, but there is none any more: the land is drawn there
{const floor=new Uint8Array(N);each((q,y)=>{if(y>H[q]-1.5&&y<H[q]+4)floor[q]=1;});let n=0;for(let q=NX;q<N-NX-1;q++){if((cover[q]&7)<4)continue;const c=[q,q+1,q+NX,q+NX+1];if(c.some(e=>known[e])||c.every(e=>floor[e]))continue;cover[q]&=~7;n++;}console.log('squares given to the land',n);}
fs.writeFileSync(`${TMP}/cover.bin`,cover);
fs.writeFileSync(`${TMP}/height.bin`,Buffer.from(H.buffer,H.byteOffset,H.byteLength));fs.writeFileSync(`${TMP}/known.bin`,known);
// --- what still hangs in the air
const out=[],by=new Map();for(const e of all){const x=(e.p[0]+e.q[0])/2,z=(e.p[2]+e.q[2])/2,h=(e.p[1]+e.q[1])/2-land(x,z);// higher edges stay open: a flat wall of many metres looks worse than the gap, the author closes them with the brush
    if(!(h>-.8&&h<4))continue;out.push(...e.p,...e.q);const k=e.name.split('/')[1]?.split(',')[0]??e.name;by.set(k,(by.get(k)||0)+1);}
fs.writeFileSync(`${TMP}/rims.bin`,Buffer.from(new Float32Array(out).buffer));
console.log('edges',out.length/6);for(const [k,v] of [...by].sort((a,b)=>b[1]-a[1]).slice(0,60))console.log(v,k);
