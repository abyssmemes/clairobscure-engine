// Grass of the whole world in squares of 896 m with a wide margin, so that it never ends at a border.
//   node tools/world-grass-all.mjs <unpacked locations> <world.json> <work folder> <game data folder>
import fs from 'node:fs';
import {spawn} from 'node:child_process';
import {CELL,X0,Z0,NX,NZ} from './world-cut.mjs';
import {biomes} from './world-biome.mjs';
const [SRC,WORLD,TMP,OUT,ONE]=process.argv.slice(2),W=JSON.parse(fs.readFileSync(WORLD,'utf8')).locations,names=Object.keys(W);
const list=fs.readdirSync(`${OUT}/levels`).filter(n=>/^land_\d/.test(n)&&(!process.env.LAND_ONLY||process.env.LAND_ONLY.split(',').includes(n.slice(5))));
if(!ONE){
    const queue=[...list],next=()=>new Promise(ok=>{const t=queue.shift();if(!t)return ok();const p=spawn(process.execPath,['--max-old-space-size=2500',...process.argv.slice(1,6),t],{stdio:'inherit'});p.on('exit',c=>{if(c){console.log('failed',t);process.exitCode=1;}next().then(ok);});});
    await Promise.all([1,2,3,4,5].map(next));process.exit();
}
const [ti,tj]=ONE.slice(5).split('_').map(Number),SIZE=896,EDGE=120,OX=X0+ti*SIZE,OZ=Z0+tj*SIZE,n=(SIZE+EDGE*2)/2,sx0=(OX-EDGE)/2,sz0=(OZ-EDGE)/2;
const read=(f,A)=>{const b=fs.readFileSync(`${TMP}/${f}`);return new A(b.buffer,b.byteOffset,b.length/A.BYTES_PER_ELEMENT);};
const Y=read('height.bin',Float32Array),known=read('known.bin',Uint8Array),own=read('own.bin',Uint8Array),kind=read('kind.bin',Uint8Array),road=read('road.bin',Float32Array),cover=read('cover.bin',Uint8Array),B=biomes(W,own,read('dist.bin',Float32Array));
const chunks=(d,s=0,e=d.length)=>{const r=[];while(s+8<=e){const id=d.readUInt32LE(s)&0x7fffffff,k=d.readUInt32LE(s+4);r.push({id,s:s+8,e:s+8+k});s+=8+k;}return r;};
const loaded=new Map(),load=i=>{if(loaded.has(i))return loaded.get(i);const N=names[i],d=fs.readFileSync(`${SRC}/${N}/gamedata/levels/${N}/level.details`),t=chunks(d),h=t.find(c=>c.id===0).s,o=t.find(c=>c.id===1),s=t.find(c=>c.id===2).s,r={N,d,s,ox:d.readInt32LE(h+8),oz:d.readInt32LE(h+12),w:d.readUInt32LE(h+16),h:d.readUInt32LE(h+20),objects:chunks(d,o.s,o.e),dx:Math.round(W[N].offset[0]/2),dz:Math.round(W[N].offset[2]/2),up:W[N].offset[1]};loaded.set(i,r);return r;};
// A square holds 62 sorts. The first pass counts them, the most frequent get places and a rare one becomes the most frequent sort of its location.
const objects=[],index=new Map(),lost=new Set(),uses=new Map();let counting=true;
const object=(L,id)=>{const k=`${L.N}.${id}`;if(counting){uses.set(k,(uses.get(k)||0)+1);return 0;}let r=index.get(k);if(r!==undefined)return r;const c=L.objects.find(e=>e.id===id);if(!c||!chosen.has(k)){lost.add(k);const near=[...chosen].find(e=>e.startsWith(L.N+'.'));r=c&&near?object(L,Number(near.slice(L.N.length+1))):63;index.set(k,r);return r;}
    // shader and texture names, the texture stays with its location
    let p=L.d.indexOf(0,c.s)+1;const sh=L.d.subarray(c.s,p),q=L.d.indexOf(0,p)+1,tex=L.d.toString('latin1',p,q-1),body=L.d.subarray(q,c.e),full=/\\/.test(tex)?tex:`${L.N}\\${tex}`;
    r=objects.push(Buffer.concat([sh,Buffer.from(full+'\0','latin1'),body]))-1;index.set(k,r);return r;};
const out=Buffer.alloc(n*n*16);const EMPTY=(63n<<20n)|(63n<<26n)|(63n<<32n)|(63n<<38n);
const place=(o,v,pal,y0,y1)=>{ // 12 bits base from -200 m by 20 cm, 8 bits height by 10 cm
    const b=Math.max(0,Math.min(4095,Math.floor((y0+200)/.2))),h=Math.max(0,Math.min(255,Math.ceil((y1-(b*.2-200))/.1)));out.writeBigUInt64LE(v&~0xfffffn|BigInt(b)|BigInt(h)<<12n,o);if(pal)pal.copy(out,o+8);else out.fill(0,o+8,o+16);};
const slot=(L,i)=>{const p=L.s+i*16;return L.d.readBigUInt64LE(p);},ids=v=>[20n,26n,32n,38n].map(s=>Number(v>>s&63n));
const remap=(L,v)=>{const e=ids(v).map(i=>i===63?63:object(L,i));let r=v&~((1n<<44n)-(1n<<20n));e.forEach((i,k)=>{r|=BigInt(i)<<BigInt(20+k*6);});return r;};
// what grows on the open land: like the meadows of the nearest location. The choice depends only on the place, so squares agree where they overlap.
const rich=names.map((N,i)=>i).filter(i=>!/hospital|rostok|stancia_2/.test(names[i])),centre=i=>{const o=W[names[i]].offset,w=W[names[i]].walk;return [(w[0]+w[2])/2+o[0],(w[1]+w[3])/2+o[2]];};
const model=names.map((N,i)=>rich.includes(i)?i:rich.map(k=>[Math.hypot(centre(k)[0]-centre(i)[0],centre(k)[1]-centre(i)[1]),k]).sort((a,b)=>a[0]-b[0])[0][1]);
// A sample may come from under a tree or a wall, but here it grows under the open sky.
const open=v=>{const s=v>>44n&15n,h=v>>48n&15n;return v&~(255n<<44n)|(s<7n?7n:s)<<44n|(h<9n?9n:h)<<48n;};
const hash=(i,j)=>{let h=Math.imul(i,374761393)+Math.imul(j,668265263)|0;h=Math.imul(h^h>>>13,1274126177);return (h^h>>>16)>>>0;};
// Grey sorts look blue under the open sky.
const grey={l12_stancia:[12],l12_stancia_2:[12],k02_trucks_cemetery:[6]};
const meadows=new Map(),meadowOf=k=>{if(meadows.has(k))return meadows.get(k);const M=load(k),meadow=[],count=M.w*M.h;
    for(let k=0;k<200000&&meadow.length<4000;k++){const i=Math.floor(((k*2654435761)>>>0)/4294967296*count),v=slot(M,i);if(ids(v).filter(e=>e!==63).length>1&&M.d.readBigUInt64LE(M.s+i*16+8)!==0n)meadow.push(i);}
    // few sorts, so that places remain for the grass of the locations
    const often=new Map();for(const i of meadow)for(const e of ids(slot(M,i)))if(e!==63)often.set(e,(often.get(e)||0)+1);const best=new Set([...often].filter(e=>!grey[M.N]?.includes(e[0])).sort((a,b)=>b[1]-a[1]).slice(0,8).map(e=>e[0])),field=meadow.filter(i=>ids(slot(M,i)).every(e=>e===63||best.has(e)));
    // height of a sort in metres at its largest
    const tall=new Map();for(const e of best){const c=M.objects.find(o=>o.id===e),q=M.d.indexOf(0,M.d.indexOf(0,c.s)+1)+1,k=M.d.readUInt32LE(q+12);let h=0;for(let i=0;i<k;i++)h=Math.max(h,M.d.readFloatLE(q+20+i*20+4));tall.set(e,h*M.d.readFloatLE(q+8));}
    const top=i=>Math.max(...ids(slot(M,i)).filter(e=>e!==63).map(e=>tall.get(e))),order=field.map(i=>[top(i),i]).sort((a,b)=>a[0]-b[0]).map(e=>e[1]);
    const r={M,order,low:order.slice(0,Math.ceil(order.length*.35))};meadows.set(k,r);return r;};
const soft=t=>t*t*(3-2*t),noise=(x,z)=>{const i=Math.floor(x),j=Math.floor(z),u=soft(x-i),v=soft(z-j),h=(a,b)=>hash(a,b)/4294967296;return (h(i,j)*(1-u)+h(i+1,j)*u)*(1-v)+(h(i,j+1)*(1-u)+h(i+1,j+1)*u)*v;};
let kept=0,grown=0,chosen=new Set();
for(const pass of [0,1]){if(pass){chosen=new Set([...uses].sort((a,b)=>b[1]-a[1]).slice(0,62).map(e=>e[0]));counting=false;kept=grown=0;}
for(let j=0;j<n;j++)for(let i=0;i<n;i++){const o=(j*n+i)*16,x=(sx0+i)*2,z=(sz0+j)*2,ci=Math.floor((x+1-X0)/CELL),cj=Math.floor((z+1-Z0)/CELL);let done=false;
    if(ci>=0&&cj>=0&&ci<NX-1&&cj<NZ-1){const q=cj*NX+ci,all=known[q]&&known[q+1]&&known[q+NX]&&known[q+NX+1];
        if(all||(cover[q]&7)>1){const L=load(own[q]),a=sx0+i-L.dx+L.ox,b=sz0+j-L.dz+L.oz;if(a>=0&&b>=0&&a<L.w&&b<L.h){const p=b*L.w+a,v=slot(L,p);if(ids(v).some(e=>e!==63)){const y0=Number(v&0xfffn)*.2-200,y1=y0+Number(v>>12n&255n)*.1;place(o,remap(L,v),L.d.subarray(L.s+p*16+8,L.s+p*16+16),y0+L.up,y1+L.up);kept++;done=true;}}}
        else if(kind[q]!==4&&road[q]>2.5){// meadows of the neighbours pass into each other in clumps
            const {M,order,low}=meadowOf(model[names.indexOf(B.names[B.pick(x,z,hash(sx0+i+7,sz0+j)/4294967296)])]);
            const h=hash(sx0+i,sz0+j),k=kind[q];// tall grass grows in patches, low grass between them and along the roads
            const patch=noise(x/22,z/22)*.65+noise(x/7+50,z/7)*.35,high=patch>.55&&road[q]>7&&k!==3;
            if(h%100<(k===3?35:high?90:patch<.33?25:70)){const from=high?order:low,p=from[(h>>>8)%from.length],v=slot(M,p),c=[Y[q],Y[q+1],Y[q+NX],Y[q+NX+1]];place(o,open(remap(M,v)),M.d.subarray(M.s+p*16+8,M.s+p*16+16),Math.min(...c)-.3,Math.max(...c)+.3);grown++;done=true;}}}
    if(!done)place(o,EMPTY,null,0,0);}}
const chunk=(id,b)=>{const h=Buffer.alloc(8);h.writeUInt32LE(id);h.writeUInt32LE(b.length,4);return Buffer.concat([h,b]);},H=Buffer.alloc(24);
H.writeUInt32LE(3);H.writeUInt32LE(objects.length,4);H.writeInt32LE(EDGE/2,8);H.writeInt32LE(EDGE/2,12);H.writeUInt32LE(n,16);H.writeUInt32LE(n,20);
fs.writeFileSync(`${OUT}/levels/${ONE}/level.details`,Buffer.concat([chunk(0,H),chunk(1,Buffer.concat(objects.map((b,i)=>chunk(i,b)))),chunk(2,out)]));
console.log(ONE,'sorts',objects.length,'kept',kept,'grown',grown,lost.size?`replaced ${lost.size}`:'');
