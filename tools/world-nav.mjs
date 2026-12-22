// Joins the navigation maps of the two locations and fills the road between them.
//   node tools/world-nav.mjs <first project> <second project> <world project>
import fs from 'node:fs';
import {chunks,chunk,readObject} from './world-lib.mjs';

const [A,B,W]=process.argv.slice(2),a='l01_escape',b='l02_garbage',S=.7,NONE=0xffffff;
const SHIFT=[107,17.5,2055],OFF=[SHIFT[0]*S,SHIFT[1],SHIFT[2]*S];
function read(file){
    const d=fs.readFileSync(file),root=chunks(d),body=chunks(d,root[1].s,root[1].e),get=id=>body.find(c=>c.id===id),box=[1,4].map(i=>d.readFloatLE(get(3).s+i*4)),at=get(6).s,n=d.readUInt32LE(at),nodes=[];
    for(let i=0;i<n;i++){const p=at+4+i*21;nodes.push({l:[0,3,6,9].map(k=>d.readUIntLE(p+k,3)),plane:d.readUInt16LE(p+12),x:d.readInt16LE(p+14),y:box[0]+d.readUInt16LE(p+16)/65535*(box[1]-box[0]),z:d.readInt16LE(p+18)});}
    return {d,root,body,nodes};
}
const one=read(`${A}/rawdata/levels/${a}/ai_map.part`),two=read(`${B}/rawdata/levels/${b}/ai_map.part`);
const nodes=one.nodes,first=nodes.length;
for(const n of two.nodes)nodes.push({l:n.l.map(l=>l===NONE?NONE:l+first),plane:n.plane,x:n.x+SHIFT[0],y:n.y+SHIFT[1],z:n.z+SHIFT[2]});

// Ground and obstacles on the navigation lattice.
const gx=-90,gz=970,gw=420,gh=560,ground=new Float32Array(gw*gh).fill(NaN),hard=new Uint8Array(gw*gh),block=new Uint8Array(gw*gh);
function rasterize(o,off,pass){
    const mat=new Map(o.surfaces.map(s=>[s.name,s]));
    for(const m of o.meshes)for(let f=0;f<m.S.n;f++){
        const s=mat.get(m.surf[m.S.a[f]]),land=s.texture.startsWith('terrain\\');if(land!==(pass===0)||(!land&&/aref|trans/.test(s.shader)))continue;
        const q=[0,1,2].map(k=>{const i=m.P.a[f*3+k]*3;return [(m.p.a[i]+off[0])/S-gx,m.p.a[i+1]+off[1],(m.p.a[i+2]+off[2])/S-gz];}),xs=q.map(e=>e[0]),zs=q.map(e=>e[2]);
        if(Math.max(...xs)<0||Math.min(...xs)>gw||Math.max(...zs)<0||Math.min(...zs)>gh)continue;
        if(pass===1){// Anything standing between ankle and head blocks the cell.
            const lo=Math.min(...q.map(e=>e[1])),hi=Math.max(...q.map(e=>e[1]));
            for(let z=Math.max(0,Math.round(Math.min(...zs)));z<=Math.min(gh-1,Math.round(Math.max(...zs)));z++)for(let x=Math.max(0,Math.round(Math.min(...xs)));x<=Math.min(gw-1,Math.round(Math.max(...xs)));x++){const g=ground[z*gw+x];if(hi>g+.35&&lo<g+2)block[z*gw+x]=1;}
            continue;
        }
        const d=(q[1][0]-q[0][0])*(q[2][2]-q[0][2])-(q[2][0]-q[0][0])*(q[1][2]-q[0][2]);if(Math.abs(d)<1e-9)continue;
        for(let z=Math.max(0,Math.ceil(Math.min(...zs)));z<=Math.min(gh-1,Math.max(...zs));z++)for(let x=Math.max(0,Math.ceil(Math.min(...xs)));x<=Math.min(gw-1,Math.max(...xs));x++){
            const k=((x-q[0][0])*(q[2][2]-q[0][2])-(q[2][0]-q[0][0])*(z-q[0][2]))/d,l=((q[1][0]-q[0][0])*(z-q[0][2])-(x-q[0][0])*(q[1][2]-q[0][2]))/d;if(k<-1e-4||l<-1e-4||k+l>1.0001)continue;
            const y=q[0][1]+k*(q[1][1]-q[0][1])+l*(q[2][1]-q[0][1]),i=z*gw+x;if(!(y<=ground[i])){ground[i]=y;hard[i]=/asphalt/.test(s.material)?1:0;}
        }
    }
}
const outdoor=[[readObject(`${W}/rawdata/objects/levels/${a}/${a}_sector_30.object`),[0,0,0]],[readObject(`${W}/rawdata/objects/levels/${b}/${b}_sector_0.object`),OFF]];
for(const pass of [0,1])for(const [o,off] of outdoor)rasterize(o,off,pass);
const scene=fs.readFileSync(`${W}/rawdata/levels/${a}/scene_object.part`,'latin1').replaceAll('\r\n','\n');
for(const s of scene.split(/\n(?=\[object_)/)){const p=s.match(/^\s*position\s*=\s*(.+)$/m);if(!p||!/_tree_/.test(s))continue;const [x,,z]=p[1].split(',').map(v=>+v/S);for(let i=-1;i<=1;i++)for(let j=-1;j<=1;j++){const X=Math.round(x)-gx+i,Z=Math.round(z)-gz+j;if(Math.abs(i)+Math.abs(j)<2&&X>=0&&Z>=0&&X<gw&&Z<gh)block[Z*gw+X]=1;}}

// Centre of the road in each row, then every walkable cell within 45 m that connects.
const centre=[];for(let z=0,last=NaN;z<gh;z++){let s=0,n=0;for(let x=0;x<gw;x++)if(hard[z*gw+x]&&(isNaN(last)||Math.abs(x-last)<40)){s+=x;n++;}if(n)last=isNaN(last)?s/n:last+(s/n-last)*.3;centre[z]=last;}
const old=new Map();nodes.forEach((n,i)=>{const x=n.x-gx,z=n.z-gz;if(x>=0&&z>=0&&x<gw&&z<gh)old.set(z*gw+x,i);});
const slope=(x,z)=>{const g=(i,j)=>ground[Math.min(gh-1,Math.max(0,z+j))*gw+Math.min(gw-1,Math.max(0,x+i))];return [(g(1,0)-g(-1,0))/(2*S),(g(0,1)-g(0,-1))/(2*S)];};
const walk=i=>{const x=i%gw,z=i/gw|0;if(old.has(i)||block[i]||isNaN(ground[i])||Math.abs(x-centre[z])*S>45)return false;return Math.hypot(...slope(x,z))<.85;};
const start=nodes.length,fresh=new Map(),queue=[];
const step=[[-1,0],[0,1],[1,0],[0,-1]];
const plane=n=>{// The packed normal of xrCore, for normals that look up.
    let w=0;const v=[...n];if(v[0]<0){w|=0x8000;v[0]=-v[0];}if(v[2]<0){w|=0x2000;v[2]=-v[2];}const k=126/(v[0]+v[1]+v[2]);let x=Math.floor(v[0]*k),y=Math.floor(v[1]*k);if(x>=64){x=127-x;y=127-y;}return w|x<<7|y;};
const make=i=>{const x=i%gw,z=i/gw|0,[p,q]=slope(x,z),l=Math.hypot(p,1,q);fresh.set(i,nodes.length);queue.push(i);nodes.push({l:[NONE,NONE,NONE,NONE],plane:plane([-p/l,1/l,-q/l]),x:x+gx,y:ground[i],z:z+gz});};
// Grow from the road, where both maps end.
{const z=(gh>>1);for(let x=0;x<gw;x++)if(hard[z*gw+x]&&walk(z*gw+x)&&!queue.length)make(z*gw+x);}
let bridges=0;const touched=new Set();
for(let h=0;h<queue.length;h++){const i=queue[h],x=i%gw,z=i/gw|0,me=fresh.get(i);
    step.forEach(([dx,dz],k)=>{const X=x+dx,Z=z+dz;if(X<0||Z<0||X>=gw||Z>=gh)return;const j=Z*gw+X;
        if(old.has(j)){const o=old.get(j);if(Math.abs(nodes[o].y-ground[i])>1)return;nodes[me].l[k]=o;if(nodes[o].l[(k+2)%4]===NONE)nodes[o].l[(k+2)%4]=me;bridges++;touched.add(o<first?'first':'second');return;}
        if(!fresh.has(j)){if(!walk(j))return;}
        if(Math.abs(ground[j]-ground[i])>.75)return;
        if(!fresh.has(j))make(j);nodes[me].l[k]=fresh.get(j);});}
console.log('nodes',first,'+',start-first,'+ new',nodes.length-start,'links to old maps',bridges,[...touched]);
if(touched.size!==2)throw Error('The road does not reach both locations');

let lo=1e9,hi=-1e9,x0=1e9,x1=-1e9,z0=1e9,z1=-1e9;for(const n of nodes){lo=Math.min(lo,n.y);hi=Math.max(hi,n.y);x0=Math.min(x0,n.x);x1=Math.max(x1,n.x);z0=Math.min(z0,n.z);z1=Math.max(z1,n.z);}
console.log('grid',(x1-x0+2)*(z1-z0+2),'of',2**23,'height',lo.toFixed(1),hi.toFixed(1));
const box=Buffer.alloc(24);[x0*S,lo,z0*S,x1*S,hi,z1*S].forEach((v,i)=>box.writeFloatLE(v,i*4));
const data=Buffer.alloc(4+nodes.length*21);data.writeUInt32LE(nodes.length);
nodes.forEach((n,i)=>{const p=4+i*21;n.l.forEach((l,k)=>data.writeUIntLE(l,p+k*3,3));data.writeUInt16LE(n.plane,p+12);data.writeInt16LE(n.x,p+14);data.writeUInt16LE(Math.max(0,Math.min(65535,Math.floor((n.y-lo)/(hi-lo)*65535+1e-3))),p+16);data.writeInt16LE(n.z,p+18);});
const body=one.body.map(c=>chunk(c.id,c.id===3?box:c.id===6?data:c.id===7?patchNames():one.d.subarray(c.s,c.e)));
// Nothing is listed for snapping: the list named models of one location only.
function patchNames(){return Buffer.alloc(4);}
fs.writeFileSync(`${W}/rawdata/levels/${a}/ai_map.part`,Buffer.concat([chunk(one.root[0].id,one.d.subarray(one.root[0].s,one.root[0].e)),chunk(one.root[1].id,...body)]));
