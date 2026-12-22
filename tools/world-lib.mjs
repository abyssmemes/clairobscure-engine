// Files of the world join: editable objects, textures, chunks.
import fs from 'node:fs';

export const chunks=(b,s=0,e=b.length)=>{const list=[];while(s<e){const id=b.readUInt32LE(s),n=b.readUInt32LE(s+4);if(s+8+n>e)throw Error('Broken chunk');list.push({id,s:s+8,e:s+8+n});s+=8+n;}return list;};
export const chunk=(id,...parts)=>{const body=Buffer.concat(parts),head=Buffer.alloc(8);head.writeUInt32LE(id);head.writeUInt32LE(body.length,4);return Buffer.concat([head,body]);};
const u32=v=>{const b=Buffer.alloc(4);b.writeUInt32LE(v);return b;};
const bytes=a=>Buffer.from(a.buffer,a.byteOffset,a.byteLength);
const copy=(b,T,at,n)=>{const a=new T(n);bytes(a).set(b.subarray(at,at+n*4));return a;};
const text=(b,at)=>{const e=b.indexOf(0,at);return [b.toString('latin1',at,e),e+1];};
const zero=s=>Buffer.from(s+'\0','latin1');

// Growing typed array: the terrain of one location has a million faces.
export class List{
    constructor(a){this.a=a;this.n=a.length;}
    push(...v){if(this.n+v.length>this.a.length){const b=new this.a.constructor(Math.max(1024,(this.n+v.length)*3>>1));b.set(this.a.subarray(0,this.n));this.a=b;}for(const x of v)this.a[this.n++]=x;}
    done(){return this.a.subarray(0,this.n);}
}

// A mesh keeps, per corner, the point and the texture coordinate it uses.
export function readObject(file){
    const b=fs.readFileSync(file),[body]=chunks(b),out={surfaces:[],meshes:[],rest:[]};
    if(body.id!==0x7777)throw Error(`Not an object: ${file}`);
    for(const c of chunks(b,body.s,body.e)){
        if(c.id===0x907){let o=c.s+4;for(let k=b.readUInt32LE(c.s);k--;){const f=[];for(let j=0;j<6;j++){let t;[t,o]=text(b,o);f.push(t);}out.surfaces.push({name:f[0],shader:f[1],compiler:f[2],material:f[3],texture:f[4],vmap:f[5],flags:b.readUInt32LE(o),fvf:b.readUInt32LE(o+4),tc:b.readUInt32LE(o+8)});o+=12;}out.rest.push({id:c.id});}
        else if(c.id===0x910){out.rest.push({id:c.id});for(const m of chunks(b,c.s,c.e))out.meshes.push(readMesh(b,m));}
        else out.rest.push({id:c.id,data:Buffer.from(b.subarray(c.s,c.e))});
    }
    return out;
}
function readMesh(b,m){
    const mesh={surf:[],rest:{}};let vm=[],refs;
    for(const c of chunks(b,m.s,m.e)){
        const n=c.e-c.s;
        if(c.id===0x1005)mesh.p=new List(copy(b,Float32Array,c.s+4,b.readUInt32LE(c.s)*3));
        else if(c.id===0x1006)mesh.f=copy(b,Uint32Array,c.s+4,b.readUInt32LE(c.s)*6);
        else if(c.id===0x1013)mesh.sg=new List(copy(b,Uint32Array,c.s,n/4));
        else if(c.id===0x1014)mesh.nr=new List(copy(b,Float32Array,c.s,n/4));
        else if(c.id===0x1008){const k=b.readUInt32LE(c.s);refs=new Uint32Array(k*2);let o=c.s+4;for(let i=0;i<k;i++){const q=b[o++];if(q!==1)throw Error('Several texture maps');refs[i*2]=b.readUInt32LE(o);refs[i*2+1]=b.readUInt32LE(o+4);o+=8;}}
        else if(c.id===0x1009){let o=c.s+2;for(let k=b.readUInt16LE(c.s);k--;){let t;[t,o]=text(b,o);const q=b.readUInt32LE(o);mesh.surf.push({name:t,faces:copy(b,Uint32Array,o+4,q)});o+=4+q*4;}}
        else if(c.id===0x1012){let o=c.s+4;for(let k=b.readUInt32LE(c.s);k--;){let t;[t,o]=text(b,o);const dim=b[o],poly=b[o+1],q=b.readUInt32LE(o+3);if(b[o+2]===0){if(dim!==2)throw Error('Texture map');vm.push(copy(b,Float32Array,o+7,q*2));}else vm.push(null);o+=7+q*4*(dim+1+poly);}}
        else mesh.rest[c.id]=Buffer.from(b.subarray(c.s,c.e));
    }
    const n=mesh.f.length/6,P=new Uint32Array(n*3),T=new Uint32Array(n*3),uv=new Float32Array(refs.length);
    for(let i=0;i<refs.length/2;i++){const v=vm[refs[i*2]],k=refs[i*2+1];uv[i*2]=v[k*2];uv[i*2+1]=v[k*2+1];}
    for(let i=0;i<n*3;i++){P[i]=mesh.f[i*2];T[i]=mesh.f[i*2+1];}
    const S=new Uint32Array(n);mesh.surf.forEach((s,i)=>{for(const f of s.faces)S[f]=i;});
    delete mesh.f;
    return Object.assign(mesh,{P:new List(P),T:new List(T),uv:new List(uv),S:new List(S),surf:mesh.surf.map(s=>s.name)});
}
export function writeObject(file,o){
    const parts=o.rest.map(c=>c.data?chunk(c.id,c.data):c.id===0x907?chunk(0x907,u32(o.surfaces.length),...o.surfaces.map(s=>Buffer.concat([...[s.name,s.shader,s.compiler,s.material,s.texture,s.vmap].map(zero),u32(s.flags),u32(s.fvf),u32(s.tc)]))):chunk(0x910,...o.meshes.map((m,i)=>chunk(i,writeMesh(m)))));
    fs.writeFileSync(file,chunk(0x7777,...parts));
}
function writeMesh(m){
    // Drop faces marked dead, then points and coordinates nobody uses.
    const S=m.S.done(),P=m.P.done(),T=m.T.done(),keep=[];for(let f=0;f<S.length;f++)if(S[f]!==DEAD)keep.push(f);
    const pi=new Int32Array(m.p.n/3).fill(-1),ti=new Int32Array(m.uv.n/2).fill(-1);let np=0,nt=0;
    const F=new Uint32Array(keep.length*6),owner=[];
    keep.forEach((f,i)=>{for(let k=0;k<3;k++){const a=P[f*3+k],t=T[f*3+k];if(pi[a]<0)pi[a]=np++;if(ti[t]<0){ti[t]=nt++;owner.push(a,i);}F[i*6+k*2]=pi[a];F[i*6+k*2+1]=ti[t];}});
    const p=new Float32Array(np*3),uv=new Float32Array(nt*2),lo=[1e9,1e9,1e9],hi=[-1e9,-1e9,-1e9];
    for(let i=0;i<pi.length;i++)if(pi[i]>=0)for(let k=0;k<3;k++){const v=m.p.a[i*3+k];p[pi[i]*3+k]=v;lo[k]=Math.min(lo[k],v);hi[k]=Math.max(hi[k],v);}
    for(let i=0;i<ti.length;i++)if(ti[i]>=0){uv[ti[i]*2]=m.uv.a[i*2];uv[ti[i]*2+1]=m.uv.a[i*2+1];}
    // Two maps, as the editor keeps them: one value per point, and the extra ones per face.
    const first=new Int32Array(np).fill(-1),ref=Buffer.alloc(nt*9),A=[],B=[];
    for(let i=0;i<nt;i++){const a=pi[owner[i*2]],face=owner[i*2+1],o=i*9;ref[o]=1;if(first[a]<0){first[a]=A.length;ref.writeUInt32LE(0,o+1);ref.writeUInt32LE(A.length,o+5);A.push([i,a]);}else{ref.writeUInt32LE(1,o+1);ref.writeUInt32LE(B.length,o+5);B.push([i,a,face]);}}
    const vmap=(list,poly)=>{const v=new Float32Array(list.length*2),a=new Uint32Array(list.length),f=new Uint32Array(poly?list.length:0);list.forEach((e,i)=>{v[i*2]=uv[e[0]*2];v[i*2+1]=uv[e[0]*2+1];a[i]=e[1];if(poly)f[i]=e[2];});return Buffer.concat([zero('Texture'),Buffer.from([2,poly?1:0,0]),u32(list.length),bytes(v),bytes(a),bytes(f)]);};
    const by=m.surf.map(()=>[]);keep.forEach((f,i)=>by[S[f]].push(i));
    const lists=[];let count=0;by.forEach((l,i)=>{if(l.length){lists.push(zero(m.surf[i]),u32(l.length),bytes(Uint32Array.from(l)));count++;}});
    const sg=new Uint32Array(keep.length),nr=new Float32Array(keep.length*9);keep.forEach((f,i)=>{sg[i]=m.sg.a[f];nr.set(m.nr.a.subarray(f*9,f*9+9),i*9);});
    const c2=Buffer.alloc(2);c2.writeUInt16LE(count);
    const box=bytes(Float32Array.from([...lo,...hi])),R=m.rest;
    return Buffer.concat([chunk(0x1000,R[0x1000]),chunk(0x1001,R[0x1001]),chunk(0x1004,box),chunk(0x1002,R[0x1002]),chunk(0x1010,R[0x1010]),chunk(0x1005,u32(np),bytes(p)),chunk(0x1006,u32(keep.length),bytes(F)),chunk(0x1013,bytes(sg)),chunk(0x1014,bytes(nr)),chunk(0x1008,u32(nt),ref),chunk(0x1009,c2,...lists),chunk(0x1012,u32(2),vmap(A,false),vmap(B,true))]);
}
export const DEAD=0xffffffff;

// Uncompressed 8-bit textures only. X-Ray Forge converts to and from them.
export function readTexture(file){const b=fs.readFileSync(file),h=b.readUInt32LE(12),w=b.readUInt32LE(16),at=b.toString('latin1',84,88)==='DX10'?148:128,rgb=at===128&&b.readUInt32LE(92)===0xff,dx=at===148&&[28,29].includes(b.readUInt32LE(128));if(at===128&&b.readUInt32LE(88)!==32)throw Error(`Not an RGBA texture: ${file}`);return {w,h,d:b.subarray(at,at+w*h*4),swap:!(rgb||dx)};}
export function sample(t,u,v,out=[0,0,0,0]){const x=Math.min(t.w-1.001,Math.max(0,u*t.w-.5)),y=Math.min(t.h-1.001,Math.max(0,v*t.h-.5)),i=x|0,j=y|0,a=x-i,b=y-j,q=(j*t.w+i)*4,r=q+t.w*4,d=t.d;for(let k=0;k<4;k++){const s=t.swap&&k<3?2-k:k;out[k]=(d[q+s]*(1-a)+d[q+4+s]*a)*(1-b)+(d[r+s]*(1-a)+d[r+4+s]*a)*b;}return out;}
export function writeTexture(file,w,h,rgba){const b=Buffer.alloc(128);b.write('DDS ',0,'latin1');[[4,124],[8,0x100f],[12,h],[16,w],[20,w*4],[76,32],[80,0x41],[88,32],[92,0xff],[96,0xff00],[100,0xff0000],[104,0xff000000],[108,0x1000]].forEach(([o,v])=>b.writeUInt32LE(v,o));fs.writeFileSync(file,Buffer.concat([b,rgba]));}

// Height of the ground and whether it is a road, on a regular grid of `step` metres.
export function groundGrid(models,x0,z0,w,h,step){
    const y=new Float32Array(w*h).fill(NaN),hard=new Uint8Array(w*h);
    for(const [o,off] of models){const mat=new Map(o.surfaces.map(s=>[s.name,s]));for(const m of o.meshes)for(let f=0;f<m.S.n;f++){
        const s=mat.get(m.surf[m.S.a[f]]);if(!s.texture.startsWith('terrain\\'))continue;
        const q=[0,1,2].map(k=>{const i=m.P.a[f*3+k]*3;return [(m.p.a[i]+off[0]-x0)/step,m.p.a[i+1]+off[1],(m.p.a[i+2]+off[2]-z0)/step];}),xs=q.map(e=>e[0]),zs=q.map(e=>e[2]);
        const d=(q[1][0]-q[0][0])*(q[2][2]-q[0][2])-(q[2][0]-q[0][0])*(q[1][2]-q[0][2]);if(Math.abs(d)<1e-9)continue;
        for(let z=Math.max(0,Math.ceil(Math.min(...zs)));z<=Math.min(h-1,Math.max(...zs));z++)for(let x=Math.max(0,Math.ceil(Math.min(...xs)));x<=Math.min(w-1,Math.max(...xs));x++){
            const k=((x-q[0][0])*(q[2][2]-q[0][2])-(q[2][0]-q[0][0])*(z-q[0][2]))/d,l=((q[1][0]-q[0][0])*(z-q[0][2])-(x-q[0][0])*(q[1][2]-q[0][2]))/d;if(k<-1e-4||l<-1e-4||k+l>1.0001)continue;
            const Y=q[0][1]+k*(q[1][1]-q[0][1])+l*(q[2][1]-q[0][1]),i=z*w+x;if(!(Y<=y[i])){y[i]=Y;hard[i]=/asphalt/.test(s.material)?1:0;}
        }
    }}
    return {y,hard,w,h,at:(x,z)=>{const i=Math.round((x-x0)/step),j=Math.round((z-z0)/step);return i>=0&&j>=0&&i<w&&j<h?j*w+i:-1;}};
}
// Centre of the road in each row of such a grid, in grid columns.
export function roadCentre(g,near){const c=[];let last=near;for(let z=0;z<g.h;z++){let s=0,n=0;for(let x=0;x<g.w;x++)if(g.hard[z*g.w+x]&&(isNaN(last)||Math.abs(x-last)<30)){s+=x;n++;}if(n)last=isNaN(last)?s/n:last+(s/n-last)*.4;c[z]=last;}return c;}
