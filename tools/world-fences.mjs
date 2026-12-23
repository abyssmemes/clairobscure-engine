// The wire around every location kept the player inside of it. In the one world it stands in the way, so it goes:
// the wire on the rim of a location with its posts, walls on the rim where a road passes, and what one bumps into there.
// Fences of bases, yards and factories stay. Works on the ready lists, after world-cut.mjs and world-ground.mjs.
//   node tools/world-fences.mjs <unpacked locations> <world.json> <level folder with .cut> <work folder>
import fs from 'node:fs';
import {CELL,X0,Z0,NX,NZ} from './world-cut.mjs';
const [SRC,WORLD,OUT,TMP]=process.argv.slice(2),W=JSON.parse(fs.readFileSync(WORLD,'utf8')).locations,names=Object.keys(W).filter(n=>!n.startsWith('land_'));
const read=(n,A)=>{const b=fs.readFileSync(`${TMP}/${n}`);return new A(b.buffer,b.byteOffset,b.length/A.BYTES_PER_ELEMENT);},dist=read('dist.bin',Float32Array),road=read('road.bin',Float32Array),mats=JSON.parse(fs.readFileSync(`${TMP}/materials.json`,'utf8'));
const chunks=(d,s=0,e=d.length)=>{const r=[];while(s+8<=e){const id=d.readUInt32LE(s)&0x7fffffff,k=d.readUInt32LE(s+4);r.push({id,s:s+8,e:s+8+k});s+=8+k;}return r;};
// The rim: wide land that nobody could reach begins within 28 m.
const rim=new Uint8Array(NX*NZ),R=7;for(let j=0;j<NZ;j++)for(let i=0;i<NX;i++)if(dist[j*NX+i]>=20)for(let b=-R;b<=R;b++)for(let a=-R;a<=R;a++){const x=i+a,z=j+b;if(a*a+b*b<=R*R&&x>=0&&z>=0&&x<NX&&z<NZ)rim[z*NX+x]=1;}
const cell=(x,z)=>{const i=Math.floor((x-X0)/CELL),j=Math.floor((z-Z0)/CELL);return i<0||j<0||i>=NX||j>=NZ?-1:j*NX+i;},key=(x,z)=>Math.floor(x-X0)*20000+Math.floor(z-Z0);
let all=[0,0,0,0];
for(const n of names){const dir=`${SRC}/${n}/gamedata/levels/${n}`,cut=`${OUT}/${n}.cut`,d=fs.readFileSync(`${dir}/level`),top=chunks(d),sh=[],b=fs.readFileSync(cut),o=W[n].offset;let p=top.find(c=>c.id===2).s;
    for(let k=d.readUInt32LE(p),i=(p+=4,0);i<k;i++){const e=d.indexOf(0,p);sh.push(d.toString('latin1',p,e));p=e+1;}
    const f=fs.openSync(`${dir}/level.geom`),size=fs.fstatSync(f).size,at=(p,k)=>{const b=Buffer.allocUnsafe(k);fs.readSync(f,b,0,k,p);return b;},vb=[],S=[4,8,12,16,4,4,4,8,4,4,8,4,4];
    for(let p=0;p<size;){const h=at(p,8),id=h.readUInt32LE(0)&0x7fffffff,k=h.readUInt32LE(4);let q=p+8;if(id===9){const c=at(q,4).readUInt32LE(0);q+=4;for(let i=0;i<c;i++){const b=at(q,528);let e=0,s=0;while(b.readUInt16LE(e)!==255){s=Math.max(s,b.readUInt16LE(e+2)+S[b[e+4]]);e+=8;}e+=8;const v=b.readUInt32LE(e);vb.push({p:q+e+4,s});q+=e+4+v*s;}}p+=8+k;}
    const count=b.readUInt32LE(0),bits=8+((count+7)>>3),off=i=>b[8+(i>>3)]>>(i&7)&1,hide=i=>{b[8+(i>>3)]|=1<<(i&7);},v=top.find(c=>c.id===3),near=new Map(),rest=[];let wires=0,walls=0,posts=0;
    const mark=P=>{for(const [x,y,z] of P)for(let a=-1;a<=1;a++)for(let e=-1;e<=1;e++){const k=key(x+a,z+e),h=near.get(k);if(!h)near.set(k,[y,y]);else{h[0]=Math.min(h[0],y);h[1]=Math.max(h[1],y);}}};
    chunks(d,v.s,v.e).forEach((c,i)=>{if(off(i))return;const C=chunks(d,c.s,c.e),h=C.find(e=>e.id===1).s,type=d[h+1],g=C.find(e=>e.id===21);if(type===6||type===7||!g)return;const t=(sh[d.readUInt16LE(h+2)]??'').split('/')[1]?.split(',')[0]??'';
        if(/terrain|detail|grnd/.test(t))return;const [V,vs,vn]=[0,4,8].map(k=>d.readUInt32LE(g.s+k)),B=vb[V],w=at(B.p+vs*B.s,vn*B.s),P=[];for(let k=0;k<vn;k++)P.push([w.readFloatLE(k*B.s)+o[0],w.readFloatLE(k*B.s+4)+o[1],w.readFloatLE(k*B.s+8)+o[2]]);
        const wire=/barbwire/.test(t),wall=/fence|zabor/.test(t)&&!/floor/.test(t);if(!wire&&!wall){if(vn<4000)rest.push([i,P]);return;}
        let edge=0,way=0;for(const [x,,z] of P){const q=cell(x,z);if(q>=0&&rim[q]){edge++;if(road[q]<9)way++;}}
        // The valley was the only one with a wall of concrete instead of wire.
        if(wire&&edge>vn*.5||wall&&way&&edge>vn*.5||n==='l04_darkvalley'&&/crete_zabor/.test(t)&&edge>vn*.9){hide(i);wire?wires++:walls++;mark(P);}});
    for(const [i,P] of rest){let c=0,lo=1e9,hi=-1e9;for(const [x,y,z] of P){const h=near.get(key(x,z));if(h&&y>h[0]-3&&y<h[1]+1.5)c++;lo=Math.min(lo,y);hi=Math.max(hi,y);}if(c>P.length*.9){hide(i);posts++;mark(P);}}
    // what stands upright there and is not the ground
    const c=fs.readFileSync(`${dir}/level.cform`),nv=c.readUInt32LE(4),nt=c.readUInt32LE(8),vo=36,to=36+nv*12;let gone=0;
    if(near.size)for(let i=0;i<nt;i++){if(b[bits+(i>>3)]>>(i&7)&1)continue;const q=to+i*16;if(/tree|bush|earth|grass|dirt|sand|gravel|asphalt|asfalt|water|mud|bolot|death/.test(mats[c.readUInt32LE(q+12)&0x3fff]??''))continue;let ok=true;
        for(let k=0;k<3&&ok;k++){const e=vo+c.readUInt32LE(q+k*4)*12,h=near.get(key(c.readFloatLE(e)+o[0],c.readFloatLE(e+8)+o[2])),y=c.readFloatLE(e+4)+o[1];ok=h&&y>h[0]-3&&y<h[1]+2;}if(ok){b[bits+(i>>3)]|=1<<(i&7);gone++;}}
    fs.closeSync(f);if(near.size)fs.writeFileSync(cut,b);[wires,walls,posts,gone].forEach((x,k)=>all[k]+=x);console.log(n.padEnd(20),'wire',wires,'walls by roads',walls,'posts',posts,'triangles',gone);}
console.log('together: wire',all[0],'walls',all[1],'posts',all[2],'triangles',all[3]);
