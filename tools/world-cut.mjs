// Decides which part of every location stays in the one world. A location brings scenery that was
// only meant to be looked at from inside; beyond its own ground it would stand on its neighbours.
//   node tools/world-cut.mjs <unpacked locations> <world.json> <level folder> <work folder>
// For each location: <level folder>/<name>.cut for the engine, <work folder>/<name>.ground for the land.
import fs from 'node:fs';
import {spawn} from 'node:child_process';
import {fileURLToPath} from 'node:url';
export const CELL=4,X0=-1920,Z0=-1072,NX=1120,NZ=2464,KEEP=110; // 4480 x 9856 m
const [SRC,WORLD,OUT,TMP,ONE]=process.argv.slice(2);
const main=process.argv[1]===fileURLToPath(import.meta.url);
if(main){
const W=JSON.parse(fs.readFileSync(WORLD,'utf8')).locations,names=Object.keys(W);fs.mkdirSync(TMP,{recursive:true});
if(!ONE){
    // Whose ground is the nearest, and how far: two passes over the grid.
    const ground=JSON.parse(fs.readFileSync(WORLD.replace(/\.json$/,'.ground.json'),'utf8')),own=new Uint8Array(NX*NZ).fill(255),fx=new Int16Array(NX*NZ),fz=new Int16Array(NX*NZ),dist=new Float32Array(NX*NZ).fill(1e9);
    names.forEach((n,k)=>{const o=W[n].offset;for(const [x,z] of ground[n]){const i=Math.floor((x+o[0]-X0)/CELL),j=Math.floor((z+o[2]-Z0)/CELL),q=j*NX+i;own[q]=k;fx[q]=i;fz[q]=j;dist[q]=0;}});
    const see=(q,i,j,r)=>{if(own[r]===255)return;const d=Math.hypot(i-fx[r],j-fz[r])*CELL;if(d<dist[q]){dist[q]=d;own[q]=own[r];fx[q]=fx[r];fz[q]=fz[r];}};
    for(let turn=0;turn<2;turn++){
        for(let j=0;j<NZ;j++){for(let i=0;i<NX;i++){const q=j*NX+i;if(i)see(q,i,j,q-1);if(j){see(q,i,j,q-NX);if(i)see(q,i,j,q-NX-1);if(i+1<NX)see(q,i,j,q-NX+1);}}for(let i=NX-2;i>=0;i--)see(j*NX+i,i,j,j*NX+i+1);}
        for(let j=NZ-1;j>=0;j--){for(let i=NX-1;i>=0;i--){const q=j*NX+i;if(i+1<NX)see(q,i,j,q+1);if(j+1<NZ){see(q,i,j,q+NX);if(i)see(q,i,j,q+NX-1);if(i+1<NX)see(q,i,j,q+NX+1);}}for(let i=1;i<NX;i++)see(j*NX+i,i,j,j*NX+i-1);}
    }
    fs.writeFileSync(`${TMP}/own.bin`,own);fs.writeFileSync(`${TMP}/dist.bin`,Buffer.from(dist.buffer));
    const queue=[...names].sort((a,b)=>W[b].triangles-W[a].triangles),next=()=>new Promise(done=>{const n=queue.shift();if(!n)return done();const p=spawn(process.execPath,['--max-old-space-size=2500',process.argv[1],SRC,WORLD,OUT,TMP,n],{stdio:'inherit'});p.on('exit',c=>{if(c){console.log('failed',n);process.exitCode=1;}next().then(done);});});
    await Promise.all([next(),next(),next(),next()]);
}else{
    const n=ONE,me=names.indexOf(n),o=W[n].offset,dir=`${SRC}/${n}/gamedata/levels/${n}`;
    const own=fs.readFileSync(`${TMP}/own.bin`),db=fs.readFileSync(`${TMP}/dist.bin`),dist=new Float32Array(db.buffer,db.byteOffset,db.length/4);
    // Hills that stand across a road between locations go too, the land takes their place.
    const clear=fs.existsSync(`${TMP}/clear.bin`)?fs.readFileSync(`${TMP}/clear.bin`):null;
    const mine=(x,z)=>{const i=Math.floor((x-X0)/CELL),j=Math.floor((z-Z0)/CELL);if(i<0||j<0||i>=NX||j>=NZ)return false;const q=j*NX+i;return own[q]===me&&dist[q]<KEEP;};
    const chunks=(d,s=0,e=d.length)=>{const r=[];while(s+8<=e){const id=d.readUInt32LE(s)&0x7fffffff,k=d.readUInt32LE(s+4);r.push({id,s:s+8,e:s+8+k});s+=8+k;}return r;};
    const d=fs.readFileSync(`${dir}/level`),top=chunks(d),get=i=>top.find(c=>c.id===i),vis=chunks(d,get(3).s,get(3).e),count=vis.length;
    // --- vertex and index buffers: only their places in the file
    const f=fs.openSync(`${dir}/level.geom`),size=fs.fstatSync(f).size,at=(p,k)=>{const b=Buffer.allocUnsafe(k);fs.readSync(f,b,0,k,p);return b;},vb=[],ib=[],S=[4,8,12,16,4,4,4,8,4,4,8,4,4];
    for(let p=0;p<size;){const h=at(p,8),id=h.readUInt32LE(0)&0x7fffffff,k=h.readUInt32LE(4);let q=p+8;
        if(id===9){const c=at(q,4).readUInt32LE(0);q+=4;for(let i=0;i<c;i++){const b=at(q,528);let e=0,s=0;while(b.readUInt16LE(e)!==255){s=Math.max(s,b.readUInt16LE(e+2)+S[b[e+4]]);e+=8;}e+=8;const v=b.readUInt32LE(e);vb.push({p:q+e+4,s});q+=e+4+v*s;}}
        if(id===10){const c=at(q,4).readUInt32LE(0);q+=4;for(let i=0;i<c;i++){const v=at(q,4).readUInt32LE(0);ib.push(q+4);q+=4+v*2;}}
        p+=8+k;}
    // --- which visuals stay
    const cut=new Uint8Array(count),type=new Uint8Array(count),part=new Uint8Array(count),kids=[],box=i=>[0,1,2,3,4,5].map(k=>d.readFloatLE(vis[i].h+4+k*4)+o[k%3]);
    vis.forEach((v,i)=>{const c=chunks(d,v.s,v.e);v.c=c;v.h=c.find(e=>e.id===1).s;type[i]=d[v.h+1];const l=c.find(e=>e.id===10);if(l){const k=d.readUInt32LE(l.s);kids[i]=[...Array(k)].map((_,j)=>d.readUInt32LE(l.s+4+j*4));}});
    const away=new Set(),stays=i=>{const b=box(i),w=b[3]-b[0],h=b[5]-b[2];if(w<120&&h<120)return mine((b[0]+b[3])/2,(b[2]+b[5])/2);let s=0,t=0;for(let z=b[2]+2;z<b[5];z+=8)for(let x=b[0]+2;x<b[3];x+=8){t++;if(mine(x,z))s++;}return s/t>.35;};
    if(clear)vis.forEach((v,i)=>{if(type[i]===1)return;const b=box(i);if(b[3]-b[0]>150||b[5]-b[2]>150)return;let s=0,t=0;for(let j=Math.floor((b[2]-Z0)/CELL);j<=Math.floor((b[5]-Z0)/CELL);j++)for(let k=Math.floor((b[0]-X0)/CELL);k<=Math.floor((b[3]-X0)/CELL);k++){if(k<0||j<0||k>=NX||j>=NZ)continue;t++;if(clear[j*NX+k])s++;}if(s>=(type[i]===6||type[i]===7?1:3)||s===t)away.add(i);});
    // A tree and its far picture go together.
    vis.forEach((v,i)=>{if(type[i]===6){cut[i]=stays(i)?0:1;for(const k of kids[i]){part[k]=1;cut[k]=cut[i];}}});
    vis.forEach((v,i)=>{if(!part[i]&&type[i]!==6&&type[i]!==1)cut[i]=stays(i)?0:1;});
    vis.forEach((v,i)=>{if(away.has(i)&&!part[i]){cut[i]=1;for(const k of kids[i]??[])cut[k]=1;}});
    const roots=new Set(chunks(d,get(8).s,get(8).e).map(s=>d.readUInt32LE(chunks(d,s.s,s.e).find(c=>c.id===2).s)));
    for(let i=0;i<count;i++)if(type[i]===1&&!roots.has(i))cut[i]=kids[i].every(k=>cut[k])?1:0; // children have lower numbers
    // --- where the visuals that stay stand, on a 2 m grid
    const FX=NX*2,cover=new Uint8Array(FX*NZ*2),mark=(x,z)=>{const i=Math.floor((x-X0)/2),j=Math.floor((z-Z0)/2);if(i>=0&&j>=0&&i<FX&&j<NZ*2)cover[j*FX+i]=1;};
    const draw=(p,q,r,put)=>{ // every 2 m point inside of the triangle, and its corners
        for(const e of [p,q,r])mark(e[0],e[2]);const a=(q[0]-p[0])*(r[2]-p[2])-(r[0]-p[0])*(q[2]-p[2]);if(Math.abs(a)<1e-4)return;
        const x0=Math.max(0,Math.ceil((Math.min(p[0],q[0],r[0])-X0)/2-.5)),x1=Math.min(FX-1,Math.floor((Math.max(p[0],q[0],r[0])-X0)/2-.5)),z0=Math.max(0,Math.ceil((Math.min(p[2],q[2],r[2])-Z0)/2-.5)),z1=Math.min(NZ*2-1,Math.floor((Math.max(p[2],q[2],r[2])-Z0)/2-.5));
        for(let j=z0;j<=z1;j++)for(let i=x0;i<=x1;i++){const x=X0+i*2+1,z=Z0+j*2+1,k=((x-p[0])*(r[2]-p[2])-(r[0]-p[0])*(z-p[2]))/a,l=((q[0]-p[0])*(z-p[2])-(x-p[0])*(q[2]-p[2]))/a;if(k>=-1e-3&&l>=-1e-3&&k+l<=1.001)cover[j*FX+i]=1;}};
    let shown=0;
    for(let i=0;i<count;i++){if(cut[i]||type[i]===1||type[i]===6||type[i]===7||type[i]===11)continue;const c=vis[i].c.find(e=>e.id===21);if(!c)continue;shown++;
        const [V,vs,vn,I,is,ik]=[0,4,8,12,16,20].map(k=>d.readUInt32LE(c.s+k)),b=vb[V],v=at(b.p+vs*b.s,vn*b.s),t=at(ib[I]+is*2,ik*2),P=k=>[v.readFloatLE(k*b.s)+o[0],0,v.readFloatLE(k*b.s+8)+o[2]];
        for(let k=0;k+2<ik;k+=3)draw(P(t.readUInt16LE(k*2)),P(t.readUInt16LE(k*2+2)),P(t.readUInt16LE(k*2+4)));}
    fs.closeSync(f);
    // --- collision triangles: those that belong to something still visible
    const c=fs.readFileSync(`${dir}/level.cform`),nv=c.readUInt32LE(4),nt=c.readUInt32LE(8),vo=36,to=36+nv*12,bits=Buffer.alloc((nt+7)>>3),mats=JSON.parse(fs.readFileSync(`${TMP}/materials.json`,'utf8'));
    const step=(c.length-to)/nt;if(step!==16)throw Error(`triangle of ${step} bytes`);
    const y=new Float32Array(NX*NZ).fill(NaN),X=k=>c.readFloatLE(vo+k*12)+o[0],Y=k=>c.readFloatLE(vo+k*12+4)+o[1],Z=k=>c.readFloatLE(vo+k*12+8)+o[2];let gone=0,walls=0;
    for(let i=0;i<nt;i++){const q=to+i*16,a=c.readUInt32LE(q),b=c.readUInt32LE(q+4),e=c.readUInt32LE(q+8),m=mats[c.readUInt32LE(q+12)&0x3fff]??'';
        const ax=X(a),bx=X(b),ex=X(e),az=Z(a),bz=Z(b),ez=Z(e),cx=(ax+bx+ex)/3,cz=(az+bz+ez)/3,fi=Math.floor((cx-X0)/2),fj=Math.floor((cz-Z0)/2);
        const inside=mine(cx,cz),seen=fi>=0&&fj>=0&&fi<FX&&fj<NZ*2&&cover[fj*FX+fi];
        // Invisible walls ran around the places where people go.
        const wall=/fake$|invisible|kollision/.test(m);if(wall)walls++;
        if(!seen&&!inside||(!seen&&(dist[Math.floor(fj/2)*NX+Math.floor(fi/2)]>24||clear?.[Math.floor(fj/2)*NX+Math.floor(fi/2)]))||wall){bits[i>>3]|=1<<(i&7);gone++;continue;}
        if(!/earth|grass|dirt|sand|gravel|asphalt|asfalt|stone|water|mud|bolot|death/.test(m))continue;
        const det=(bx-ax)*(ez-az)-(ex-ax)*(bz-az);if(Math.abs(det)<1e-4)continue;const ay=Y(a),by=Y(b),ey=Y(e);
        const flat=Math.abs(det)/Math.hypot(det,(by-ay)*(ez-az)-(ey-ay)*(bz-az),(bx-ax)*(ey-ay)-(ex-ax)*(by-ay));if(flat<.3)continue;
        const x0=Math.max(0,Math.ceil((Math.min(ax,bx,ex)-X0)/CELL)),x1=Math.min(NX-1,Math.floor((Math.max(ax,bx,ex)-X0)/CELL)),z0=Math.max(0,Math.ceil((Math.min(az,bz,ez)-Z0)/CELL)),z1=Math.min(NZ-1,Math.floor((Math.max(az,bz,ez)-Z0)/CELL));
        for(let j=z0;j<=z1;j++)for(let k=x0;k<=x1;k++){const x=X0+k*CELL,z=Z0+j*CELL,u=((x-ax)*(ez-az)-(ex-ax)*(z-az))/det,w=((bx-ax)*(z-az)-(x-ax)*(bz-az))/det;if(u<-1e-3||w<-1e-3||u+w>1.001)continue;const h=ay+u*(by-ay)+w*(ey-ay),g=j*NX+k;if(!(y[g]>=h))y[g]=h;}
    }
    const vb8=Buffer.alloc((count+7)>>3);let vg=0;for(let i=0;i<count;i++)if(cut[i]){vb8[i>>3]|=1<<(i&7);vg++;}
    const h=Buffer.alloc(8);h.writeUInt32LE(count);h.writeUInt32LE(nt,4);fs.writeFileSync(`${OUT}/${n}.cut`,Buffer.concat([h,vb8,bits]));
    fs.writeFileSync(`${TMP}/${n}.ground`,Buffer.from(y.buffer));
    // Any part of the 4 m square hidden under something that stays.
    const solid=new Uint8Array(NX*NZ);for(let j=0;j<NZ*2;j++)for(let i=0;i<FX;i++)if(cover[j*FX+i])solid[(j>>1)*NX+(i>>1)]++;fs.writeFileSync(`${TMP}/${n}.solid`,solid);let known=0;for(const v of y)if(v===v)known++;
    console.log(n.padEnd(20),'visuals',count,'cut',vg,'triangles',nt,'cut',gone,'walls',walls,'ground cells',known);
}}
