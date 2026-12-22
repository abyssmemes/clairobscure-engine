// Is there ground to stand on below the crossroads of every location? Reads what the game reads.
//   node tools/world-check-ground.mjs <unpacked locations> <world.ltx folder> <levels folder> <graphs_vertices.ltx> [x,z]
import fs from 'node:fs';
const [SRC,HOME,LEVELS,GRAPH,ONE]=process.argv.slice(2),text=fs.readFileSync(`${HOME}/world.ltx`,'latin1').replaceAll('\r\n','\n');
const list=text.split('\n[').slice(0).map(s=>{const n=s.replace(/^\[/,'').split(']')[0].trim(),g=k=>s.match(new RegExp(`^${k} = (.*)$`,'m'))?.[1].split(',').map(Number);return {n,o:g('offset'),lo:g('bounds_min'),hi:g('bounds_max')};}).filter(l=>l.o&&l.lo);
const points=ONE?[ONE.split(',').map(Number)].map(p=>[p[0],1e3,p[1]]):fs.readFileSync(GRAPH,'latin1').replaceAll('\r\n','\n').trim().split('\n\n').map(b=>b.match(/^level_point = (.*)$/m)[1].split(',').map(Number));
const best=points.map(()=>[]);
for(const l of list){
    const near=points.map((p,i)=>i).filter(i=>points[i][0]>=l.o[0]+l.lo[0]&&points[i][0]<=l.o[0]+l.hi[0]&&points[i][2]>=l.o[2]+l.lo[2]&&points[i][2]<=l.o[2]+l.hi[2]);if(!near.length)continue;
    const f=[`${LEVELS}/${l.n}/level.cform`,`${SRC}/${l.n}/gamedata/levels/${l.n}/level.cform`].find(p=>fs.existsSync(p)),b=fs.readFileSync(f),nv=b.readUInt32LE(4),nt=b.readUInt32LE(8),V=new Float32Array(b.buffer.slice(b.byteOffset+36,b.byteOffset+36+nv*12)),T=new Uint32Array(b.buffer.slice(b.byteOffset+36+nv*12,b.byteOffset+36+nv*12+nt*16));
    let cut=null;const c=`${HOME}/${l.n}.cut`;if(fs.existsSync(c)){const d=fs.readFileSync(c),k=d.readUInt32LE(0);cut=d.subarray(8+((k+7)>>3));}
    const cells=new Map();for(const i of near){const k=`${Math.floor((points[i][0]-l.o[0])/8)},${Math.floor((points[i][2]-l.o[2])/8)}`;if(!cells.has(k))cells.set(k,[]);cells.get(k).push(i);}
    for(let t=0;t<nt;t++){const [a,q,r]=[T[t*4]*3,T[t*4+1]*3,T[t*4+2]*3],x0=Math.min(V[a],V[q],V[r]),x1=Math.max(V[a],V[q],V[r]),z0=Math.min(V[a+2],V[q+2],V[r+2]),z1=Math.max(V[a+2],V[q+2],V[r+2]);
        for(let cx=Math.floor(x0/8);cx<=Math.floor(x1/8);cx++)for(let cz=Math.floor(z0/8);cz<=Math.floor(z1/8);cz++){const g=cells.get(`${cx},${cz}`);if(!g)continue;for(const i of g){const x=points[i][0]-l.o[0],z=points[i][2]-l.o[2],d=(V[q+2]-V[r+2])*(V[a]-V[r])+(V[r]-V[q])*(V[a+2]-V[r+2]);if(!d)continue;const u=((V[q+2]-V[r+2])*(x-V[r])+(V[r]-V[q])*(z-V[r+2]))/d,v=((V[r+2]-V[a+2])*(x-V[r])+(V[a]-V[r])*(z-V[r+2]))/d;if(u<-1e-4||v<-1e-4||u+v>1.0001)continue;const y=u*V[a+1]+v*V[q+1]+(1-u-v)*V[r+1]+l.o[1],gone=cut&&(cut[t>>3]>>(t&7)&1);best[i].push({y,n:l.n,gone:!!gone,m:T[t*4+3]&0x3fff});}}}
}
if(ONE)console.log(best[0].sort((a,b)=>b.y-a.y));
else{const bad=points.map((p,i)=>[p,best[i].filter(h=>!h.gone&&h.y<p[1]+1&&h.y>p[1]-3).length,best[i]]).filter(e=>!e[1]);console.log('crossroads',points.length,'without ground',bad.length);for(const [p,,h] of bad.slice(0,40))console.log(p.map(v=>v.toFixed(1)).join(' '),h.sort((a,b)=>Math.abs(a.y-p[1])-Math.abs(b.y-p[1])).slice(0,3).map(e=>`${e.n} ${e.y.toFixed(1)}${e.gone?' hidden':''}`).join(' | '));}
