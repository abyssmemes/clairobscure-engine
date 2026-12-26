// Run world-cover.mjs first. Builds the land between the locations as compiled locations of its own, 896 m each.
//   node tools/world-tiles.mjs <unpacked locations> <world.json> <work folder> <global map, rgba dds> <game data folder> <sample .thm>
import fs from 'node:fs';
import {spawn} from 'node:child_process';
import {CELL,X0,Z0,NX,NZ} from './world-cut.mjs';
import {biomes,nature} from './world-biome.mjs';
const [SRC,WORLD,TMP,MAP,OUT,THM,ONE]=process.argv.slice(2),W=JSON.parse(fs.readFileSync(WORLD,'utf8')).locations,names=Object.keys(W).filter(n=>!n.startsWith('land_')),N=NX*NZ;
const T=224,TX=NX/T,TZ=NZ/T,SIZE=T*CELL,PATCH=28,LOW=16; // patches of 112 m
const read=(n,A)=>{const b=fs.readFileSync(`${TMP}/${n}`);return new A(b.buffer,b.byteOffset,b.length/A.BYTES_PER_ELEMENT);};
const clamp=(v,a,b)=>v<a?a:v>b?b:v,smooth=t=>{t=clamp(t,0,1);return t*t*(3-2*t);},lerp=(a,b,t)=>a+(b-a)*t;
const chunk=(id,...p)=>{const n=p.reduce((s,b)=>s+b.length,0),h=Buffer.alloc(8);h.writeUInt32LE(id);h.writeUInt32LE(n,4);return Buffer.concat([h,...p]);},u32=(...v)=>{const b=Buffer.alloc(v.length*4);v.forEach((x,i)=>b.writeUInt32LE(x>>>0,i*4));return b;},f32=(...v)=>{const b=Buffer.alloc(v.length*4);v.forEach((x,i)=>b.writeFloatLE(x,i*4));return b;};
const chunks=(d,s=0,e=d.length)=>{const r=[];while(s+8<=e){const id=d.readUInt32LE(s)&0x7fffffff,k=d.readUInt32LE(s+4);r.push({id,s:s+8,e:s+8+k});s+=8+k;}return r;};
if(!ONE){
    const known=read('known.bin',Uint8Array),solid=read('solid.bin',Uint8Array),list=[];
    for(let j=0;j<TZ;j++)for(let i=0;i<TX;i++){let n=0;for(let b=0;b<T;b++)for(let a=0;a<T;a++){const q=(j*T+b)*NX+i*T+a;if(!known[q])n++;}if(n>200)list.push(`${i}_${j}`);}
    const only=process.env.LAND_ONLY?.split(',');if(only)list.splice(0,list.length,...list.filter(t=>only.includes(t)));// the others stay as they are
    const queue=[...list],done=[],next=()=>new Promise(ok=>{const t=queue.shift();if(!t)return ok();const p=spawn(process.execPath,['--max-old-space-size=3000',...process.argv.slice(1,8),t],{stdio:['ignore','pipe','inherit']});let s='';p.stdout.on('data',d=>s+=d);p.on('exit',c=>{if(c){console.log('failed',t);process.exitCode=1;}else done.push(JSON.parse(s.trim().split('\n').at(-1)));next().then(ok);});});
    await Promise.all([1,2,3,4].map(next));
    // the list of the engine: the locations first, then the land
    const file=`${OUT}/levels/l01_escape/world.ltx`;let text=fs.readFileSync(file,'latin1');text=text.split(/(?=\r\n\[)/).filter(s=>{const n=s.match(/^\r\n\[(land_[^\]]+)\]/)?.[1];return !n||only&&!done.some(t=>t.name===n);}).join('');done.sort((a,b)=>a.name<b.name?-1:1);const f=v=>v.map(x=>+x.toFixed(3)).join(', ');
    for(const t of done)text+=`\r\n[${t.name}]\r\noffset = ${f(t.offset)}\r\nbounds_min = ${f(t.min)}\r\nbounds_max = ${f(t.max)}\r\nwalk = 0, 0, ${SIZE}, ${SIZE}\r\nvertices = ${t.vertices}\r\ntriangles = ${t.triangles}\r\nsectors = 1\r\noutdoor = 0\r\n`;
    fs.writeFileSync(file,text,'latin1');const sum=k=>done.reduce((s,t)=>s+t[k],0);
    console.log('land',done.length,'pieces, ground squares',sum('squares'),'trees',sum('trees'),'bushes',sum('bushes'),'reeds',sum('reeds'),'visuals',sum('visuals'),'triangles for collision',sum('triangles'));
    process.exit();
}
const [ti,tj]=ONE.split('_').map(Number),name=`land_${ONE}`,I0=ti*T,J0=tj*T,OX=X0+I0*CELL,OZ=Z0+J0*CELL;
const Y=read('height.bin',Float32Array),kind=read('kind.bin',Uint8Array),known=read('known.bin',Uint8Array),solid=read('solid.bin',Uint8Array),cover=read('cover.bin',Uint8Array),firm=q=>(cover[q]&7)>=4,road=read('road.bin',Float32Array),waterOf=read('water.bin',Uint8Array),own=read('own.bin',Uint8Array),dist=read('dist.bin',Float32Array),warp=read('warp.bin',Float32Array),land=JSON.parse(fs.readFileSync(`${TMP}/land.json`,'utf8'));
let seed=(ti*73856093^tj*19349663)>>>0||1;const rnd=()=>{seed^=seed<<13;seed>>>=0;seed^=seed>>>17;seed^=seed<<5;seed>>>=0;return seed/4294967296;};
const Q=(i,j)=>clamp(j,0,NZ-1)*NX+clamp(i,0,NX-1);
const height=(x,z)=>{const i=clamp((x-X0)/CELL,0,NX-1.001),j=clamp((z-Z0)/CELL,0,NZ-1.001),a=i|0,b=j|0,c=i-a,d=j-b,q=b*NX+a;return lerp(lerp(Y[q],Y[q+1],c),lerp(Y[q+NX],Y[q+NX+1],c),d);};
// the look of the nearest location decides what grows here
let near={d:1e9};for(const n of names){const o=W[n].offset,w=W[n].walk,d=Math.hypot(OX+SIZE/2-(w[0]+w[2])/2-o[0],OZ+SIZE/2-(w[1]+w[3])/2-o[2]);if(d<near.d)near={n,d};}
const B=biomes(W,own,dist);
// --- shaders
const shaders=[''],shader=s=>{let i=shaders.indexOf(s);if(i<0)i=shaders.push(s)-1;return i;};
const GROUND={l10_red_forest:'levels\\red_forest_grass',l10_radar:'levels\\radar_grass',l10_limansk:'levels\\limansk_grass',l07_military:'levels\\military_grass',l02_garbage:'levels\\garbage_grass',l03_agroprom:'levels\\agroprom_grass',l04_darkvalley:'levels\\darkvalley_grass',jupiter:'levels\\jupiter_grass',pripyat:'levels\\pripyat_grass',l11_pripyat:'levels\\pripyat_grass',l05_bar:'levels\\bar_grass',l06_rostok:'levels\\bar_grass'};
const ground=shader(`${GROUND[near.n]??'levels\\escape_grass'}/terrain\\${name},terrain\\land_lm`);
const vbs=[],ibs=[]; // {decl, stride, parts:[Buffer], count}
const visuals=[],put=(type,sh,box,...parts)=>{const c=[0,1,2].map(k=>(box[k]+box[k+3])/2),r=Math.hypot(box[3]-c[0],box[4]-c[1],box[5]-c[2]),h=Buffer.alloc(44);h[0]=4;h[1]=type;h.writeUInt16LE(sh,2);[...box,...c,r].forEach((v,k)=>h.writeFloatLE(v,4+k*4));visuals.push([chunk(1,h),...parts]);return visuals.length-1;};
const cv=[],ct=[],mats=JSON.parse(fs.readFileSync(`${TMP}/materials.json`,'utf8')),mat=n=>+Object.keys(mats).find(k=>mats[k]==='materials\\'+n),M={1:mat('grass'),2:mat('grass'),3:mat('earth'),4:mat('sand'),5:mat('gravel')};
// --- ground
const decl=e=>{const b=Buffer.alloc(e.length*8+8);e.forEach(([us,off,ty,ix=0],i)=>{b.writeUInt16LE(off,i*8+2);b[i*8+4]=ty;b[i*8+6]=us;b[i*8+7]=ix;});b.writeUInt16LE(255,e.length*8);b[e.length*8+4]=17;return b;};
const gv={decl:decl([[0,0,2],[3,12,4],[6,16,4],[7,20,4],[5,24,6],[5,28,6,1]]),stride:32,parts:[],count:0},gi={parts:[],count:0};vbs.push(gv);ibs.push(gi);
// Ground that can be walked on but was drawn by a hill that is gone: only the picture is missing.
// Where the ground of a location ends in the air above ours the step between them is drawn too.
const step=(i,j,c)=>{const y=c.map(q=>Y[q]),d=Math.max(...y)-Math.min(...y);if(d<2.5)return false;if(!c.every(q=>known[q]))return firm(c[0])&&dist[c[0]]<110;/* a wall of one location is no step between two */if(d>=6&&own[c[y.indexOf(Math.max(...y))]]===own[c[y.indexOf(Math.min(...y))]])return false;for(let b=-1;b<=2;b++)for(let e=-1;e<=2;e++){const q=Q(i+e,j+b);if(known[q]&&own[q]!==own[c[0]])return true;}return false;};
const bound=q=>known[q],/* a wall of a house is no hole */hole=(i,j)=>{if(cover[Q(i,j)]>=16)return false;const c=[Q(i,j),Q(i+1,j),Q(i,j+1),Q(i+1,j+1)],y=c.map(q=>Y[q]);return c.every(bound)&&Math.max(...y)-Math.min(...y)<6;},square=(i,j)=>{const c=[Q(i,j),Q(i+1,j),Q(i,j+1),Q(i+1,j+1)];if(hole(i,j)||step(i,j,c))return 3;if(firm(c[0])&&dist[c[0]]<110&&!c.every(q=>!known[q]&&dist[q]>60))return c.some(bound)&&!c.every(bound)?2:0;if(!c.every(bound))return 1;
    // one more ring under the edge of the location closes the cracks, but does not climb the walls
    {const y=c.map(q=>Y[q]);if(Math.max(...y)-Math.min(...y)>=15)return 0;}
    for(let b=-1;b<=1;b++)for(let a=-1;a<=1;a++){const e=[Q(i+a,j+b),Q(i+a+1,j+b),Q(i+a,j+b+1),Q(i+a+1,j+b+1)];if(!e.every(bound)&&!firm(e[0])||hole(i+a,j+b))return 2;}return 0;};
const deep=(i,j)=>{if(!known[Q(i,j)])return 0;for(let b=-1;b<=0;b++)for(let a=-1;a<=0;a++)if(square(i+a,j+b)&1)return 0;return .7;};
const at=(i,j)=>Y[Q(i,j)]-deep(i,j),normal=(i,j)=>{const x=(Y[Q(i-1,j)]-Y[Q(i+1,j)])/(2*CELL),z=(Y[Q(i,j-1)]-Y[Q(i,j+1)])/(2*CELL),l=Math.hypot(x,1,z);return [x/l,1/l,z/l];};
const pack=(b,o,v,w)=>{b[o]=clamp(Math.round((v[2]+1)*127.5),0,255);b[o+1]=clamp(Math.round((v[1]+1)*127.5),0,255);b[o+2]=clamp(Math.round((v[0]+1)*127.5),0,255);b[o+3]=w;};
let squares=0;const roots=[];
for(let pj=0;pj<T/PATCH;pj++)for(let pi=0;pi<T/PATCH;pi++){
    const ids=new Map(),v=[],t=[],vertex=(i,j)=>{const k=j*10000+i;let r=ids.get(k);if(r===undefined){ids.set(k,r=v.length);v.push([i,j]);}return r;};
    for(let b=0;b<PATCH;b++)for(let a=0;a<PATCH;a++){const i=I0+pi*PATCH+a,j=J0+pj*PATCH+b;if(!square(i,j))continue;squares++;
        const p=vertex(i,j),q=vertex(i+1,j),r=vertex(i,j+1),s=vertex(i+1,j+1),m=M[kind[Q(i,j)]],f=Math.abs(at(i,j)-at(i+1,j+1))<Math.abs(at(i+1,j)-at(i,j+1));
        for(const e of f?[[p,r,s],[p,s,q]]:[[p,r,q],[q,r,s]]){if(!(cover[Q(i,j)]&128))t.push(e);if(square(i,j)!==3||!(cover[Q(i,j)]&8))ct.push([cv.length+e[0],cv.length+e[1],cv.length+e[2],m]);}}
    if(!t.length){for(const [i,j] of v)cv.push([(i-I0)*CELL,at(i,j),(j-J0)*CELL]);continue;}
    const b=Buffer.alloc(v.length*32),box=[1e9,1e9,1e9,-1e9,-1e9,-1e9];
    v.forEach(([i,j],k)=>{const o=k*32,x=(i-I0)*CELL,z=(j-J0)*CELL,y=at(i,j),n=normal(i,j),tl=Math.hypot(n[0],n[1]);[x,y,z].forEach((c,e)=>{b.writeFloatLE(c,o+e*4);box[e]=Math.min(box[e],c);box[e+3]=Math.max(box[e+3],c);});cv.push([x,y,z]);
        const T0=[n[1]/tl,-n[0]/tl,0],B0=[n[1]*T0[2]-n[2]*T0[1],n[2]*T0[0]-n[0]*T0[2],n[0]*T0[1]-n[1]*T0[0]],u=x/SIZE,w=1-z/SIZE,U=Math.min(1023.99,u*1024),V=Math.min(1023.99,w*1024),shade=clamp(205+n[1]*30,0,235);
        pack(b,o+12,n,shade);pack(b,o+16,T0,Math.floor((U-Math.floor(U))*255));pack(b,o+20,B0.map(c=>c*(B0[2]>0?-1:1)),Math.floor((V-Math.floor(V))*255));b.writeInt16LE(Math.floor(U),o+24);b.writeInt16LE(Math.floor(V),o+26);b.writeInt16LE(Math.min(32767,Math.round(u*32768)),o+28);b.writeInt16LE(Math.min(32767,Math.round(w*32768)),o+30);});
    const ib=Buffer.alloc(t.length*6);t.forEach((e,k)=>e.forEach((c,q)=>ib.writeUInt16LE(c,k*6+q*2)));
    roots.push(put(0,ground,box,chunk(21,u32(0,gv.count,v.length,0,gi.count,t.length*3))));gv.parts.push(b);gv.count+=v.length;gi.parts.push(ib);gi.count+=t.length*3;
}
// --- earth under the edges: the ground of a location ends in the air over the land, and the sky was seen under it
{
    const rims=fs.existsSync(`${TMP}/rims.bin`)?read('rims.bin',Float32Array):new Float32Array(0),groups=new Map(),hang=(p,q)=>{const x=(p[0]+q[0])/2-OX,z=(p[2]+q[2])/2-OZ;if(x<0||z<0||x>=SIZE||z>=SIZE)return;const k=(z/112|0)*100+(x/112|0);if(!groups.has(k))groups.set(k,[]);groups.get(k).push([p,q]);};
    for(let k=0;k<rims.length;k+=6){const e=rims.subarray(k,k+6),x=(e[0]+e[3])/2,z=(e[2]+e[5])/2,i=Math.floor((x-X0)/CELL),j=Math.floor((z-Z0)/CELL);if(i<I0||j<J0||i>=I0+T||j>=J0+T)continue;
        let near=false;for(let b=-1;b<=1&&!near;b++)for(let a=-1;a<=1;a++)if(square(i+a,j+b)){near=true;break;}
        // down to the land that lies deeper under the location
        const low=y=>y-1.1,a=low(height(e[0],e[2])),b=low(height(e[3],e[5]));if(near&&(e[1]>a+.35||e[4]>b+.35))hang([e[0],e[1],e[2],Math.min(a,e[1]-.05)],[e[3],e[4],e[5],Math.min(b,e[4]-.05)]);}
    for(const list of groups.values())for(let s=0;s<list.length;s+=8000){const l=list.slice(s,s+8000),b=Buffer.alloc(l.length*128),ib=Buffer.alloc(l.length*24),box=[1e9,1e9,1e9,-1e9,-1e9,-1e9];
        l.forEach(([p,q],k)=>{const c0=cv.length;[[p[0],p[1],p[2]],[q[0],q[1],q[2]],[p[0],p[3],p[2]],[q[0],q[3],q[2]]].forEach((c,e)=>{const o=(k*4+e)*32,x=c[0]-OX,z=c[2]-OZ,y=c[1];[x,y,z].forEach((w,a)=>{b.writeFloatLE(w,o+a*4);box[a]=Math.min(box[a],w);box[a+3]=Math.max(box[a+3],w);});cv.push([x,y,z]);
                // the light of the ground around, so that the edge does not catch the eye
                const L=Math.hypot(q[0]-p[0],q[2]-p[2])||1,down=e<2?0:(e===2?p[1]-p[3]:q[1]-q[3]),/* the picture goes on over the bend, or it is drawn out into stripes */u=clamp((x-(q[2]-p[2])/L*down)/SIZE,0,1),w=clamp(1-(z+(q[0]-p[0])/L*down)/SIZE,0,1),U=Math.min(1023.99,u*1024),V=Math.min(1023.99,w*1024);pack(b,o+12,[0,1,0],e<2?215:150);pack(b,o+16,[1,0,0],Math.floor((U-Math.floor(U))*255));pack(b,o+20,[0,0,1].map(a=>-a),Math.floor((V-Math.floor(V))*255));b.writeInt16LE(Math.floor(U),o+24);b.writeInt16LE(Math.floor(V),o+26);b.writeInt16LE(Math.min(32767,Math.round(u*32768)),o+28);b.writeInt16LE(Math.min(32767,Math.round(w*32768)),o+30);});
            [0,2,1,1,2,3,0,1,2,1,3,2].forEach((e,a)=>ib.writeUInt16LE(k*4+e,(k*12+a)*2));const m=M[3];ct.push([c0,c0+2,c0+1,m],[c0+1,c0+2,c0+3,m],[c0,c0+1,c0+2,m],[c0+1,c0+3,c0+2,m]);});
        roots.push(put(0,ground,box,chunk(21,u32(0,gv.count,l.length*4,0,gi.count,l.length*12))));gv.parts.push(b);gv.count+=l.length*4;gi.parts.push(ib);gi.count+=l.length*12;}
}
// --- ground of the locations that was hidden together with the hills behind it: only the triangles over an empty floor
if(fs.existsSync(`${TMP}/patches.json`)){
    const by=new Map();for(const e of JSON.parse(fs.readFileSync(`${TMP}/patches.json`,'utf8'))){if(!by.has(e.n))by.set(e.n,[]);by.get(e.n).push(e);}
    const STEP=[4,8,12,16,4,4,4,8,4,4,8,4,4];
    for(const [n,list] of by){const o=W[n].offset,w=W[n].walk;if(o[0]+w[0]-600>OX+SIZE||o[0]+w[2]+600<OX||o[2]+w[1]-600>OZ+SIZE||o[2]+w[3]+600<OZ)continue;
        const dir=`${SRC}/${n}/gamedata/levels/${n}`,d=fs.readFileSync(`${dir}/level`),g=fs.readFileSync(`${dir}/level.geom`),top=chunks(d),t3=top.find(c=>c.id===3),V=chunks(d,t3.s,t3.e),sh=[],vb=[],ib=[],mine=new Map();
        {const s=top.find(c=>c.id===2);let p=s.s+4;for(let i=0,k=d.readUInt32LE(s.s);i<k;i++){const e=d.indexOf(0,p);sh.push(d.toString('latin1',p,e));p=e+1;}}
        for(const c of chunks(g)){let q=c.s;if(c.id===9)for(let k=g.readUInt32LE(q),i=(q+=4,0);i<k;i++){let e=q,s=0;while(g.readUInt16LE(e)!==255){s=Math.max(s,g.readUInt16LE(e+2)+STEP[g[e+4]]);e+=8;}e+=8;const v=g.readUInt32LE(e);vb.push({decl:g.subarray(q,e),p:e+4,s});q=e+4+v*s;}
            if(c.id===10)for(let k=g.readUInt32LE(q),i=(q+=4,0);i<k;i++){ib.push(q+4);q+=4+g.readUInt32LE(q)*2;}}
        for(const {i,tris} of list){const c=chunks(d,V[i].s,V[i].e),h=c.find(e=>e.id===1).s,m=c.find(e=>e.id===21),[B,vs,,I,is]=[0,4,8,12,16].map(e=>d.readUInt32LE(m.s+e)),b=vb[B],sw=c.find(e=>e.id===6),P=ib[I]+(is+(sw?d.readUInt32LE(sw.s+20):0))*2;
            const ids=new Map(),rows=[],idx=[],box=[1e9,1e9,1e9,-1e9,-1e9,-1e9],place=v=>{const p=b.p+(vs+v)*b.s;return [0,1,2].map(e=>g.readFloatLE(p+e*4)+o[e]);};
            for(const k of tris){const T=[0,1,2].map(e=>g.readUInt16LE(P+(k*3+e)*2)),A=T.map(place),x=(A[0][0]+A[1][0]+A[2][0])/3-OX,z=(A[0][2]+A[1][2]+A[2][2])/3-OZ;if(x<0||z<0||x>=SIZE||z>=SIZE)continue;
                T.forEach((v,e)=>{let r=ids.get(v);if(r===undefined){ids.set(v,r=rows.length);const p=b.p+(vs+v)*b.s,row=Buffer.from(g.subarray(p,p+b.s)),a=[A[e][0]-OX,A[e][1],A[e][2]-OZ];a.forEach((w,q)=>{row.writeFloatLE(w,q*4);box[q]=Math.min(box[q],w);box[q+3]=Math.max(box[q+3],w);});rows.push(row);}idx.push(r);});}
            if(!idx.length)continue;let to=mine.get(B);if(!to){to={decl:Buffer.from(b.decl),stride:b.s,parts:[],count:0};mine.set(B,to);vbs.push(to);}
            const q=Buffer.alloc(idx.length*2);idx.forEach((v,k)=>q.writeUInt16LE(v,k*2));roots.push(put(0,shader(sh[d.readUInt16LE(h+2)]),box,chunk(21,u32(vbs.indexOf(to),to.count,rows.length,0,gi.count,idx.length))));to.parts.push(...rows);to.count+=rows.length;gi.parts.push(q);gi.count+=idx.length;}}
}
// --- trees: taken whole from the locations that have such a forest
// who gives how much to this piece, the few main ones: every one of them brings its own sorts of trees
const DONORS=[];{const sum=new Map();for(let z=28;z<SIZE;z+=56)for(let x=28;x<SIZE;x+=56){const q=Q(I0+(x>>2),J0+(z>>2));if(known[q])continue;for(const [k,w] of B.shares(OX+x,OZ+z))sum.set(k,(sum.get(k)||0)+w);}
    const all=[...sum.values()].reduce((a,b)=>a+b,0),main=[...sum].sort((a,b)=>b[1]-a[1]).filter(e=>e[1]>all*.03).slice(0,5);for(const [k,w] of main)DONORS.push({k,n:B.names[k],share:w/all});}
let trees=0,bushes=0,reedsGrown=0;
{
    const kinds=[],read1=D=>{
        const dir=`${SRC}/${D}/gamedata/levels/${D}`,d=fs.readFileSync(`${dir}/level`),t=chunks(d),get=i=>t.find(c=>c.id===i),sh=[];{let p=get(2).s+4;for(let i=0,k=d.readUInt32LE(get(2).s);i<k;i++){const e=d.indexOf(0,p);sh.push(d.toString('latin1',p,e));p=e+1;}}
        const vis=chunks(d,get(3).s,get(3).e),V=i=>vis[i].c??=chunks(d,vis[i].s,vis[i].e),head=i=>V(i).find(c=>c.id===1).s,G=new Map();
        for(let i=0;i<vis.length;i++){if(d[head(i)+1]!==6)continue;const l=V(i).find(c=>c.id===10).s,k=[...Array(d.readUInt32LE(l))].map((_,j)=>d.readUInt32LE(l+4+j*4));if(!k.length||!k.every(j=>d[head(j)+1]===7&&/lfo/.test(sh[d.readUInt16LE(head(j)+2)])))continue;const g=k.map(j=>V(j).find(c=>c.id===21).s);
            const key=g.map(p=>d.readUInt32LE(p)+'.'+d.readUInt32LE(p+4)).sort().join('|');let e=G.get(key);const h=head(i),b=[4,8,12,16,20,24].map(o=>d.readFloatLE(h+o)),hemi=d.readFloatLE(V(k[0]).find(c=>c.id===12).s+76);if(!e)G.set(key,e={n:0,best:-1});e.n++;if(hemi>e.best)Object.assign(e,{best:hemi,i,k,b,tri:g.reduce((s,p)=>s+d.readUInt32LE(p+20)/3,0),high:b[4]-b[1],wide:Math.max(b[3]-b[0],b[5]-b[2]),names:k.map(j=>sh[d.readUInt16LE(head(j)+2)]).join(' ')});}
        const all=[...G.values()].filter(e=>e.n>(G.size>40?8:3)&&(!/dead/.test(e.names)||/generators|stancia|radar/.test(D))),reed=e=>/kamish|kamysh|osoka/.test(e.names),high=all.filter(e=>e.high>13&&e.high<52&&e.wide<32&&e.tri<5200).sort((a,b)=>b.n-a.n),low=all.filter(e=>!reed(e)&&e.high>1.5&&e.high<11&&e.wide<15&&e.tri<700).sort((a,b)=>b.n-a.n),reeds=all.filter(e=>reed(e)&&e.high<7&&e.wide<9&&e.tri<800).sort((a,b)=>b.n-a.n),full=e=>({...e,D,dir,d,sh,V,head,tall:e.high>13});
        return {high:high.map(full),low:low.map(full),reeds:reeds.map(full)};
    };
    const flora=new Map(),of=D=>{if(!flora.has(D))flora.set(D,read1(D));return flora.get(D);},SETS=new Map();
    for(const e of DONORS){const own1=of(e.n),lender=nature(e.n).from,more=lender?of(lender):null,some=e.share>.45?[6,5]:e.share>.15?[4,3]:[3,2],set={};
        for(const [what,n] of [['high',some[0]],['low',some[1]],['reeds',3]]){set[what]=own1[what].slice(0,n);if(more&&what!=='reeds'&&set[what].length<n)set[what].push(...more[what].slice(0,n-set[what].length));}
        SETS.set(e.k,set);kinds.push(...set.high,...set.low,...set.reeds);}
    if(!DONORS.length){const s=of(near.n);SETS.set(-1,{high:s.high.slice(0,4),low:s.low.slice(0,3),reeds:[]});}
    // geometry of the chosen ones goes into this piece
    const store=new Map(),files=new Map();
    const take=K=>{if(K.ready)return;K.ready=[];let F=files.get(K.D);if(!F){const f=fs.openSync(`${K.dir}/level.geom`),at=(p,k)=>{const b=Buffer.alloc(k);fs.readSync(f,b,0,k,p);return b;},size=fs.fstatSync(f).size,vb=[],ib=[],S=[4,8,12,16,4,4,4,8,4,4,8,4,4];for(let p=0;p<size;){const h=at(p,8),id=h.readUInt32LE(0)&0x7fffffff,k=h.readUInt32LE(4);let q=p+8;if(id===9){const c=at(q,4).readUInt32LE(0);q+=4;for(let i=0;i<c;i++){const b=at(q,528);let e=0,s=0;while(b.readUInt16LE(e)!==255){s=Math.max(s,b.readUInt16LE(e+2)+S[b[e+4]]);e+=8;}e+=8;const v=b.readUInt32LE(e);vb.push({p:q+e+4,s,decl:b.subarray(0,e)});q+=e+4+v*s;}}if(id===10){const c=at(q,4).readUInt32LE(0);q+=4;for(let i=0;i<c;i++){ib.push(q+4);q+=4+at(q,4).readUInt32LE(0)*2;}}p+=8+k;}files.set(K.D,F={at,vb,ib});}
        for(const j of K.k){const g=K.V(j).find(c=>c.id===21).s,[v,vs,vn,i,is,ik]=[0,4,8,12,16,20].map(o=>K.d.readUInt32LE(g+o)),B=F.vb[v],id=`${K.D}.${v}.${vs}.${is}`;let r=store.get(id);if(!r){let n=vbs.findIndex((e,q)=>q&&e.stride===B.s&&e.decl.equals(B.decl)&&e.count+vn<65500);if(n<0){n=vbs.push({decl:Buffer.from(B.decl),stride:B.s,parts:[],count:0})-1;}
                if(!ibs[1])ibs.push({parts:[],count:0});const X=vbs[n],Z=ibs[1];r=[n,X.count,vn,1,Z.count,ik];X.parts.push(F.at(B.p+vs*B.s,vn*B.s));X.count+=vn;Z.parts.push(F.at(F.ib[i]+is*2,ik*2));Z.count+=ik;store.set(id,r);}
            const td=K.V(j).find(c=>c.id===12).s,m=[...Array(16)].map((_,q)=>K.d.readFloatLE(td+q*4)),h=K.head(j);K.ready.push({g:r,m,light:K.d.subarray(td+64,td+104),sh:shader(K.sh[K.d.readUInt16LE(h+2)]),b:[4,8,12,16,20,24].map(o=>K.d.readFloatLE(h+o))});}
        const l=K.V(K.i).find(c=>c.id===11).s;K.lod=K.d.subarray(l,l+896);K.lodShader=shader(`details\\lod/${K.D}\\level_lods`);K.base=[(K.b[0]+K.b[3])/2,Math.min(...K.ready.map(p=>p.m[13])),(K.b[2]+K.b[5])/2];
        const trunk=K.ready.find(p=>/bark/.test(shaders[p.sh]))??K.ready[0];K.base[0]=trunk.m[12];K.base[2]=trunk.m[14];};
    const groups=new Map(),wood=mat('tree_trunk');
    const plant=(K,x,z,turn,size)=>{take(K);const c=Math.cos(turn)*size,s=Math.sin(turn)*size,y=height(x+OX,z+OZ)-.12,mv=(p)=>{const a=p[0]-K.base[0],b=p[1]-K.base[1],e=p[2]-K.base[2];return [a*c+e*s+x,b*size+y,-a*s+e*c+z];};
        const turned=b=>{const r=[1e9,1e9,1e9,-1e9,-1e9,-1e9];for(let k=0;k<8;k++){const p=mv([b[k&1?3:0],b[k&2?4:1],b[k&4?5:2]]);for(let e=0;e<3;e++){r[e]=Math.min(r[e],p[e]);r[e+3]=Math.max(r[e+3],p[e]);}}return r;};
        const kids=K.ready.map(p=>{const m=[...p.m];for(let r=0;r<3;r++){const a=m[r*4],e=m[r*4+2];m[r*4]=a*c+e*s;m[r*4+1]*=size;m[r*4+2]=-a*s+e*c;}const o=mv([p.m[12],p.m[13],p.m[14]]);m[12]=o[0];m[13]=o[1];m[14]=o[2];return put(7,p.sh,turned(p.b),chunk(21,u32(...p.g)),chunk(12,f32(...m),p.light));});
        const lod=Buffer.from(K.lod);for(let q=0;q<32;q++){const o=q*28,p=mv([0,4,8].map(e=>lod.readFloatLE(o+e)));p.forEach((v,e)=>lod.writeFloatLE(v,o+e*4));}
        const id=put(6,K.lodShader,turned(K.b),chunk(10,u32(kids.length,...kids)),chunk(11,lod)),cell=`${x>>7},${z>>7}`;let g=groups.get(cell);if(!g)groups.set(cell,g=[]);g.push(id);
        if(K.tall){const n=cv.length,r=.32*size;for(let k=0;k<5;k++){const a=k/5*Math.PI*2;cv.push([x+Math.cos(a)*r,y-.5,z+Math.sin(a)*r],[x+Math.cos(a)*r,y+5,z+Math.sin(a)*r]);}for(let k=0;k<5;k++){const a=n+k*2,b=n+(k+1)%5*2;ct.push([a,a+1,b,wood],[b,a+1,b+1,wood]);}}};
    const hash=(i,j)=>{let h=Math.imul(i,374761393)+Math.imul(j,668265263)|0;h=Math.imul(h^h>>>13,1274126177);return ((h^h>>>16)>>>0)/4294967295;},noise=(x,z)=>{const i=Math.floor(x),j=Math.floor(z),u=smooth(x-i),v=smooth(z-j);return lerp(lerp(hash(i,j),hash(i+1,j),u),lerp(hash(i,j+1),hash(i+1,j+1),u),v);};
    const STEP=8,setOf=k=>SETS.get(k)??SETS.values().next().value;
    // how far the ground is above the nearest water within 24 m, big when dry
    const wet=(i,j)=>{let best=1e9;for(let b=-6;b<=6;b+=2)for(let a=-6;a<=6;a+=2){const w=waterOf[Q(i+a,j+b)];if(w)best=Math.min(best,Y[Q(i,j)]-land.waters[w-1].level);}return best;};
    for(let z=0;z<SIZE;z+=STEP)for(let x=0;x<SIZE;x+=STEP){const px=x+rnd()*STEP,pz=z+rnd()*STEP,i=I0+Math.floor(px/CELL),j=J0+Math.floor(pz/CELL),q=Q(i,j),k=kind[q];const a=rnd(),b=rnd(),c=rnd(),e=rnd(),g=rnd(),gx=OX+px,gz=OZ+pz;
        const list=B.shares(gx,gz),S=setOf(B.pick(gx,gz,rnd(),list)),N=nature(B.names[B.pick(gx,gz,.5,list)]);
        // reeds stand at the shore and in shallow water, and in low flat places of the swamp lands
        if(!known[q]&&!solid[q]&&road[q]>5){const w=wet(i,j),R=DONORS.map(d=>SETS.get(d.k).reeds).filter(r=>r.length),mine=S.reeds.length?S.reeds:R[0];
            const share=B.mean(gx,gz,'reeds',list),clump=noise(gx/23,gz/23+40),flat=normal(i,j)[1]>.985;
            if(mine&&((w<1.1&&w>-.9&&clump>.35)||(w>.9&&flat&&!waterOf[q]&&share>.3&&clump>1.02-share*.55))){for(let k=0;k<3;k++){const x1=px+(rnd()-.5)*7,z1=pz+(rnd()-.5)*7,q1=Q(I0+Math.floor(x1/CELL),J0+Math.floor(z1/CELL));if(x1<0||z1<0||x1>=SIZE||z1>=SIZE||known[q1]||solid[q1]||road[q1]<4||waterOf[q1]&&Y[q1]<land.waters[waterOf[q1]-1].level-1)continue;plant(mine[Math.floor(rnd()*mine.length*.999)],x1,z1,rnd()*6.283,.75+rnd()*.45);reedsGrown++;}continue;}}
        const high=S.high,low=S.low;
        if(known[q]||known[Q(i+1,j)]||known[Q(i,j+1)]||known[Q(i+1,j+1)]||solid[q]||k===4||k===5||road[q]<6.5||waterOf[q])continue;
        const n=normal(i,j);if(n[1]<.8)continue;const rim=Math.min(OX+px-X0,OZ+pz-Z0,X0+NX*CELL-OX-px,Z0+NZ*CELL-OZ-pz);if(rim<19)continue;const close=dist[q]<170||road[q]<44,patch=noise((px+OX)/70,(pz+OZ)/70),dense=(k===1?(close?.62:.3):k===2?.05:.018)*N.trees;
        if(high.length&&a<dense*(.55+patch*.9)){ // the same sorts stand together
            const o=Math.floor(clamp(noise(gx/120+31,gz/120)*1.5-.25,0,.999)*high.length*.999),K=high[(o+(b<.25?1+Math.floor(c*high.length):0))%high.length];plant(K,px,pz,e*6.283,.8+g*.4);trees++;
        }else if(low.length&&b<(k===1?(close?.3:.1):k===2?.09:.03)*(.4+patch)*N.bushes){plant(low[Math.floor(c*low.length*.999)],px,pz,e*6.283,.75+g*.5);bushes++;}}
    for(const g of groups.values()){const b=[1e9,1e9,1e9,-1e9,-1e9,-1e9];for(const i of g){const h=visuals[i][0];for(let e=0;e<3;e++){b[e]=Math.min(b[e],h.readFloatLE(12+e*4));b[e+3]=Math.max(b[e+3],h.readFloatLE(24+e*4));}}roots.push(put(1,0,b,chunk(10,u32(g.length,...g))));}
}
// --- water
{
    const sh=shader('effects\\water/water\\water_water'),m=mat('water');const lakes=new Map();
    for(let j=J0;j<J0+T;j++)for(let i=I0;i<I0+T;i++){const w=waterOf[Q(i,j)];if(!w||known[Q(i,j)])continue;const k=`${w}.${(i-I0)>>4}.${(j-J0)>>4}`;let l=lakes.get(k);if(!l)lakes.set(k,l={w,c:[]});l.c.push([i,j]);}
    // the vertices of the water of the pack also have a colour
    const wv={decl:decl([[0,0,2],[3,12,4],[6,16,4],[7,20,4],[10,24,4],[5,28,6]]),stride:32,parts:[],count:0},wn=lakes.size?vbs.push(wv)-1:0;
    if(lakes.size)for(const l of lakes.values()){const y=land.waters[l.w-1].level,ids=new Map(),v=[],t=[],vertex=(i,j)=>{const k=j*10000+i;let r=ids.get(k);if(r===undefined){ids.set(k,r=v.length);v.push([i,j]);}return r;};for(const [i,j] of l.c){const p=vertex(i,j),q=vertex(i+1,j),r=vertex(i,j+1),s=vertex(i+1,j+1);t.push([p,r,s],[p,s,q]);}
        const b=Buffer.alloc(v.length*32),box=[1e9,y,1e9,-1e9,y+.01,-1e9];v.forEach(([i,j],k)=>{const o=k*32,x=(i-I0)*CELL,z=(j-J0)*CELL;b.writeFloatLE(x,o);b.writeFloatLE(y,o+4);b.writeFloatLE(z,o+8);box[0]=Math.min(box[0],x);box[2]=Math.min(box[2],z);box[3]=Math.max(box[3],x);box[5]=Math.max(box[5],z);pack(b,o+12,[0,1,0],220);pack(b,o+16,[1,0,0],0);pack(b,o+20,[0,0,-1],0);/* 9 whole pictures on 64 m, as large as in the pack */b.writeInt16LE((x-((l.c[0][0]-I0)>>4)*64)*144,o+28);b.writeInt16LE(-(z-((l.c[0][1]-J0)>>4)*64)*144,o+30);});
        const ib=Buffer.alloc(t.length*6);t.forEach((e,k)=>e.forEach((c,q)=>ib.writeUInt16LE(c,k*6+q*2)));
        // bullets, steps and things feel the water: whole strips are enough
        for(let j=J0;j<J0+T;j++){const row=l.c.filter(c=>c[1]===j).map(c=>c[0]).sort((a,b)=>a-b);for(let k=0;k<row.length;){let e=k;while(row[e+1]===row[e]+1)e++;const n=cv.length,x0=(row[k]-I0)*CELL,x1=(row[e]+1-I0)*CELL,z=(j-J0)*CELL;cv.push([x0,y,z],[x1,y,z],[x0,y,z+CELL],[x1,y,z+CELL]);ct.push([n,n+2,n+1,m],[n+1,n+2,n+3,m]);k=e+1;}}
        roots.push(put(0,sh,box,chunk(21,u32(wn,wv.count,v.length,0,gi.count,t.length*3))));wv.parts.push(b);wv.count+=v.length;gi.parts.push(ib);gi.count+=t.length*3;}
}
// --- the end of the world: a concrete wall of the pack along the whole border, and above it a wall nobody sees
{
    const IN=12,X1=X0+(NX-1)*CELL-IN,Z1=Z0+(NZ-1)*CELL-IN,sides=[];
    if(tj===0)sides.push([1,0,Z0+IN,1]);if(tj===TZ-1)sides.push([1,0,Z1,-1]);if(ti===0)sides.push([0,1,X0+IN,1]);if(ti===TX-1)sides.push([0,1,X1,-1]);
    const sh=sides.length?shader('default/terrain\\edge_wall,terrain\\land_lm,terrain\\land_lm'):0,fake=mat('fake');
    for(const [ax,az,line,inward] of sides){const from=(ax?Math.max(OX,X0+IN):Math.max(OZ,Z0+IN)),to=(ax?Math.min(OX+SIZE,X1):Math.min(OZ+SIZE,Z1)),n=Math.round((to-from)/4),step=(to-from)/n;
        for(let first=0;first<n;first+=28){const v=[],t=[],box=[1e9,1e9,1e9,-1e9,-1e9,-1e9];
            const quad=(p,U,V,u0,v0,u1,v1)=>{const k=v.length,N=[V[1]*U[2]-V[2]*U[1],V[2]*U[0]-V[0]*U[2],V[0]*U[1]-V[1]*U[0]],l=Math.hypot(...N),unit=a=>{const m=Math.hypot(...a);return a.map(c=>c/m);};
                for(const [a,b] of [[0,0],[1,0],[0,1],[1,1]])v.push({p:p.map((c,e)=>c+U[e]*a+V[e]*b),n:N.map(c=>c/l),t:unit(U),b:unit(V),u:a?u1:u0,v:b?v1:v0});t.push([k,k+2,k+1],[k+1,k+2,k+3]);};
            const slab=(a,wide,thick,y,high,u0,v0,u1,v1)=>{const at=(along,side)=>ax?[a+along-OX,0,line+side-OZ]:[line+side-OX,0,a+along-OZ],up=q=>[q[0],y+high,q[2]],dir=[ax*wide,0,az*wide],back=dir.map(c=>-c),out=ax?[0,0,thick]:[thick,0,0],down=[0,-high,0],h=thick/2;
                // seen from both sides, and the top
                const plus=ax?[at(0,h),dir]:[at(wide,h),back],minus=ax?[at(wide,-h),back]:[at(0,-h),dir];quad(up(plus[0]),plus[1],down,u0,v0,u1,v1);quad(up(minus[0]),minus[1],down,u0,v0,u1,v1);
                if(ax)quad(up(at(0,-h)),dir,out,u0,v0,u1,v0+.03);else quad(up(at(0,h)),dir,back.map((c,e)=>-out[e]),u0,v0,u1,v0+.03);
                if(wide<1)for(const [w,d] of [[0,1],[wide,-1]]){const q=up(at(w,ax?-h*d:h*d));quad(q,ax?[0,0,thick*d]:[-thick*d,0,0],down,u0,v0,u1,v1);}};
            for(let k=first;k<Math.min(n,first+28);k++){const a=from+k*step,g=e=>ax?height(a+e,line):height(line,a+e),low=Math.min(g(0),g(step/2),g(step))-.25;
                slab(a+.2,step-.4,.14,low,3.1,.95,.134,.128,.77);slab(a-.2,.4,.3,Math.min(low,g(0)-.4),3.45,.001,.068,.066,.793);
                const i=cv.length,P=(e,y)=>ax?[a+e-OX,y,line-OZ]:[line-OX,y,a+e-OZ];cv.push(P(0,low-6),P(step,low-6),P(0,low+60),P(step,low+60));ct.push([i,i+2,i+1,fake],[i+1,i+2,i+3,fake],[i,i+1,i+2,fake],[i+1,i+3,i+2,fake]);}
            const b=Buffer.alloc(v.length*32);v.forEach((e,k)=>{const o=k*32;e.p.forEach((c,q)=>{b.writeFloatLE(c,o+q*4);box[q]=Math.min(box[q],c);box[q+3]=Math.max(box[q+3],c);});pack(b,o+12,e.n,200);pack(b,o+16,e.t,0);pack(b,o+20,e.b,0);b.writeInt16LE(Math.round(e.u*1024),o+24);b.writeInt16LE(Math.round(e.v*1024),o+26);b.writeInt16LE(16000,o+28);b.writeInt16LE(16000,o+30);});
            const ib=Buffer.alloc(t.length*6);t.forEach((e,k)=>e.forEach((c,q)=>ib.writeUInt16LE(c,k*6+q*2)));roots.push(put(0,sh,box,chunk(21,u32(0,gv.count,v.length,0,gi.count,t.length*3))));gv.parts.push(b);gv.count+=v.length;gi.parts.push(ib);gi.count+=t.length*3;}}
}
const all=[1e9,1e9,1e9,-1e9,-1e9,-1e9];for(const i of roots){const h=visuals[i][0];for(let e=0;e<3;e++){all[e]=Math.min(all[e],h.readFloatLE(12+e*4));all[e+3]=Math.max(all[e+3],h.readFloatLE(24+e*4));}}
const root=put(1,0,all,chunk(10,u32(roots.length,...roots)));
// --- files
const dir=`${OUT}/levels/${name}`;fs.mkdirSync(dir,{recursive:true});fs.mkdirSync(`${OUT}/textures/terrain`,{recursive:true});
{
    const sample=fs.readFileSync(`${SRC}/l01_escape/gamedata/levels/l01_escape/level`),keep=chunks(sample),h=keep.find(c=>c.id===1),f=fs.openSync(`${dir}/level`,'w'),text=Buffer.concat([u32(shaders.length),...shaders.map(s=>Buffer.from(s+'\0','latin1'))]);
    fs.writeSync(f,chunk(1,sample.subarray(h.s,h.e)));fs.writeSync(f,chunk(2,text));const lens=visuals.map(p=>p.reduce((s,b)=>s+b.length,0));fs.writeSync(f,u32(3,lens.reduce((s,n)=>s+n+8,0)));
    let hold=[],size=0;visuals.forEach((p,i)=>{hold.push(u32(i,lens[i]),...p);size+=lens[i];if(size>1<<24){fs.writeSync(f,Buffer.concat(hold));hold=[];size=0;}});fs.writeSync(f,Buffer.concat(hold));
    fs.writeSync(f,chunk(4));fs.writeSync(f,chunk(6));fs.writeSync(f,chunk(7));fs.writeSync(f,chunk(8,chunk(0,chunk(1),chunk(2,u32(root)))));fs.closeSync(f);
    const g=[chunk(1,sample.subarray(h.s,h.e)),chunk(9,u32(vbs.length),...vbs.flatMap(v=>[v.decl,u32(v.count),...v.parts])),chunk(10,u32(ibs.length),...ibs.flatMap(v=>[u32(v.count),...v.parts]))];
    fs.writeFileSync(`${dir}/level.geom`,Buffer.concat(g));fs.writeFileSync(`${dir}/level.geomx`,Buffer.concat([g[0],chunk(9,u32(0)),chunk(10,u32(0))]));
}
const lo=[1e9,1e9,1e9],hi=[-1e9,-1e9,-1e9];for(const v of cv)for(let k=0;k<3;k++){lo[k]=Math.min(lo[k],v[k]);hi[k]=Math.max(hi[k],v[k]);}
{const b=Buffer.alloc(36+cv.length*12+ct.length*16);b.writeUInt32LE(4,0);b.writeUInt32LE(cv.length,4);b.writeUInt32LE(ct.length,8);[...lo,...hi].forEach((v,k)=>b.writeFloatLE(v,12+k*4));cv.forEach((v,i)=>v.forEach((c,k)=>b.writeFloatLE(c,36+i*12+k*4)));const o=36+cv.length*12;ct.forEach((t,i)=>{for(let k=0;k<4;k++)b.writeUInt32LE(t[k],o+i*16+k*4);});fs.writeFileSync(`${dir}/level.cform`,b);}
// --- colours from the map, details by what lies there
{
    const S=1024,map=fs.openSync(MAP,'r'),mw=4096,mh=8192,mo=fs.fstatSync(map).size-mw*mh*4,wx=Math.ceil(NX/8)+1,wz=Math.ceil(NZ/8)+1;
    const place=(x,z)=>{const u=[358+(x+335)/3.64,2434-(z+630)/3.64],i=clamp((x-X0)/32,0,wx-1.001),j=clamp((z-Z0)/32,0,wz-1.001),a=i|0,b=j|0,c=i-a,d=j-b,at=k=>lerp(lerp(warp[(b*wx+a)*2+k],warp[(b*wx+a+1)*2+k],c),lerp(warp[((b+1)*wx+a)*2+k],warp[((b+1)*wx+a+1)*2+k],c),d);return [(u[0]+at(0))/1024*mw,(u[1]+at(1))/2634*mh];};
    const cs=[place(OX,OZ),place(OX+SIZE,OZ),place(OX,OZ+SIZE),place(OX+SIZE,OZ+SIZE)],y0=clamp(Math.floor(Math.min(...cs.map(c=>c[1])))-80,0,mh-2),y1=clamp(Math.ceil(Math.max(...cs.map(c=>c[1])))+80,y0+1,mh-1),part=Buffer.alloc((y1-y0+1)*mw*4);fs.readSync(map,part,0,part.length,mo+y0*mw*4);
    const tone=(X,Yy)=>{X=clamp(X,0,mw-1.001);Yy=clamp(Yy,y0,y1-.001);const a=X|0,b=(Yy|0)-y0,c=X-a,d=Yy-(Yy|0),g=q=>(part[q*4]+part[q*4+1]+part[q*4+2])/3,q=b*mw+a;return lerp(lerp(g(q),g(q+1),c),lerp(g(Math.min(q+mw,part.length/4-1)),g(Math.min(q+mw+1,part.length/4-1)),c),d);};
    const CB={1:[92,74,46],2:[112,98,62],3:[122,110,88],4:[60,58,44],5:[128,116,96]},C={1:[58,68,34],2:[84,93,46],3:[106,102,70],4:[56,58,44],5:[124,114,94]},D={1:[190,0,70,8],2:[235,0,25,8],3:[70,0,150,60],4:[10,0,170,90],5:[0,0,120,190]};
    // brown share of the ground on a coarse grid
    const BW=SIZE/16+1,brown=new Float32Array(BW*BW);for(let j=0;j<BW;j++)for(let i=0;i<BW;i++)brown[j*BW+i]=clamp(B.mean(OX+i*16,OZ+j*16,'bare')+(B.noise((OX+i*16)/60,(OZ+j*16)/60)-.5)*.3,0,1);
    const bare=(x,z)=>{const i=clamp((x-OX)/16,0,BW-1.001),j=clamp((z-OZ)/16,0,BW-1.001),a=i|0,b=j|0,q=b*BW+a;return lerp(lerp(brown[q],brown[q+1],i-a),lerp(brown[q+BW],brown[q+BW+1],i-a),j-b);};
    for(const c of [...Object.values(C),...Object.values(CB)]){const l=(c[0]+c[1]+c[2])/3;for(let e=0;e<3;e++)c[e]=(l*.42+c[e]*.58)*.5;} // as calm and dark as the ground of the locations
    const col=Buffer.alloc(S*S*4),msk=Buffer.alloc(S*S*4),R=(x,z)=>{const i=clamp((x-X0)/CELL,0,NX-1.001),j=clamp((z-Z0)/CELL,0,NZ-1.001),a=i|0,b=j|0,c=i-a,d=j-b,q=b*NX+a;return lerp(lerp(road[q],road[q+1],c),lerp(road[q+NX],road[q+NX+1],c),d);};
    for(let j=0;j<S;j++)for(let i=0;i<S;i++){const x=OX+(i+.5)/S*SIZE,z=OZ+(1-(j+.5)/S)*SIZE,p=(j*S+i)*4,fi=(x-X0)/CELL-.5,fj=(z-Z0)/CELL-.5,a=Math.floor(fi),b=Math.floor(fj),c=fi-a,d=fj-b,[X,Yy]=place(x,z),t=tone(X,Yy);
        const inside=X>1&&Yy>1&&X<mw-2&&Yy<mh-2,wall=[[a,b,(1-c)*(1-d)],[a+1,b,c*(1-d)],[a,b+1,(1-c)*d],[a+1,b+1,c*d]],cc=[0,0,0],mm=[0,0,0,0],br=bare(x,z);let mean=0;
        for(const [u,v,w] of wall){let k=kind[Q(u,v)];if(k===5)k=2;for(let e=0;e<3;e++)cc[e]+=lerp(C[k][e],CB[k][e],br)*w;for(let e=0;e<4;e++)mm[e]+=D[k][e]*w;mean+=(k===1?52:k===2?82:k===3?118:30)*w;}
        const l=inside?clamp(.35+.65*t/mean,.55,1.6):.95+((i*7919+j*104729)%17)/170,n=normal(clamp(Math.round(fi+.5),1,NX-2),clamp(Math.round(fj+.5),1,NZ-2)),steep=smooth((.86-n[1])/.16),r=1-smooth((R(x,z)-2.3)/2.2);
        for(let e=0;e<3;e++)col[p+e]=clamp(lerp(cc[e]*l,lerp(C[5][e],CB[5][e],br),r*.85),0,255);for(let e=0;e<4;e++)msk[p+e]=clamp(lerp(lerp(mm[e],D[3][e],steep),D[5][e],r),0,255);col[p+3]=255;}
    // block compression: colour by its two farthest colours, the fourth channel by eight levels
    const pack565=c=>(Math.round(c[0]/255*31)<<11)|(Math.round(c[1]/255*63)<<5)|Math.round(c[2]/255*31),un=v=>[(v>>11)*255/31,((v>>5)&63)*255/63,(v&31)*255/31];
    const encode=(px,w,alpha)=>{const bw=Math.max(1,w>>2),o=Buffer.alloc(bw*bw*(alpha?16:8));let q=0;for(let y=0;y<bw;y++)for(let x=0;x<bw;x++){const c=[];for(let k=0;k<16;k++){const i=(Math.min(w-1,y*4+(k>>2))*w+Math.min(w-1,x*4+(k&3)))*4;c.push([px[i],px[i+1],px[i+2],px[i+3]]);}
        if(alpha){let a=0,b=255;for(const e of c){a=Math.max(a,e[3]);b=Math.min(b,e[3]);}if(a===b){if(a<255)a++;else b--;}o[q]=a;o[q+1]=b;let bits=0n;c.forEach((e,k)=>{const t=Math.round((a-e[3])/(a-b)*7),s=t<=0?0:t>=7?1:t+1;bits|=BigInt(s)<<BigInt(k*3);});for(let k=0;k<6;k++)o[q+2+k]=Number(bits>>BigInt(k*8)&255n);q+=8;}
        let mn=[255,255,255],mx=[0,0,0];for(const e of c)for(let k=0;k<3;k++){mn[k]=Math.min(mn[k],e[k]);mx[k]=Math.max(mx[k],e[k]);}
        // the axis may run against a channel
        const mid=mn.map((v,k)=>(v+mx[k])/2),lead=[0,1,2].reduce((a,k)=>mx[k]-mn[k]>mx[a]-mn[a]?k:a,0);for(let k=0;k<3;k++){if(k===lead)continue;let s=0;for(const e of c)s+=(e[lead]-mid[lead])*(e[k]-mid[k]);if(s<0)[mn[k],mx[k]]=[mx[k],mn[k]];}
        let A=pack565(mx),B=pack565(mn),bits=0;if(A<B)[A,B]=[B,A];if(A!==B){const a=un(A),b=un(B),p=[a,b,a.map((v,k)=>(2*v+b[k])/3),a.map((v,k)=>(v+2*b[k])/3)];c.forEach((e,k)=>{let best=0,bd=1e9;for(let s=0;s<4;s++){const d=(e[0]-p[s][0])**2+(e[1]-p[s][1])**2+(e[2]-p[s][2])**2;if(d<bd){bd=d;best=s;}}bits|=best<<(k*2);});}
        o.writeUInt16LE(A,q);o.writeUInt16LE(B,q+2);o.writeInt32LE(bits,q+4);q+=8;}return o;};
    const save=(file,px,w,alpha)=>{const parts=[],h=Buffer.alloc(128);let n=0;for(let s=w,p=px;;){parts.push(encode(p,s,alpha));n++;if(s===1)break;const t=s>>1,r=Buffer.alloc(t*t*4);for(let y=0;y<t;y++)for(let x=0;x<t;x++)for(let k=0;k<4;k++){const i=(y*2*s+x*2)*4+k;r[(y*t+x)*4+k]=(p[i]+p[i+4]+p[i+s*4]+p[i+s*4+4]+2)>>2;}p=r;s=t;}
        h.write('DDS ',0,'latin1');h.writeUInt32LE(124,4);h.writeUInt32LE(0xa1007,8);h.writeUInt32LE(w,12);h.writeUInt32LE(w,16);h.writeUInt32LE(parts[0].length,20);h.writeUInt32LE(n,28);h.writeUInt32LE(32,76);h.writeUInt32LE(4,80);h.write(alpha?'DXT5':'DXT1',84,'latin1');h.writeUInt32LE(0x401008,108);fs.writeFileSync(file,Buffer.concat([h,...parts]));};
    const tx=`${OUT}/textures/terrain`;save(`${tx}/${name}.dds`,col,S,false);save(`${tx}/${name}_mask.dds`,msk,S,true);fs.copyFileSync(THM,`${tx}/${name}.thm`);
    // the wall of the edge: the concrete of the pack after many years in the forest
    if(!fs.existsSync(`${tx}/edge_wall.dds`)){const cell=(i,j)=>{let h=Math.imul(i,374761393)+Math.imul(j,668265263)|0;h=Math.imul(h^h>>>13,1274126177);return ((h^h>>>16)>>>0)/4294967295;},noise1=(x,z)=>{const i=Math.floor(x),j=Math.floor(z),u=smooth(x-i),v=smooth(z-j);return lerp(lerp(cell(i,j),cell(i+1,j),u),lerp(cell(i,j+1),cell(i+1,j+1),u),v);},b=fs.readFileSync('.build/gre-sdk/source/gamedata/textures/crete/crete_zabor.dds'),W=512,px=Buffer.alloc(W*W*4);for(let y=0;y<W;y+=4)for(let x=0;x<W;x+=4){const o=128+((y>>2)*(W>>2)+(x>>2))*8,A=b.readUInt16LE(o),B=b.readUInt16LE(o+2),bits=b.readUInt32LE(o+4),a=un(A),c=un(B),p=A>B?[a,c,a.map((v,k)=>(2*v+c[k])/3),a.map((v,k)=>(v+2*c[k])/3)]:[a,c,a.map((v,k)=>(v+c[k])/2),[0,0,0]];
        for(let k=0;k<16;k++){const X=x+(k&3),Y1=y+(k>>2),q=(Y1*W+X)*4,e=p[bits>>>(k*2)&3],moss=clamp(noise1(X/23,Y1/23)*1.7-.75+Y1/W*.45,0,1),run=.8+.2*noise1(X/7,Y1/90);[.24,.26,.21].forEach((m,h)=>{px[q+h]=clamp(e[h]*m*run*(1-moss*.45*[1,.55,1.2][h]),0,255);});px[q+3]=255;}}save(`${tx}/edge_wall.dds`,px,W,false);}
    if(!fs.existsSync(`${tx}/land_lm.dds`)){const px=Buffer.alloc(16*16*4,255);for(let i=0;i<256;i++)px[i*4+3]=200;save(`${tx}/land_lm.dds`,px,16,true);}
}
console.log(JSON.stringify({name,offset:[OX,0,OZ],min:lo,max:hi,vertices:cv.length,triangles:ct.length,squares,trees,bushes,reeds:reedsGrown,visuals:visuals.length}));
