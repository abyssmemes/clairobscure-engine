// Looks for holes and steps in the ground of the one world, by the collision the game reads.
//   node tools/world-check-seams.mjs <unpacked locations> <world folder: *.cut, world.ltx> <levels folder> <land folder> [report.json]
// height.bin says where the ground should be. In every 2 m square the nearest surface to it is taken.
import fs from 'node:fs';
import {CELL,X0,Z0,NX,NZ} from './world-cut.mjs';
const [SRC,HOME,LEVELS,LAND,OUT]=process.argv.slice(2),S=2,K=CELL/S,W=NX*K,D=NZ*K,N=W*D;
const read=(n,T)=>{const b=fs.readFileSync(`${LAND}/${n}`);return new T(b.buffer,b.byteOffset,b.length/T.BYTES_PER_ELEMENT);};
const H=read('height.bin',Float32Array),dist=read('dist.bin',Float32Array),water=read('water.bin',Uint8Array),known=read('known.bin',Uint8Array);
const list=fs.readFileSync(`${HOME}/world.ltx`,'latin1').replaceAll('\r\n','\n').split('\n[').map(s=>({n:s.replace(/^\[/,'').split(']')[0].trim(),o:s.match(/^offset = (.*)$/m)?.[1].split(',').map(Number)})).filter(l=>l.o);
// Heights are kept in the corners of the 4 m squares.
const want=new Float32Array(N);for(let j=0;j<D;j++)for(let i=0;i<W;i++){const x=(i+.5)/K,z=(j+.5)/K,a=Math.min(NX-2,x|0),b=Math.min(NZ-2,z|0),u=x-a,v=z-b,q=b*NX+a;want[j*W+i]=(H[q]*(1-u)+H[q+1]*u)*(1-v)+(H[q+NX]*(1-u)+H[q+NX+1]*u)*v;}
const got=new Float32Array(N).fill(1e9),who=new Uint8Array(N).fill(255),wall=new Uint8Array(N),SOIL=new Set([7,8,10,15,16,93,94]);
list.forEach((l,k)=>{
    const f=[`${LEVELS}/${l.n}/level.cform`,`${SRC}/${l.n}/gamedata/levels/${l.n}/level.cform`].find(p=>fs.existsSync(p));if(!f)return;
    const b=fs.readFileSync(f),nv=b.readUInt32LE(4),nt=b.readUInt32LE(8),V=new Float32Array(b.buffer.slice(b.byteOffset+36,b.byteOffset+36+nv*12)),T=new Uint32Array(b.buffer.slice(b.byteOffset+36+nv*12,b.byteOffset+36+nv*12+nt*16));
    let cut=null;const c=`${HOME}/${l.n}.cut`;if(fs.existsSync(c)){const d=fs.readFileSync(c);cut=d.subarray(8+((d.readUInt32LE(0)+7)>>3));}
    const ox=(l.o[0]-X0)/S-.5,oz=(l.o[2]-Z0)/S-.5,oy=l.o[1];
    for(let t=0;t<nt;t++){if(cut&&(cut[t>>3]>>(t&7)&1))continue;const a=T[t*4]*3,q=T[t*4+1]*3,r=T[t*4+2]*3,ax=V[a]/S+ox,az=V[a+2]/S+oz,qx=V[q]/S+ox,qz=V[q+2]/S+oz,rx=V[r]/S+ox,rz=V[r+2]/S+oz;
        const x0=Math.max(0,Math.ceil(Math.min(ax,qx,rx))),x1=Math.min(W-1,Math.floor(Math.max(ax,qx,rx))),z0=Math.max(0,Math.ceil(Math.min(az,qz,rz))),z1=Math.min(D-1,Math.floor(Math.max(az,qz,rz)));if(x0>x1||z0>z1)continue;
        const d=(qz-rz)*(ax-rx)+(rx-qx)*(az-rz);if(Math.abs(d)<1e-7)continue;
        for(let z=z0;z<=z1;z++)for(let x=x0;x<=x1;x++){const u=((qz-rz)*(x-rx)+(rx-qx)*(z-rz))/d,v=((rz-az)*(x-rx)+(ax-rx)*(z-rz))/d;if(u<-1e-4||v<-1e-4||u+v>1.0001)continue;const y=u*V[a+1]+v*V[q+1]+(1-u-v)*V[r+1]+oy,i=z*W+x;if(Math.abs(y-want[i])<Math.abs(got[i]-want[i])){got[i]=y;who[i]=k;wall[i]=SOIL.has(T[t*4+3]&0x3fff)?0:(T[t*4+3]&0x3fff)===4?1:2;}}}
});
// Walls and roofs inside of a location are steps by right.
const built=q=>known[(q/W/K|0)*NX+(q%W/K|0)];
const mark=new Uint8Array(N),size=new Float32Array(N);
for(let j=1;j<D-1;j++)for(let i=1;i<W-1;i++){const q=j*W+i;if(want[q]!==want[q])continue;
    if(who[q]===255){mark[q]=1;continue;}
    for(const e of [1,W]){const r=q+e;if(who[r]===255||who[r]===who[q]||want[r]!==want[r]||built(q)&&built(r))continue;const h=Math.abs(got[r]-got[q]),slope=Math.abs(want[r]-want[q]);// a house or a rock stands on the land by right, and asphalt high above it is a roof
        const up=got[r]>got[q]?r:q;if(wall[up]&&(wall[up]>1||h>4))continue;if(h>1&&h>slope+.8){mark[q]=2;size[q]=h;}}}
// Neighbouring bad squares are one place.
const seen=new Uint8Array(N),places=[];for(let s=0;s<N;s++){if(!mark[s]||seen[s])continue;const g=[s],m=mark[s];seen[s]=1;for(let h=0;h<g.length;h++){const x=g[h]%W,z=g[h]/W|0;for(let b=-3;b<=3;b++)for(let a=-3;a<=3;a++){const i=x+a,j=z+b,r=j*W+i;if(i>=0&&j>=0&&i<W&&j<D&&!seen[r]&&mark[r]===m){seen[r]=1;g.push(r);}}}
    let x=0,z=0,h=0,edge=0,w=new Set();for(const q of g){x+=q%W;z+=q/W|0;h=Math.max(h,size[q]);const i=q%W,j=q/W|0;if(i<3||j<3||i>W-4||j>D-4)edge=1;for(const e of [0,1,-1,W,-W])if(who[q+e]!==255)w.add(list[who[q+e]].n);}
    const mid=g.reduce((b,q)=>{const d=Math.hypot(q%W-x/g.length,(q/W|0)-z/g.length);return d<b[0]?[d,q]:b;},[1e9,0])[1];
    places.push({kind:m===1?'hole':'step',squares:g.length,x:X0+(mid%W+.5)*S,z:Z0+((mid/W|0)+.5)*S,y:+want[mid].toFixed(1),h:+h.toFixed(1),edge,water:water[(mid/W/K|0)*NX+((mid%W)/K|0)],who:[...w].slice(0,4)});}
places.sort((a,b)=>b.squares*(b.h||4)-a.squares*(a.h||4));
for(const k of ['hole','step']){const l=places.filter(p=>p.kind===k);console.log(k,'places',l.length,'area, m2',l.reduce((s,p)=>s+p.squares*S*S,0));for(const p of l.slice(0,30))console.log(`  ${p.squares*S*S} m2 at ${p.x} ${p.y} ${p.z}${p.h?` up to ${p.h} m`:''}${p.edge?' EDGE':''} ${p.who.join(' ')}`);}
if(OUT)fs.writeFileSync(OUT,JSON.stringify(places));
