// Joins the navigation of all locations into one map without the size limits of version 10.
//   node tools/world-ai.mjs <unpacked locations> <world.json> <world.ai> <tables folder> [land folder]
// With the land folder the roads between locations become walkable too.
// For every location the tables folder gets the new number of each of its cells.
import fs from 'node:fs';
import {createHash} from 'node:crypto';
const [SRC,WORLD,OUT,TABLES,LAND]=process.argv.slice(2),W=JSON.parse(fs.readFileSync(WORLD,'utf8')).locations,names=Object.keys(W),CELL=.7,NODE=28,NONE=0xffffffff;
fs.mkdirSync(TABLES,{recursive:true});
const maps=names.map(n=>{const b=fs.readFileSync(`${SRC}/${n}/gamedata/levels/${n}/level.ai`),f=o=>b.readFloatLE(o),min=[f(16),f(20),f(24)],max=[f(28),f(32),f(36)];
    if(b.readUInt32LE(0)!==10||Math.abs(f(8)-CELL)>1e-4)throw Error(`Not an ordinary map: ${n}`);
    return {n,b,count:b.readUInt32LE(4),fy:f(12),min,row:Math.floor((max[2]-min[2])/CELL+1e-5+1.5),off:W[n].offset,x:Math.round((min[0]+W[n].offset[0])/CELL),z:Math.round((min[2]+W[n].offset[2])/CELL),slip:[0,2].map(k=>(min[k]+W[n].offset[k])/CELL-Math.round((min[k]+W[n].offset[k])/CELL))};});
let x0=1e9,z0=1e9,x1=-1e9,z1=-1e9,lo=1e9,hi=-1e9,total=0;
for(const m of maps){m.cx=new Int32Array(m.count);m.cz=new Int32Array(m.count);m.y=new Float32Array(m.count);
    for(let i=0,o=56;i<m.count;i++,o+=23){const xz=m.b.readUIntLE(o+18,3),x=m.x+Math.floor(xz/m.row),z=m.z+xz%m.row,y=m.min[1]+m.b.readUInt16LE(o+21)/65535*m.fy+m.off[1];m.cx[i]=x;m.cz[i]=z;m.y[i]=y;x0=Math.min(x0,x);x1=Math.max(x1,x);z0=Math.min(z0,z);z1=Math.max(z1,z);lo=Math.min(lo,y);hi=Math.max(hi,y);}
    total+=m.count;if(m.slip.some(s=>Math.abs(s)>.02))console.log('off the lattice',m.n,m.slip.map(s=>(s*CELL).toFixed(3)));}
// --- roads over the land: a strip on both sides of every road
let L=null;
if(LAND){
    const {CELL:G,X0:GX,Z0:GZ,NX:gx,NZ:gz}=await import('./world-cut.mjs'),rd=(n,A)=>{const b=fs.readFileSync(`${LAND}/${n}`);return new A(b.buffer,b.byteOffset,b.length/A.BYTES_PER_ELEMENT);},Y=rd('height.bin',Float32Array),road=rd('road.bin',Float32Array),kind=rd('kind.bin',Uint8Array),dist=rd('dist.bin',Float32Array);
    const key=(x,z)=>(x+20000)*65536+(z+20000),taken=new Map();for(const m of maps)for(let i=0;i<m.count;i++)if(dist[Math.floor((m.cz[i]*CELL-GZ)/G)*gx+Math.floor((m.cx[i]*CELL-GX)/G)]<9&&road[Math.floor((m.cz[i]*CELL-GZ)/G)*gx+Math.floor((m.cx[i]*CELL-GX)/G)]<40){const k=key(m.cx[i],m.cz[i]);taken.set(k,taken.has(k)?NaN:m.y[i]);}
    const cx=[],cz=[],y=[];
    for(let j=1;j<gz-1;j++)for(let i=1;i<gx-1;i++){const q=j*gx+i;if(Math.min(road[q],road[q+1],road[q+gx],road[q+gx+1])>18||kind[q]===4)continue;
        const X0c=Math.ceil((GX+i*G)/CELL),X1c=Math.ceil((GX+(i+1)*G)/CELL),Z0c=Math.ceil((GZ+j*G)/CELL),Z1c=Math.ceil((GZ+(j+1)*G)/CELL);if(Math.max(Math.abs(Y[q]-Y[q+1]),Math.abs(Y[q]-Y[q+gx]),Math.abs(Y[q+1]-Y[q+gx+1]),Math.abs(Y[q+gx]-Y[q+gx+1]))>G*.85)continue;
        for(let x=X0c;x<X1c;x++)for(let z=Z0c;z<Z1c;z++){if(taken.has(key(x,z)))continue;const a=(x*CELL-GX)/G-i,b=(z*CELL-GZ)/G-j;if((road[q]*(1-a)+road[q+1]*a)*(1-b)+(road[q+gx]*(1-a)+road[q+gx+1]*a)*b>16)continue;cx.push(x);cz.push(z);y.push((Y[q]*(1-a)+Y[q+1]*a)*(1-b)+(Y[q+gx]*(1-a)+Y[q+gx+1]*a)*b);}}
    // Clearings beside the roads, found by world-wild.mjs
    if(fs.existsSync(`${LAND}/wild.bin`)){const w=rd('wild.bin',Int32Array),h=new Float32Array(w.buffer,w.byteOffset,w.length),had=cx.length;for(let i=0;i<w.length;i+=3){if(taken.has(key(w[i],w[i+1])))continue;cx.push(w[i]);cz.push(w[i+1]);y.push(h[i+2]);}console.log('cells of the clearings',cx.length-had);}
    L={n:'land',count:cx.length,cx:Int32Array.from(cx),cz:Int32Array.from(cz),y:Float32Array.from(y),land:true};maps.push(L);total+=L.count;for(let i=0;i<L.count;i++){x0=Math.min(x0,cx[i]);x1=Math.max(x1,cx[i]);z0=Math.min(z0,cz[i]);z1=Math.max(z1,cz[i]);lo=Math.min(lo,y[i]);hi=Math.max(hi,y[i]);}
    console.log('cells on the roads',L.count);
}
x0-=2;z0-=2;x1+=2;z1+=2;lo-=2;hi+=2;const row=z1-z0+1;
console.log('cells',total,'grid',x1-x0+1,'x',row,'height',lo.toFixed(1),hi.toFixed(1));
// Order by place: counting sort by column, then by row inside of a column.
const key=new Float64Array(total);let at=0;maps.forEach((m,k)=>{m.first=at;for(let i=0;i<m.count;i++)key[at++]=((m.cx[i]-x0)*row+(m.cz[i]-z0))*2**24;});
// The low bits keep the old order for cells above one another.
{let i=0;for(const m of maps)for(let k=0;k<m.count;k++,i++)key[i]+=i;}
key.sort();const place=new Uint32Array(total);for(let i=0;i<total;i++)place[key[i]%2**24]=i;
if(total>=2**24)throw Error('Too many cells for the sort');
const out=Buffer.alloc(56+total*NODE);out.writeUInt32LE(11,0);out.writeUInt32LE(total,4);out.writeFloatLE(CELL,8);out.writeFloatLE(hi-lo,12);[x0*CELL,lo,z0*CELL,x1*CELL,hi,z1*CELL].forEach((v,i)=>out.writeFloatLE(v,16+i*4));
let double=0;
// The most common cell of open ground, and which way every link looks.
const many=[new Map(),new Map(),new Map()],ways=[0,1,2,3].map(()=>new Map());{const m=maps[1],b=m.b;for(let i=0,o=56;i<m.count;i+=3,o+=69){[12,14,16].forEach((e,k)=>{const v=b.readUInt16LE(o+e);many[k].set(v,(many[k].get(v)||0)+1);});const l=[b.readUInt32LE(o)&0x7fffff,(b.readUInt32LE(o+2)>>>7)&0x7fffff,(b.readUInt32LE(o+5)>>>6)&0x7fffff,(b.readUInt32LE(o+8)>>>5)&0x7fffff];l.forEach((t,k)=>{if(t<m.count){const w=(m.cx[t]-m.cx[i])+','+(m.cz[t]-m.cz[i]);ways[k].set(w,(ways[k].get(w)||0)+1);}});}}
const top=m=>[...m].sort((a,b)=>b[1]-a[1])[0][0],open=many.map(top),way=ways.map(m=>top(m).split(',').map(Number));console.log('open ground',open,'links look',way.join(' | '));
for(const m of maps){const t=new Uint32Array(m.count);for(let i=0;i<m.count;i++)t[i]=place[m.first+i];fs.writeFileSync(`${TABLES}/${m.n}.bin`,Buffer.from(t.buffer));
    if(m.land){m.t=t;for(let i=0;i<m.count;i++){const p=56+t[i]*NODE;for(let k=0;k<4;k++)out.writeUInt32LE(NONE,p+k*4);out.writeUInt16LE(open[0],p+16);out.writeUInt16LE(open[1],p+18);out.writeUInt16LE(open[2],p+20);out.writeUInt32LE((m.cx[i]-x0)*row+(m.cz[i]-z0),p+22);out.writeUInt16LE(Math.max(0,Math.min(65535,Math.round((m.y[i]-lo)/(hi-lo)*65535))),p+26);}continue;}
    for(let i=0,o=56;i<m.count;i++,o+=23){const p=56+t[i]*NODE,l=[m.b.readUInt32LE(o)&0x7fffff,(m.b.readUInt32LE(o+2)>>>7)&0x7fffff,(m.b.readUInt32LE(o+5)>>>6)&0x7fffff,(m.b.readUInt32LE(o+8)>>>5)&0x7fffff];
        for(let k=0;k<4;k++)out.writeUInt32LE(l[k]<m.count?t[l[k]]:NONE,p+k*4);
        m.b.copy(out,p+16,o+12,o+18);out.writeUInt32LE((m.cx[i]-x0)*row+(m.cz[i]-z0),p+22);out.writeUInt16LE(Math.max(0,Math.min(65535,Math.round((m.y[i]-lo)/(hi-lo)*65535))),p+26);}}
// --- the roads join each other and the ground of the locations
if(L){
    const at=v=>out.readUInt32LE(56+v*NODE+22),find=v=>{let a=0,b=total;while(a<b){const c=(a+b)>>1;if(at(c)<v)a=c+1;else b=c;}return a;},h=v=>out.readUInt16LE(56+v*NODE+26)/65535*(hi-lo);let joined=0,gates=0;const isLand=new Uint8Array(total);for(const v of L.t)isLand[v]=1;
    for(let i=0;i<L.count;i++){const v=L.t[i],y=h(v);for(let k=0;k<4;k++){const p=(L.cx[i]+way[k][0]-x0)*row+(L.cz[i]+way[k][1]-z0);for(let e=find(p);e<total&&at(e)===p;e++){if(Math.abs(h(e)-y)>1.1)continue;const back=way.findIndex(w=>w[0]===-way[k][0]&&w[1]===-way[k][1]);if(!isLand[e]&&out.readUInt32LE(56+e*NODE+back*4)!==NONE)continue;out.writeUInt32LE(e,56+v*NODE+k*4);if(!isLand[e]){out.writeUInt32LE(v,56+e*NODE+back*4);gates++;}joined++;break;}}}
    console.log('links on the roads',joined,'into locations',gates);
}
createHash('md5').update(out.subarray(56)).digest().copy(out,40);
fs.writeFileSync(OUT,out);
// The rooms are to be added again after these cells
{const J=JSON.parse(fs.readFileSync(WORLD,'utf8'));if('cells' in J){delete J.cells;fs.writeFileSync(WORLD,JSON.stringify(J,null,1));}}
let last=-1;for(let i=0;i<total;i++){const v=out.readUInt32LE(56+i*NODE+22);if(v<last)throw Error('Not sorted');if(v===last)double++;last=v;}
console.log('floors above one another',double,'size',(out.length/2**20).toFixed(0),'MB');
