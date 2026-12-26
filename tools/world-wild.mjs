// Ground to walk on for the places of the author between the locations, and new clearings beside the roads for more of them.
//   node tools/world-wild.mjs <world.json> <land folder> <levels folder with land_*> <wild.json> <places.ltx> [how many to find] [metres apart]
// Writes the new clearings, and wild.bin into the land folder: the cells one can walk there, for world-ai.mjs.
// When it is only asked to find, the ground stays as it is until the next run without that number.
import fs from 'node:fs';
import {CELL as G,X0,Z0,NX,NZ} from './world-cut.mjs';
const [WORLD,LAND,LEVELS,OUT,PLACES,FIND='0',FAR='250']=process.argv.slice(2),find=+FIND,W=JSON.parse(fs.readFileSync(WORLD,'utf8')).locations,names=Object.keys(W).filter(n=>!n.startsWith('land_')),C=.7,T=224,APART=+FAR;
const known=[...fs.readFileSync(PLACES,'latin1').replaceAll('\r\n','\n').matchAll(/^\[place_(\d+)\]([^[]*)/gm)].map(m=>{const v=k=>m[2].match(new RegExp(`^${k}\\s*=\\s*(.*)$`,'m'))?.[1]?.trim(),[x,y,z]=(v('position')??'').split(',').map(Number);return {id:+m[1],level:v('level'),radius:+(v('radius')??45),x,y,z};}).filter(p=>p.level==='l01_escape'&&Number.isFinite(p.z));
const read=(n,A)=>{const b=fs.readFileSync(`${LAND}/${n}`);return new A(b.buffer,b.byteOffset,b.length/A.BYTES_PER_ELEMENT);};
const Y=read('height.bin',Float32Array),road=read('road.bin',Float32Array),dist=read('dist.bin',Float32Array),kind=read('kind.bin',Uint8Array),own=read('own.bin',Uint8Array);
const mix=(m,x,z)=>{const u=(x-X0)/G,v=(z-Z0)/G,i=Math.floor(u),j=Math.floor(v),q=j*NX+i,a=u-i,b=v-j;return (m[q]*(1-a)+m[q+1]*a)*(1-b)+(m[q+NX]*(1-a)+m[q+NX+1]*a)*b;};
const chance=(i,j)=>{let h=Math.imul(i,374761393)+Math.imul(j,668265263)|0;h=Math.imul(h^h>>>13,1274126177);return ((h^h>>>16)>>>0)/4294967296;};
// --- where: not far from a road, far from the locations, dry and even
const all=[],seed=known.length;
if(find)for(let j=20;j<NZ-20;j++)for(let i=20;i<NX-20;i++){const q=j*NX+i;if(road[q]<48||road[q]>64||dist[q]<170)continue;
    let wet=0,rough=0,trees=0,n=0;for(let b=-14;b<=14;b+=2)for(let a=-14;a<=14;a+=2){if(a*a+b*b>196)continue;const p=q+b*NX+a;n++;if(kind[p]===4)wet++;if(kind[p]===2)trees++;rough+=Math.max(Math.abs(Y[p]-Y[p+1]),Math.abs(Y[p]-Y[p+NX]))/G;}
    if(wet||rough/n>.22)continue;all.push({x:X0+i*G,z:Z0+j*G,forest:trees/n,rough:rough/n,order:rough/n*2+chance(i+seed*31,j)*.5,near:names[own[q]]});}
const places=[];for(const p of all.sort((a,b)=>a.order-b.order))if([...places,...known].every(o=>Math.hypot(o.x-p.x,o.z-p.z)>APART)){places.push(p);if(places.length>=find*2)break;}
// The ground of those that stand there. Inside of a location there is ground already
if(!find)for(const p of known){const i=Math.floor((p.x-X0)/G),j=Math.floor((p.z-Z0)/G),q=j*NX+i;if(!(dist[q]>60))continue;
    let way=null;for(let b=-130;b<=130;b++)for(let a=-130;a<=130;a++){const s=q+b*NX+a,l=Math.hypot(a,b)*G;if(i+a<1||j+b<1||i+a>=NX-1||j+b>=NZ-1||road[s]>15.5||road[s]<13)continue;if(!way||l<way.l)way={l,x:X0+(i+a)*G,z:Z0+(j+b)*G};}
    if(!way){console.log(`! place_${p.id} is too far from every road`);continue;}
    places.push({...p,fixed:true,way,near:names[own[q]]});}
// --- what stands there: everything between the ankle and the head closes a cell
const tiles=new Map(),tile=(i,j)=>{const k=`${i}_${j}`;if(!tiles.has(k)){if(tiles.size>4)tiles.clear();const f=`${LEVELS}/land_${k}/level.cform`;tiles.set(k,fs.existsSync(f)?fs.readFileSync(f):null);}return tiles.get(k);};
// Trees and bushes are pictures without a body: a camp should not be put into one
const plants=new Map(),grown=(i,j)=>{const k=`${i}_${j}`;if(plants.has(k))return plants.get(k);const f=`${LEVELS}/land_${k}/level`,r=[];plants.set(k,r);if(!fs.existsSync(f))return r;const d=fs.readFileSync(f),parts=(s,e)=>{const l=[];while(s+8<=e){const n=d.readUInt32LE(s+4);l.push([d.readUInt32LE(s)&0x7fffffff,s+8,s+8+n]);s+=8+n;}return l;},v=parts(0,d.length).find(c=>c[0]===3);
    for(const [,s,e] of parts(v[1],v[2])){const h=parts(s,e).find(c=>c[0]===1);if(d[h[1]+1]!==7&&d[h[1]+1]!==11)continue;const b=[0,1,2,3,4,5].map(q=>d.readFloatLE(h[1]+4+q*4)),x=(b[0]+b[3])/2+X0+i*T*G,z=(b[2]+b[5])/2+Z0+j*T*G,tall=b[4]-b[1]>6;if(b[4]-b[1]<.9)continue;r.push([x,z,tall?3.4:Math.max(b[3]-b[0],b[5]-b[2])*.42+2.4]);}return r;};
const cells=[],done=new Set(),step=[[1,0],[-1,0],[0,1],[0,-1]];
places.forEach(p=>p.t=Math.floor((p.z-Z0)/G/T)*100+Math.floor((p.x-X0)/G/T));places.sort((a,b)=>a.t-b.t);
const good=[];
for(const p of places){if(find&&good.length>=find)break;const R=p.fixed?Math.max(p.radius+25,p.way.l+16):70,inner=p.fixed?p.radius+25:70,shut=new Set(),key=(a,b)=>(a+20000)*65536+(b+20000);
    for(let tj=Math.floor((p.z-R-Z0)/G/T);tj<=Math.floor((p.z+R-Z0)/G/T);tj++)for(let ti=Math.floor((p.x-R-X0)/G/T);ti<=Math.floor((p.x+R-X0)/G/T);ti++){const b=tile(ti,tj);if(!b)continue;
        const ox=X0+ti*T*G,oz=Z0+tj*T*G,nv=b.readUInt32LE(4),nt=b.readUInt32LE(8),o=36+nv*12,v=i=>[b.readFloatLE(36+i*12)+ox,b.readFloatLE(40+i*12),b.readFloatLE(44+i*12)+oz];
        for(let i=0;i<nt;i++){const a=v(b.readUInt32LE(o+i*16));if(Math.abs(a[0]-p.x)>R+6||Math.abs(a[2]-p.z)>R+6)continue;const c=v(b.readUInt32LE(o+i*16+4)),d=v(b.readUInt32LE(o+i*16+8)),t=[a,c,d];
            if(t.every(q=>Math.abs(mix(Y,q[0],q[2])-q[1])<.3))continue;
            const n=Math.min(40,Math.ceil(Math.max(Math.hypot(a[0]-c[0],a[1]-c[1],a[2]-c[2]),Math.hypot(a[0]-d[0],a[1]-d[1],a[2]-d[2]),Math.hypot(c[0]-d[0],c[1]-d[1],c[2]-d[2]))/.35));
            for(let e=0;e<=n;e++)for(let g=0;g<=n-e;g++){const q=[0,1,2].map(k=>a[k]+(c[k]-a[k])*e/n+(d[k]-a[k])*g/n),h=q[1]-mix(Y,q[0],q[2]);if(h<.35||h>1.9)continue;const x=q[0]/C,z=q[2]/C;for(const [s,w] of [[-.45,-.45],[.45,-.45],[-.45,.45],[.45,.45]])shut.add(key(Math.round(x+s),Math.round(z+w)));}}}
    // Grow from the strip of the road, only what one can reach
    const along=(x,z)=>{const vx=p.way.x-p.x,vz=p.way.z-p.z,l=vx*vx+vz*vz||1,k=Math.min(1,Math.max(0,((x-p.x)*vx+(z-p.z)*vz)/l));return Math.hypot(p.x+vx*k-x,p.z+vz*k-z);};
    const free=(a,b)=>{const x=a*C,z=b*C;if(p.fixed&&Math.hypot(x-p.x,z-p.z)>inner&&along(x,z)>14)return false;const q=Math.floor((z-Z0)/G)*NX+Math.floor((x-X0)/G);if(kind[q]===4||shut.has(key(a,b)))return false;const e=1.4;return Math.max(Math.abs(mix(Y,x+e,z)-mix(Y,x-e,z)),Math.abs(mix(Y,x,z+e)-mix(Y,x,z-e)))<2*e*.8;};
    const seen=new Set(),line=[],cx=Math.round(p.x/C),cz=Math.round(p.z/C),r=Math.round(R/C),mine=[];
    for(let a=cx-r;a<=cx+r;a++)for(let b=cz-r;b<=cz+r;b++){if((a-cx)**2+(b-cz)**2>r*r)continue;const w=mix(road,a*C,b*C);if(w>13&&w<=16&&free(a,b)){seen.add(key(a,b));line.push([a,b]);}}
    while(line.length){const [a,b]=line.pop();if(mix(road,a*C,b*C)>16)mine.push([a,b]);for(const [s,w] of step){const x=a+s,z=b+w,k=key(x,z);if(seen.has(k)||(x-cx)**2+(z-cz)**2>r*r||mix(road,x*C,z*C)<=13||!free(x,z))continue;seen.add(k);line.push([x,z]);}}
    const mid=mine.filter(([a,b])=>(a-cx)**2+(b-cz)**2<(30/C)**2);if(mid.length<(p.fixed?60:900)){if(p.fixed)console.log(`! place_${p.id} can not be reached on foot`);continue;}
    let count=0;for(const [a,b] of mine){const k=key(a,b);if(done.has(k))continue;done.add(k);cells.push(a,b,0);const f=new Float32Array([mix(Y,a*C,b*C)]);cells[cells.length-1]=new Int32Array(f.buffer)[0];count++;}
    if(p.fixed){good.push(p);continue;}
    // The middle of a camp is the free cell with the most room
    const near=[];for(let tj=Math.floor((p.z-40-Z0)/G/T);tj<=Math.floor((p.z+40-Z0)/G/T);tj++)for(let ti=Math.floor((p.x-40-X0)/G/T);ti<=Math.floor((p.x+40-X0)/G/T);ti++)for(const o of grown(ti,tj))if(Math.hypot(o[0]-p.x,o[1]-p.z)<40)near.push(o);
    const open=mid.filter(([a,b])=>near.every(o=>Math.hypot(a*C-o[0],b*C-o[1])>o[2]));if(!open.length)continue;
    let best=null;for(const [a,b] of open){let room=0;for(let s=-5;s<=5;s++)for(let w=-5;w<=5;w++)if(seen.has(key(a+s,b+w)))room++;const l=room-Math.hypot(a-cx,b-cz)*.4;if(!best||l>best.l)best={l,a,b};}
    good.push({x:+(best.a*C).toFixed(2),y:+mix(Y,best.a*C,best.b*C).toFixed(2),z:+(best.b*C).toFixed(2),forest:+p.forest.toFixed(2),near:p.near,cells:count});}
good.sort((a,b)=>a.z-b.z||a.x-b.x);
if(find)fs.writeFileSync(OUT,JSON.stringify(good,null,1));else fs.writeFileSync(`${LAND}/wild.bin`,Buffer.from(Int32Array.from(cells).buffer));
const by={};for(const g of good)by[g.near]=(by[g.near]||0)+1;console.log('clearings',good.length,'of',places.length,'cells',cells.length/3,JSON.stringify(by));
