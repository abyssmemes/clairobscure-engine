// Where the locations really have ground: a picture and something to stand on, no higher than the land would lie.
// A cliff or a crown far above does not count, nor does a tunnel far below: its top looks down.
// Where the scenery of a location falls away from the land by more than 1.5 m the land hides it.
//   node tools/world-cover.mjs <unpacked locations> <world.json> <level folder with .cut> <work folder>
// Corrects height.bin and known.bin below floors, writes cover.bin, 4 m squares: how many of the four 2 m points have both (low half byte), have a picture (high half byte), 8 = something to stand on, 128 = a good picture and nothing to stand on.
import fs from 'node:fs';
import {CELL,X0,Z0,NX,NZ} from './world-cut.mjs';
const [SRC,WORLD,CUT,TMP]=process.argv.slice(2),W=JSON.parse(fs.readFileSync(WORLD,'utf8')).locations,S=2,FX=NX*2,FZ=NZ*2,N=FX*FZ;
const raw=fs.readFileSync(`${TMP}/height.bin`),H=new Float32Array(raw.buffer,raw.byteOffset,raw.length/4),drawn=new Float32Array(N).fill(-1e9),firm=new Float32Array(N).fill(-1e9),side=new Int8Array(N),roof=new Uint8Array(N),votes=[0,0];
const chunks=(d,s=0,e=d.length)=>{const r=[];while(s+8<=e){const id=d.readUInt32LE(s)&0x7fffffff,k=d.readUInt32LE(s+4);r.push({id,s:s+8,e:s+8+k});s+=8+k;}return r;};
const land=(i,j)=>{const q=(j>>1)*NX+(i>>1),r=i>>1<NX-1?1:0,d=j>>1<NZ-1?NX:0,u=i&1?.75:.25,v=j&1?.75:.25;return (H[q]*(1-u)+H[q+r]*u)*(1-v)+(H[q+d]*(1-u)+H[q+d+r]*u)*v;};
const fill=(to,over,ax,ay,az,bx,by,bz,cx,cy,cz)=>{
    ax=(ax-X0)/S-.5;bx=(bx-X0)/S-.5;cx=(cx-X0)/S-.5;az=(az-Z0)/S-.5;bz=(bz-Z0)/S-.5;cz=(cz-Z0)/S-.5;
    const x0=Math.max(0,Math.ceil(Math.min(ax,bx,cx))),x1=Math.min(FX-1,Math.floor(Math.max(ax,bx,cx))),z0=Math.max(0,Math.ceil(Math.min(az,bz,cz))),z1=Math.min(FZ-1,Math.floor(Math.max(az,bz,cz)));if(x0>x1||z0>z1)return;
    const d=(bz-cz)*(ax-cx)+(cx-bx)*(az-cz);if(Math.abs(d)<1e-7)return;
    for(let z=z0;z<=z1;z++)for(let x=x0;x<=x1;x++){const i=z*FX+x;const u=((bz-cz)*(x-cx)+(cx-bx)*(z-cz))/d,v=((cz-az)*(x-cx)+(ax-cx)*(z-cz))/d;if(u<-1e-3||v<-1e-3||u+v>1.001)continue;const y=u*ay+v*by+(1-u-v)*cy,l=land(x,z);if(y<=l+over&&y>to[i]){to[i]=y;if(to===drawn){side[i]=d>0?1:-1;if(y>l-.3)votes[d>0?1:0]++;}}else if(to===drawn&&y>l+over&&y<=top(x,z)+1)roof[i]=1;}};
// highest corner of the square
const top=(x,z)=>{const q=(z>>1)*NX+(x>>1),a=x>>1<NX-1?1:0,b=z>>1<NZ-1?NX:0;return Math.max(H[q],H[q+a],H[q+b],H[q+a+b]);};
const STEP=[4,8,12,16,4,4,4,8,4,4,8,4,4];
for(const n of Object.keys(W)){
    const o=W[n].offset,dir=`${SRC}/${n}/gamedata/levels/${n}`,cut=fs.readFileSync(`${CUT}/${n}.cut`),count=cut.readUInt32LE(0),faces=8+((count+7)>>3),hid=i=>cut[8+(i>>3)]>>(i&7)&1;
    const d=fs.readFileSync(`${dir}/level`),t=chunks(d).find(c=>c.id===3),g=fs.readFileSync(`${dir}/level.geom`),vb=[],ib=[];
    for(const c of chunks(g)){let q=c.s;if(c.id===9){for(let k=g.readUInt32LE(q),i=(q+=4,0);i<k;i++){let e=q,s=0;while(g.readUInt16LE(e)!==255){s=Math.max(s,g.readUInt16LE(e+2)+STEP[g[e+4]]);e+=8;}e+=8;const v=g.readUInt32LE(e);vb.push({p:e+4,s});q=e+4+v*s;}}
        if(c.id===10){for(let k=g.readUInt32LE(q),i=(q+=4,0);i<k;i++){ib.push(q+4);q+=4+g.readUInt32LE(q)*2;}}}
    chunks(d,t.s,t.e).forEach((v,i)=>{if(hid(i))return;const c=chunks(d,v.s,v.e),type=d[c.find(e=>e.id===1).s+1],m=c.find(e=>e.id===21);if(!m||[1,6,7,11].includes(type))return;
        const [V,vs,,I,is,ik]=[0,4,8,12,16,20].map(k=>d.readUInt32LE(m.s+k)),b=vb[V],P=ib[I]+is*2,at=k=>b.p+(vs+g.readUInt16LE(P+k*2))*b.s;
        for(let k=0;k+2<ik;k+=3){const p=at(k),q=at(k+1),r=at(k+2);fill(drawn,1,g.readFloatLE(p)+o[0],g.readFloatLE(p+4)+o[1],g.readFloatLE(p+8)+o[2],g.readFloatLE(q)+o[0],g.readFloatLE(q+4)+o[1],g.readFloatLE(q+8)+o[2],g.readFloatLE(r)+o[0],g.readFloatLE(r+4)+o[1],g.readFloatLE(r+8)+o[2]);}});
    const c=fs.readFileSync(`${dir}/level.cform`),nv=c.readUInt32LE(4),nt=c.readUInt32LE(8),V=new Float32Array(c.buffer.slice(c.byteOffset+36,c.byteOffset+36+nv*12)),T=new Uint32Array(c.buffer.slice(c.byteOffset+36+nv*12,c.byteOffset+36+nv*12+nt*16));
    for(let k=0;k<nt;k++){if(cut[faces+(k>>3)]>>(k&7)&1)continue;const p=T[k*4]*3,q=T[k*4+1]*3,r=T[k*4+2]*3;fill(firm,1.5,V[p]+o[0],V[p+1]+o[1],V[p+2]+o[2],V[q]+o[0],V[q+1]+o[1],V[q+2]+o[2],V[r]+o[0],V[r+1]+o[1],V[r+2]+o[2]);}
}
const up=votes[1]>votes[0]?1:-1;console.log('sides',votes);
const out=new Uint8Array(NX*NZ),may=new Uint8Array(NX*NZ),seen=new Uint8Array(NX*NZ),old=fs.readFileSync(`${TMP}/solid.bin`),known=fs.readFileSync(`${TMP}/known.bin`);let open=0;
// Between a yard and a roof the ceilings of the house come first, they are no hole. Only what lies below the yard is a tunnel.
const low=(q,r)=>{const x=r%NX<NX-1?1:0,z=r+NX<NX*NZ?NX:0;return drawn[q]<Math.min(H[r],H[r+x],H[r+z],H[r+z+x])-2;};
for(let j=0;j<FZ;j++)for(let i=0;i<FX;i++){const q=j*FX+i,r=(j>>1)*NX+(i>>1);const deep=land(i,j)-drawn[q];if(land(i,j)-firm[q]<2.5)out[r]|=8;// the edge of a roof sticks out over the yard
    if(deep>2.5&&side[q]!==up&&low(q,r)||deep>1e8){if(roof[q])out[r]+=16;continue;}out[r]+=16;if(deep<1.5&&side[q]===up)seen[r]++;if(Math.abs(drawn[q]-firm[q])<2&&deep<4){may[r]++;if(deep<1.5)out[r]++;};}
// Single squares follow those around them, or the edge looks like a patchwork.
for(let turn=0;turn<4;turn++){const was=out.map(v=>(v&7)>=4?1:0);for(let j=3;j<NZ-3;j++)for(let i=3;i<NX-3;i++){const q=j*NX+i;if(known[q]||may[q]<4)continue;let n=0;for(let b=-3;b<=3;b++)for(let a=-3;a<=3;a++)n+=was[q+b*NX+a];out[q]=out[q]&~7|(n>=25?4:0);}}
// A narrow strip between two pieces of its own ground is a slope of the location, a bank of concrete for one.
{const was=out.map(v=>(v&7)>=4?1:0);for(let j=3;j<NZ-3;j++)for(let i=3;i<NX-3;i++){const q=j*NX+i;if(may[q]<4||was[q])continue;if([1,NX].some(s=>was[q-s]&&(was[q+s]||was[q+2*s])||was[q-2*s]&&was[q+s]))out[q]=out[q]&~7|4;}}
for(let q=0;q<out.length;q++)if(!known[q]&&old[q]>=4&&(out[q]&7)<4)open++;
// A wooden or concrete floor is no ground, and the land stuck out of it like a tent. Such corners belong to the house.
let floors=0;for(let turn=0;turn<6;turn++){const add=[];for(let j=1;j<NZ-1;j++)for(let i=1;i<NX-1;i++){const q=j*NX+i;if(known[q]||[q,q-1,q-NX,q-NX-1].some(r=>(out[r]&7)<4))continue;const near=[1,-1,NX,-NX,NX+1,NX-1,1-NX,-1-NX].map(e=>q+e).filter(r=>known[r]);if(near.length>=5)add.push([q,Math.min(...near.map(r=>H[r]))]);}
    for(const [q,y] of add){known[q]=1;H[q]=Math.min(H[q],y);floors++;}if(!add.length)break;}
// The height of a house is that of its roof, and the land climbed to it through the rooms. Where such a corner has a floor of
// the location under all of it, the floor is the ground: small islands inside of a location and corners at the foot of a wall.
// A cliff where two locations meet keeps its slope. The two halves of the power plant are one yard.
let rooms=0,level=0;{const names=Object.keys(W),own=fs.readFileSync(`${TMP}/own.bin`).map(o=>names[o]==='l12_stancia_2'?names.indexOf('l12_stancia'):o),inside=q=>{let o=-1;for(let b=-3;b<=3;b++)for(let a=-3;a<=3;a++){const r=q+b*NX+a;if(!known[r])continue;if(o<0)o=own[r];else if(o!==own[r])return false;}return o>=0;};const flat=new Uint8Array(out.length);const walls=r=>{const p=((r/NX|0)*FX+r%NX)*2;return [p,p+1,p+FX,p+FX+1].every(e=>roof[e]||drawn[e]>-1e8);};const floors1=r=>{const p=((r/NX|0)*FX+r%NX)*2;return [p,p+1,p+FX,p+FX+1].filter(e=>firm[e]>-1e8).length>1;};const deep=new Uint8Array(out.length),floor=new Float32Array(out.length);for(let j=0;j<FZ;j++)for(let i=0;i<FX;i++){const q=j*FX+i,r=(j>>1)*NX+(i>>1);if(drawn[q]>-1e8&&side[q]===up&&Math.abs(drawn[q]-firm[q])<2){deep[r]++;floor[r]+=drawn[q];}}
    const ring=[1,-1,NX,-NX,NX+1,NX-1,1-NX,-1-NX],steps=[1,-1,NX,-NX],take=(q,y)=>{known[q]=1;H[q]=y;rooms++;};
    for(let turn=0;turn<4;turn++){const mark=new Uint8Array(out.length);for(let j=3;j<NZ-3;j++)for(let i=3;i<NX-3;i++){const q=j*NX+i;if(known[q]||mark[q])continue;const g=[q];mark[q]=1;for(let k=0;k<g.length;k++)for(const e of ring){const r=g[k]+e;if(r>0&&r<out.length&&!known[r]&&!mark[r]){mark[r]=1;g.push(r);}}
        const steep=r=>steps.some(e=>known[r+e]&&Math.abs(H[r+e]-H[r])>2.5);if(g.length<=60&&g.every(inside)&&g.filter(r=>out[r]>=48&&floors1(r)).length>g.length*.7&&g.some(steep)){for(const r of g)if(out[r]>=48&&floors1(r))take(r,Math.min(H[r],...ring.map(e=>r+e).filter(e=>known[e]).map(e=>H[e])));continue;}
        for(const r of g.filter(r=>deep[r]>=3&&(out[r]&7)<4&&inside(r)&&floor[r]/deep[r]<H[r]-2.5&&steep(r)))take(r,floor[r]/deep[r]);
}}
    // Between the roof of a solid block and the yard at its foot the land stays, flat like the yard, and goes one square under the block.
    for(let turn=0;turn<4;turn++){const add=[];for(let j=3;j<NZ-3;j++)for(let i=3;i<NX-3;i++){const q=j*NX+i;if(known[q]||flat[q]||!walls(q)||!inside(q))continue;const y=steps.map(e=>q+e).filter(e=>known[e]||flat[e]).map(e=>H[e]);
            if(y.length>1&&Math.max(...y)>H[q]+2.5&&Math.min(...y)<H[q]-2.5)add.push([q,Math.min(...y)]);}
        for(const [q,y] of add){H[q]=y;flat[q]=1;level++;}if(!add.length)break;}
    {const under=[];for(let q=NX;q<out.length-NX;q++)if(flat[q])for(const e of ring){const r=q+e;if(known[r]&&H[r]>H[q]+2.5&&walls(r))under.push([r,H[q]]);}for(const [r,y] of under)H[r]=Math.min(H[r],y);}
}console.log('corners inside of houses',rooms,'laid flat at walls',level);
// Inside of a location the land takes its height from the picture. The next run then sees it lying right.
let laid=0;{const add=[];for(let j=3;j<NZ-3;j++)for(let i=3;i<NX-3;i++){const q=j*NX+i;if(known[q])continue;const p=[0,1,FX,FX+1].map(e=>(j*2-1)*FX+i*2-1+e);if(!p.every(e=>side[e]===up))continue;const y=p.reduce((s,e)=>s+drawn[e]/4,0),d=Math.abs(y-H[q]);if(d<.4||d>4)continue;let n=0;for(let b=-2;b<=2;b++)for(let a=-2;a<=2;a++)n+=known[q+b*NX+a]?1:0;if(n>=10)add.push([q,y]);}
    for(const [q,y] of add)H[q]=y;laid=add.length;}console.log('corners laid on the picture',laid);
// The location has the picture but nothing to stand on: only that is missing.
let unseen=0;for(let q=0;q<out.length;q++)if(seen[q]>=4&&(out[q]&15)<4){out[q]|=128;unseen++;}console.log('squares with a picture and no floor',unseen);
fs.writeFileSync(`${TMP}/height.bin`,Buffer.from(H.buffer,H.byteOffset,H.byteLength));fs.writeFileSync(`${TMP}/known.bin`,known);for(const n of ['height','known'])fs.copyFileSync(`${TMP}/${n}.bin`,`${TMP}/${n}.cover.bin`);
fs.writeFileSync(`${TMP}/cover.bin`,out);fs.writeFileSync(`${TMP}/cover.cover.bin`,out);console.log('squares where only something above was taken for ground',open,'corners below floors',floors);
