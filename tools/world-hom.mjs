// The game skips what stands behind invisible shutters of a location (level.hom). When the seams were cut, some houses
// and hills went away and their shutters stayed: whole blocks behind them were not drawn. This keeps only the shutters
// that still have a wall or a hill of their own over them.
// node --max-old-space-size=8000 tools/world-hom.mjs <src> <world.json> <cuts> <levels> <land>
import fs from 'node:fs';
const chunks=(d,s=0,e=d.length)=>{const r=[];while(s+8<=e){const id=d.readUInt32LE(s)&0x7fffffff,k=d.readUInt32LE(s+4);r.push({id,s:s+8,e:s+8+k});s+=8+k;}return r;};
const [SRC,WORLD,CUTS,OUT,LAND]=process.argv.slice(2),W=JSON.parse(fs.readFileSync(WORLD,'utf8')).locations;
const STEP=[4,8,12,16,4,4,4,8,4,4,8,4,4],X0=-1920,Z0=-1072,NX=1120,NZ=2464,CELL=4,H=new Float32Array(new Uint8Array(fs.readFileSync(`${LAND}/height.bin`)).buffer);
const land=(x,z)=>{const i=Math.round((x-X0)/CELL),j=Math.round((z-Z0)/CELL);return i<0||j<0||i>=NX||j>=NZ?-1e9:H[j*NX+i];};
// points of a triangle, not further than a step from each other
const points=(A,B,C,step,f)=>{const l=(a,b)=>Math.hypot(a[0]-b[0],a[1]-b[1],a[2]-b[2]),n=Math.max(1,Math.ceil(Math.max(l(A,B),l(A,C),l(B,C))/step));
    for(let i=0;i<=n;i++)for(let j=0;i+j<=n;j++){const u=i/n,v=j/n,w=1-u-v;f(u*A[0]+v*B[0]+w*C[0],u*A[1]+v*B[1]+w*C[1],u*A[2]+v*B[2]+w*C[2]);}};
let all=0,gone=0;
for(const n in W){const dir=`${SRC}/${n}/gamedata/levels/${n}`,cutFile=`${CUTS}/${n}.cut`;if(!fs.existsSync(`${dir}/level.hom`)||!fs.existsSync(cutFile))continue;
    const hom=fs.readFileSync(`${dir}/level.hom`),part=chunks(hom).find(c=>c.id===1);if(!part)continue;
    const d=fs.readFileSync(`${dir}/level`),g=fs.readFileSync(`${dir}/level.geom`),cut=fs.readFileSync(cutFile),o=W[n].offset,b=W[n].bounds,t=chunks(d).find(c=>c.id===3),vb=[],ib=[];
    const bx=Math.floor(b[0])-4,bz=Math.floor(b[2])-4,w=Math.ceil(b[3])+4-bx,h=Math.ceil(b[5])+4-bz,was=new Float32Array(w*h).fill(-1e9),now=new Float32Array(w*h).fill(-1e9);
    for(const c of chunks(g)){let q=c.s;if(c.id===9)for(let k=g.readUInt32LE(q),i=(q+=4,0);i<k;i++){let e=q,s=0;while(g.readUInt16LE(e)!==255){s=Math.max(s,g.readUInt16LE(e+2)+STEP[g[e+4]]);e+=8;}e+=8;const v=g.readUInt32LE(e);vb.push({p:e+4,s});q=e+4+v*s;}
        if(c.id===10)for(let k=g.readUInt32LE(q),i=(q+=4,0);i<k;i++){ib.push(q+4);q+=4+g.readUInt32LE(q)*2;}}
    chunks(d,t.s,t.e).forEach((v,i)=>{const c=chunks(d,v.s,v.e),type=d[c.find(e=>e.id===1).s+1],m=c.find(e=>e.id===21);if(!m||type!==0&&type!==2)return;
        const [B,vs,,I,is,all]=[0,4,8,12,16,20].map(e=>d.readUInt32LE(m.s+e)),sw=c.find(e=>e.id===6),from=sw?d.readUInt32LE(sw.s+20):0,ik=sw?d.readUInt16LE(sw.s+24)*3:all,P=ib[I]+(is+from)*2,V=vb[B],hidden=cut[8+(i>>3)]>>(i&7)&1;
        const at=k=>{const p=V.p+(vs+g.readUInt16LE(P+k*2))*V.s;return [g.readFloatLE(p),g.readFloatLE(p+4),g.readFloatLE(p+8)];};
        for(let k=0;k+2<ik;k+=3)points(at(k),at(k+1),at(k+2),.8,(x,y,z)=>{const q=(Math.floor(z)-bz)*w+Math.floor(x)-bx;if(!(q>=0&&q<was.length))return;if(y>was[q])was[q]=y;if(!hidden&&y>now[q])now[q]=y;});});
    const top=(m,x,z)=>{let r=-1e9;for(let j=-2;j<=2;j++)for(let i=-2;i<=2;i++){const q=(Math.floor(z)+j-bz)*w+Math.floor(x)+i-bx;if(q>=0&&q<m.length&&m[q]>r)r=m[q];}return r;};
    // Ground or walls that were cut away: what stood behind them is seen now, and a shutter there would hide it
    const bare=new Map();for(let q=0;q<was.length;q++){if(was[q]<-1e8)continue;const x=q%w+bx,z=Math.floor(q/w)+bz,y=Math.max(now[q],land(x+o[0]+.5,z+o[2]+.5)-o[1]);if(y>was[q]-1.5)continue;const k=`${x>>3},${z>>3}`;if(!bare.has(k))bare.set(k,[]);bare.get(k).push([x,z,y,was[q]]);}
    const seen=(x,y,z)=>{for(let j=-1;j<=1;j++)for(let i=-1;i<=1;i++)for(const c of bare.get(`${(Math.floor(x)>>3)+i},${(Math.floor(z)>>3)+j}`)??[])if(c[2]<y-1&&c[3]>=y-1&&Math.hypot(c[0]+.5-x,c[1]+.5-z)<6)return true;return false;};
    const keep=[];let count=0;
    for(let p=part.s;p+40<=part.e;p+=40){count++;const v=[0,12,24].map(e=>[0,4,8].map(a=>hom.readFloatLE(p+e+a)));let k=0,lost=0;
        points(...v,1.5,(x,y,z)=>{k++;if(top(was,x,z)>=y-1&&top(now,x,z)<y-1&&land(x+o[0],z+o[2])-o[1]<y-.5||seen(x,y,z))lost++;});
        if(lost<=k*.05)keep.push(hom.subarray(p,p+40));}
    all+=count;gone+=count-keep.length;console.log(n.padEnd(20),'shutters',count,'gone',count-keep.length);
    const body=Buffer.concat(keep),head=Buffer.alloc(8);head.writeUInt32LE(1,0);head.writeUInt32LE(body.length,4);
    fs.mkdirSync(`${OUT}/${n}`,{recursive:true});fs.writeFileSync(`${OUT}/${n}/level.hom`,Buffer.concat([hom.subarray(0,part.s-8),head,body,hom.subarray(part.e)]));}
console.log('shutters',all,'gone',gone);
