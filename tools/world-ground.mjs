// Shapes the land between the locations: the global map says what lies where, the edges of the
// locations say how high.
//   node tools/world-ground.mjs <world.json> <work folder> <global map, rgba dds> <map rectangles>
// Writes land.json (roads, waters), height.bin, kind.bin and a picture for a look.
import fs from 'node:fs';
import zlib from 'node:zlib';
import {CELL,X0,Z0,NX,NZ,KEEP} from './world-cut.mjs';
const [WORLD,TMP,MAP,LINKS]=process.argv.slice(2),world=JSON.parse(fs.readFileSync(WORLD,'utf8')),W=world.locations,names=Object.keys(W),N=NX*NZ;
const read=(n,T)=>{const b=fs.readFileSync(`${TMP}/${n}`);return new T(b.buffer,b.byteOffset,b.length/T.BYTES_PER_ELEMENT);};
const clamp=(v,a,b)=>v<a?a:v>b?b:v,smooth=t=>{t=clamp(t,0,1);return t*t*(3-2*t);},lerp=(a,b,t)=>a+(b-a)*t;
const own=read('own.bin',Uint8Array),dist=read('dist.bin',Float32Array),H=new Float32Array(N).fill(NaN),solid=new Uint8Array(N);
const ground=JSON.parse(fs.readFileSync(WORLD.replace(/\.json$/,'.ground.json'),'utf8'));
names.forEach((n,k)=>{const y=read(`${n}.ground`,Float32Array),s=read(`${n}.solid`,Uint8Array);for(let q=0;q<N;q++){solid[q]=Math.max(solid[q],s[q]);if(y[q]===y[q]&&(H[q]!==H[q]||own[q]===k))H[q]=y[q];}
    const o=W[n].offset;for(const [x,z,h] of ground[n]){const q=Math.floor((z+o[2]-Z0)/CELL)*NX+Math.floor((x+o[0]-X0)/CELL);if(H[q]!==H[q]||Math.abs(H[q]-h-o[1])>2.5)H[q]=h+o[1];}});
// A corner is bound when the squares around it are taken.
const known=new Uint8Array(N);for(let q=0;q<N;q++)known[q]=H[q]===H[q]?1:0;
// A few squares high above everything around them are the top of a pole or a roof far away: the land would rise to them like a tent.
{const seen=new Uint8Array(N);let gone=0;for(let q0=0;q0<N;q0++){if(!known[q0]||seen[q0])continue;const g=[q0];seen[q0]=1;for(let h=0;h<g.length;h++)for(const e of [1,-1,NX,-NX,NX+1,NX-1,1-NX,-1-NX]){const r=g[h]+e;if(r>=0&&r<N&&known[r]&&!seen[r]){seen[r]=1;g.push(r);}}
    if(g.length>40)continue;const own=new Set(g),mid=g.reduce((t,q)=>t+H[q],0)/g.length,i=q0%NX,j=q0/NX|0;let t=0,w=0;for(let b=-75;b<=75;b+=2)for(let c=-75;c<=75;c+=2){const x=i+c,z=j+b,r=z*NX+x;if(x<0||z<0||x>=NX||z>=NZ||!known[r]||own.has(r))continue;const k=1/(b*b+c*c);t+=H[r]*k;w+=k;}
    if(g.length<4||w&&Math.abs(mid-t/w)>7){for(const q of g){known[q]=0;H[q]=NaN;}gone++;}}console.log('tents taken away',gone);}

// --- the map lies on the world by the passages it shows
const L=JSON.parse(fs.readFileSync(LINKS,'utf8')),pins=[];
const unit=(x,z)=>[358+(x+335)/3.64,2434-(z+630)/3.64];
for(const l of L.out){const w=W[l.from];if(!w||!W[l.to]||!l.a)continue;const x=l.p[0]+w.offset[0],z=l.p[2]+w.offset[2],u=unit(x,z);pins.push([x,z,l.a[0]-u[0],l.a[1]-u[1]]);}
for(const n of names){const g=L.L[n].g,b=L.L[n].b,o=W[n].offset;for(const [s,t] of [[.5,.5],[.15,.15],[.85,.15],[.15,.85],[.85,.85]]){const x=lerp(b[0],b[2],s)+o[0],z=lerp(b[1],b[3],t)+o[2],u=unit(x,z);pins.push([x,z,lerp(g[0],g[2],s)-u[0],lerp(g[3],g[1],t)-u[1]]);}}
const WS=8,wx=Math.ceil(NX/WS)+1,wz=Math.ceil(NZ/WS)+1,warp=new Float32Array(wx*wz*2);
for(let j=0;j<wz;j++)for(let i=0;i<wx;i++){const x=X0+i*WS*CELL,z=Z0+j*WS*CELL;let s=1e-9,a=0,b=0;for(const p of pins){const w=1/((p[0]-x)**2+(p[1]-z)**2+900)**1.5;s+=w;a+=w*p[2];b+=w*p[3];}warp[(j*wx+i)*2]=a/s;warp[(j*wx+i)*2+1]=b/s;}
const map=fs.readFileSync(MAP),mw=4096,mh=8192,mo=map.length-mw*mh*4,G=new Uint8Array(mw*mh);for(let i=0;i<mw*mh;i++){const q=mo+i*4;G[i]=(map[q]+map[q+1]+map[q+2])/3;}
export const place=(x,z)=>{const u=unit(x,z),i=clamp((x-X0)/CELL/WS,0,wx-1.001),j=clamp((z-Z0)/CELL/WS,0,wz-1.001),a=i|0,b=j|0,c=i-a,d=j-b,at=k=>lerp(lerp(warp[(b*wx+a)*2+k],warp[(b*wx+a+1)*2+k],c),lerp(warp[((b+1)*wx+a)*2+k],warp[((b+1)*wx+a+1)*2+k],c),d);return [(u[0]+at(0))/1024*mw,(u[1]+at(1))/2634*mh];};
const tone=new Float32Array(N),mapped=new Uint8Array(N);
for(let j=0;j<NZ;j++)for(let i=0;i<NX;i++){const [X,Y]=place(X0+i*CELL,Z0+j*CELL);const q=j*NX+i;mapped[q]=X>=2&&Y>=2&&X<mw-3&&Y<mh-3?1:0;let s=0;const x=clamp(X|0,2,mw-3),y=clamp(Y|0,2,mh-3);for(let b=-1;b<=1;b++)for(let a=-1;a<=1;a++)s+=G[(y+b)*mw+x+a];tone[q]=s/9;}
const blur=(src,r)=>{let a=Float32Array.from(src),b=new Float32Array(N);for(let turn=0;turn<2;turn++){for(let j=0;j<NZ;j++){let s=0;for(let i=-r;i<=r;i++)s+=a[j*NX+clamp(i,0,NX-1)];for(let i=0;i<NX;i++){b[j*NX+i]=s/(2*r+1);s+=a[j*NX+Math.min(NX-1,i+r+1)]-a[j*NX+Math.max(0,i-r)];}}for(let i=0;i<NX;i++){let s=0;for(let j=-r;j<=r;j++)s+=b[clamp(j,0,NZ-1)*NX+i];for(let j=0;j<NZ;j++){a[j*NX+i]=s/(2*r+1);s+=b[Math.min(NZ-1,j+r+1)*NX+i]-b[Math.max(0,j-r)*NX+i];}}}return a;};
const wide=blur(tone,8),near=blur(tone,2),sq=blur(tone.map((v,q)=>(v-near[q])**2),4); // brightness and grain

// --- waters: large even dark places
const water=new Uint8Array(N),seen=new Uint8Array(N),waters=[];
const dark=q=>mapped[q]&&near[q]<30&&sq[q]<22&&!known[q]&&dist[q]>12;
for(let q0=0;q0<N;q0++){if(seen[q0]||!dark(q0))continue;const st=[q0],all=[];seen[q0]=1;while(st.length){const q=st.pop(),i=q%NX;all.push(q);for(const r of [i?q-1:q,i<NX-1?q+1:q,q-NX,q+NX])if(r>=0&&r<N&&!seen[r]&&dark(r)){seen[r]=1;st.push(r);}}if(all.length>260){for(const q of all)water[q]=waters.length+1;waters.push({cells:all.length,all});}}

// --- height: a calm surface hung on the edges of the locations
function hang(fixed,h){
    const levels=[{w:NX,h:NZ,f:fixed,v:h}];while(levels.at(-1).w>12){const p=levels.at(-1),w=Math.ceil(p.w/2),hh=Math.ceil(p.h/2),f=new Uint8Array(w*hh),v=new Float32Array(w*hh),c=new Uint8Array(w*hh);for(let j=0;j<p.h;j++)for(let i=0;i<p.w;i++)if(p.f[j*p.w+i]){const q=(j>>1)*w+(i>>1);v[q]+=p.v[j*p.w+i];c[q]++;}for(let q=0;q<v.length;q++)if(c[q]){v[q]/=c[q];f[q]=1;}levels.push({w,h:hh,f,v});}
    for(let k=levels.length-1;k>=0;k--){const p=levels[k],up=levels[k+1];if(up)for(let j=0;j<p.h;j++)for(let i=0;i<p.w;i++)if(!p.f[j*p.w+i])p.v[j*p.w+i]=up.v[(j>>1)*up.w+(i>>1)];
        for(let turn=0;turn<(up?40:4000);turn++)for(let c=0;c<2;c++)for(let j=0;j<p.h;j++)for(let i=(j+c)&1;i<p.w;i+=2){const q=j*p.w+i;if(p.f[q])continue;const s=(p.v[j*p.w+Math.max(0,i-1)]+p.v[j*p.w+Math.min(p.w-1,i+1)]+p.v[Math.max(0,j-1)*p.w+i]+p.v[Math.min(p.h-1,j+1)*p.w+i])/4;p.v[q]+=(s-p.v[q])*(up?1.5:1);}}
    return levels[0].v;
}
// Hills at the very edges of locations are scenery. Seen from far they must not lift the whole land, so
// the calm surface hangs on the ground where people walk and meets the hills only close by.
const base=new Float32Array(N),fix=new Uint8Array(N);for(let q=0;q<N;q++)if(known[q]&&dist[q]<9){fix[q]=1;base[q]=H[q];}hang(fix,base);
const edge=new Float32Array(N);for(let q=0;q<N;q++)edge[q]=known[q]?H[q]-base[q]:0;
// distance to the known ground and the excess height there, spread outwards
const far=new Float32Array(N).fill(1e9),src=new Int32Array(N).fill(-1);for(let q=0;q<N;q++)if(known[q]){far[q]=0;src[q]=q;}
for(let turn=0;turn<2;turn++){const see=(q,r)=>{const s=src[r];if(s<0)return;const d=Math.hypot(q%NX-s%NX,Math.floor(q/NX)-Math.floor(s/NX))*CELL;if(d<far[q]){far[q]=d;src[q]=s;}};
    for(let j=0;j<NZ;j++){for(let i=0;i<NX;i++){const q=j*NX+i;if(i)see(q,q-1);if(j){see(q,q-NX);if(i)see(q,q-NX-1);if(i<NX-1)see(q,q-NX+1);}}for(let i=NX-2;i>=0;i--)see(j*NX+i,j*NX+i+1);}
    for(let j=NZ-1;j>=0;j--){for(let i=NX-1;i>=0;i--){const q=j*NX+i;if(i<NX-1)see(q,q+1);if(j<NZ-1){see(q,q+NX);if(i)see(q,q+NX-1);if(i<NX-1)see(q,q+NX+1);}}for(let i=1;i<NX;i++)see(j*NX+i,j*NX+i-1);}}
const excess=new Float32Array(N);{const b=new Float32Array(N),f=new Uint8Array(N);for(let q=0;q<N;q++){if(known[q]){f[q]=1;b[q]=edge[q];}else if(far[q]>150){f[q]=1;}}hang(f,b);for(let q=0;q<N;q++)excess[q]=known[q]?edge[q]:b[q]*(1-smooth(far[q]/150)*.3);}
const hash=(i,j)=>{let h=Math.imul(i,374761393)+Math.imul(j,668265263)|0;h=Math.imul(h^h>>>13,1274126177);return ((h^h>>>16)>>>0)/4294967295;},noise=(x,z)=>{const i=Math.floor(x),j=Math.floor(z),u=smooth(x-i),v=smooth(z-j);return lerp(lerp(hash(i,j),hash(i+1,j),u),lerp(hash(i,j+1),hash(i+1,j+1),u),v)*2-1;};
const Y=new Float32Array(N);for(let j=0;j<NZ;j++)for(let i=0;i<NX;i++){const q=j*NX+i;if(known[q]){Y[q]=H[q];continue;}const x=i*CELL,z=j*CELL,r=smooth(far[q]/110),wood=clamp((78-wide[q])/40,.35,1);Y[q]=base[q]+excess[q]+r*wood*(noise(x/210,z/210)*8+noise(x/83+9,z/83)*3.2+noise(x/31,z/31+5)*.9);}

// --- roads: every passage leads to its other end along the bright line of the map
const line=new Float32Array(N);for(let q=0;q<N;q++)line[q]=clamp((near[q]-wide[q])/26,0,1);
const GS=2,gx=NX/GS,gz=NZ/GS,cost=new Float32Array(gx*gz);
for(let j=0;j<gz;j++)for(let i=0;i<gx;i++){let c=0,bad=0,wet=0,l=0;for(let b=0;b<GS;b++)for(let a=0;a<GS;a++){const q=(j*GS+b)*NX+i*GS+a;l=Math.max(l,line[q]);if(water[q])wet++;if(known[q]&&dist[q]>6){const s=Math.max(Math.abs(Y[q]-Y[q-1]),Math.abs(Y[q]-Y[q+1]),Math.abs(Y[q]-Y[q-NX]),Math.abs(Y[q]-Y[q+NX]))/CELL;bad=Math.max(bad,s);}else if(!known[q]&&solid[q])bad=Math.max(bad,1.5);}
    c=1+(1-l)*1.6+wet*12+(bad>.3?(bad-.3)*40:0);cost[j*gx+i]=c;}
class Heap{constructor(){this.a=[];}push(k,v){const a=this.a;let i=a.length;a.push([k,v]);while(i){const p=(i-1)>>1;if(a[p][0]<=k)break;a[i]=a[p];i=p;}a[i]=[k,v];}pop(){const a=this.a,t=a[0],l=a.pop();if(a.length){let i=0;for(;;){let c=2*i+1;if(c>=a.length)break;if(c+1<a.length&&a[c+1][0]<a[c][0])c++;if(a[c][0]>=l[0])break;a[i]=a[c];i=c;}a[i]=l;}return t;}}
const ends=new Map();for(const l of world.links){if(l.from===l.to)continue;const a=W[l.from].offset,b=W[l.to].offset,p=l.p.map((v,k)=>v+a[k]);let q=l.q.map((v,k)=>v+b[k]),best=1e9;for(const m of world.links)if(m.from===l.to&&m.to===l.from){const e=m.p.map((v,k)=>v+b[k]),d=Math.hypot(e[0]-q[0],e[2]-q[2]);if(d<best&&d<160){best=d;q=e;}}const key=[p,q].map(e=>`${Math.round(e[0]/20)},${Math.round(e[2]/20)}`).sort().join('|');if(!ends.has(key))ends.set(key,{from:l.from,to:l.to,p,q});}
const clear=fs.existsSync(`${TMP}/clear.bin`)?new Uint8Array(fs.readFileSync(`${TMP}/clear.bin`)):new Uint8Array(N),roads=[],best=new Float32Array(gx*gz),back=new Int32Array(gx*gz);
for(const e of ends.values()){
    const g=p=>clamp(Math.round((p[2]-Z0)/CELL/GS),0,gz-1)*gx+clamp(Math.round((p[0]-X0)/CELL/GS),0,gx-1),s=g(e.p),t=g(e.q),tx=t%gx,tz=Math.floor(t/gx);best.fill(1e9);best[s]=0;back[s]=-1;const h=new Heap();h.push(0,s);let ok=false;
    while(h.a.length){const [,q]=h.pop();if(q===t){ok=true;break;}const i=q%gx,j=Math.floor(q/gx);for(let b=-1;b<=1;b++)for(let a=-1;a<=1;a++){if(!a&&!b)continue;const x=i+a,z=j+b;if(x<1||z<1||x>=gx-1||z>=gz-1)continue;const r=z*gx+x,d=best[q]+Math.hypot(a,b)*(cost[r]+cost[q])/2;if(d<best[r]-1e-4){best[r]=d;back[r]=q;h.push(d+Math.hypot(x-tx,z-tz),r);}}}
    if(!ok){console.log('no way',e.from,e.to);continue;}
    let pts=[];for(let q=t;q>=0;q=back[q])pts.push([X0+q%gx*CELL*GS,Z0+Math.floor(q/gx)*CELL*GS]);pts.reverse();pts[0]=[e.p[0],e.p[2]];pts[pts.length-1]=[e.q[0],e.q[2]];
    for(let k=0;k<6;k++)pts=pts.map((p,i)=>i&&i<pts.length-1?[(pts[i-1][0]+2*p[0]+pts[i+1][0])/4,(pts[i-1][1]+2*p[1]+pts[i+1][1])/4]:p);
    const at=(F,x,z)=>{const i=(x-X0)/CELL,j=(z-Z0)/CELL,a=i|0,b=j|0,c=i-a,d=j-b,q=b*NX+a;return lerp(lerp(F[q],F[q+1],c),lerp(F[q+NX],F[q+NX+1],c),d);};
    const bound=pts.map(p=>known[Math.round((p[1]-Z0)/CELL)*NX+Math.round((p[0]-X0)/CELL)]),y=pts.map(p=>at(Y,...p));y[0]=bound[0]?y[0]:e.p[1];y[y.length-1]=bound.at(-1)?y.at(-1):e.q[1];
    for(let k=0;k<400;k++)for(let i=1;i<y.length-1;i++)if(!bound[i])y[i]=(y[i-1]+y[i+1])/2*.9+y[i]*.1;
    const inside=pts.map(p=>dist[Math.round((p[1]-Z0)/CELL)*NX+Math.round((p[0]-X0)/CELL)]<9);let steep=0;for(let i=1;i<y.length;i++)if(!inside[i]&&!inside[i-1])steep=Math.max(steep,Math.abs(y[i]-y[i-1])/Math.hypot(pts[i][0]-pts[i-1][0],pts[i][1]-pts[i-1][1]));
    for(let i=0;i<pts.length;i++){if(!bound[i])continue;const s=Math.max(i?Math.abs(y[i]-y[i-1])/Math.hypot(pts[i][0]-pts[i-1][0],pts[i][1]-pts[i-1][1]):0,i<pts.length-1?Math.abs(y[i]-y[i+1])/Math.hypot(pts[i][0]-pts[i+1][0],pts[i][1]-pts[i+1][1]):0);if(s<.42)continue;for(let b=-4;b<=4;b++)for(let a=-4;a<=4;a++){const q=(Math.round((pts[i][1]-Z0)/CELL)+b)*NX+Math.round((pts[i][0]-X0)/CELL)+a;if(Math.hypot(a,b)<4.2&&dist[q]>8)clear[q]=1;}}
    let len=0;for(let i=1;i<pts.length;i++)len+=Math.hypot(pts[i][0]-pts[i-1][0],pts[i][1]-pts[i-1][1]);
    roads.push({from:e.from,to:e.to,length:Math.round(len),steep:+steep.toFixed(2),points:pts.map((p,i)=>[+p[0].toFixed(1),+y[i].toFixed(2),+p[1].toFixed(1)])});}
fs.writeFileSync(`${TMP}/clear.bin`,clear);
// distance to the nearest road, with its height
const rd=new Float32Array(N).fill(1e9),ry=new Float32Array(N);
for(const r of roads)for(let i=1;i<r.points.length;i++){const p=r.points[i-1],q=r.points[i],dx=q[0]-p[0],dz=q[2]-p[2],l2=dx*dx+dz*dz||1,R=48,i0=Math.max(0,Math.floor((Math.min(p[0],q[0])-R-X0)/CELL)),i1=Math.min(NX-1,Math.ceil((Math.max(p[0],q[0])+R-X0)/CELL)),j0=Math.max(0,Math.floor((Math.min(p[2],q[2])-R-Z0)/CELL)),j1=Math.min(NZ-1,Math.ceil((Math.max(p[2],q[2])+R-Z0)/CELL));for(let j=j0;j<=j1;j++)for(let k=i0;k<=i1;k++){const x=X0+k*CELL,z=Z0+j*CELL,t=clamp(((x-p[0])*dx+(z-p[2])*dz)/l2,0,1),d=Math.hypot(x-p[0]-t*dx,z-p[2]-t*dz),c=j*NX+k;if(d<rd[c]){rd[c]=d;ry[c]=lerp(p[1],q[1],t);}}}
for(let q=0;q<N;q++)if(!known[q]&&rd[q]<44)Y[q]=lerp(ry[q],Y[q],smooth((rd[q]-6)/38));

// --- water lies low and flat, its banks come down to it
const wet=new Float32Array(N).fill(1e9),which=new Uint8Array(N);
for(const [k,w] of waters.entries()){const shore=[];for(const q of w.all)for(const r of [q-1,q+1,q-NX,q+NX])if(r>=0&&r<N&&!water[r])shore.push(Y[r]);shore.sort((a,b)=>a-b);w.level=shore[Math.floor(shore.length*.12)]-.8;for(const q of w.all){wet[q]=0;which[q]=k+1;}}
for(let turn=0;turn<2;turn++){const see=(q,r,d)=>{if(wet[r]+d<wet[q]){wet[q]=wet[r]+d;which[q]=which[r];}};const D=CELL*1.414;for(let q=NX+1;q<N;q++){see(q,q-1,CELL);see(q,q-NX,CELL);see(q,q-NX-1,D);see(q,q-NX+1,D);}for(let q=N-NX-2;q>=0;q--){see(q,q+1,CELL);see(q,q+NX,CELL);see(q,q+NX+1,D);see(q,q+NX-1,D);}}
const inland=new Float32Array(N).fill(0);{const b=blur(water.map(v=>v?1:0),3);for(let q=0;q<N;q++)inland[q]=b[q];}
for(let q=0;q<N;q++){if(known[q]||!which[q])continue;const l=waters[which[q]-1].level;if(water[q])Y[q]=l-.3-3.2*smooth((inland[q]-.45)/.55);else if(wet[q]<90){const t=smooth(wet[q]/90),r=rd[q]<10?1:0;Y[q]=Math.max(l+.25+wet[q]*.02,lerp(l+.4,Y[q],r?1:t));}}
// What grows and stands where: 1 forest, 2 open land, 3 built-up or bare, 4 water, 5 road
const kind=new Uint8Array(N);for(let q=0;q<N;q++)kind[q]=water[q]?4:rd[q]<4?5:wide[q]>104?3:near[q]<66?1:2;
for(let j=0;j<NZ;j++)for(let i=0;i<NX;i++){const q=j*NX+i;if(!mapped[q])kind[q]=noise(i/40,j/40)+noise(i/13,j/13)*.5>-.25?1:2;}
fs.writeFileSync(`${TMP}/height.bin`,Buffer.from(Y.buffer));fs.writeFileSync(`${TMP}/kind.bin`,kind);fs.writeFileSync(`${TMP}/known.bin`,known);fs.writeFileSync(`${TMP}/solid.bin`,solid);fs.writeFileSync(`${TMP}/road.bin`,Buffer.from(rd.buffer));fs.writeFileSync(`${TMP}/warp.bin`,Buffer.from(warp.buffer));
fs.writeFileSync(`${TMP}/land.json`,JSON.stringify({waters:waters.map(w=>({cells:w.cells,level:+w.level.toFixed(2)})),roads}));
fs.writeFileSync(`${TMP}/water.bin`,which.map((v,q)=>water[q]?v:wet[q]<8?v:0));
const part=[0,0,0,0,0,0];for(let q=0;q<N;q++)if(!known[q])part[kind[q]]++;let slope=0,steepn=0;for(let q=NX;q<N-NX;q++)if(!known[q]){const s=Math.max(Math.abs(Y[q]-Y[q-1]),Math.abs(Y[q]-Y[q-NX]))/CELL;if(s>1)steepn++;slope=Math.max(slope,s);}
console.log('new land',((N-known.reduce((a,b)=>a+b,0))*16/1e6).toFixed(1),'km2, forest',part[1],'open',part[2],'bare',part[3],'water',part[4],'road',part[5],'steepest',slope.toFixed(1),'steep corners',steepn);
console.log('roads',roads.length,'steepest',roads.filter(r=>r.steep>.45).map(r=>`${r.from}-${r.to} ${r.steep}`).join(', ')||'none over 0.45');console.log('waters',waters.map(w=>w.cells+'@'+w.level.toFixed(1)).join(' '));
// --- a look from above
const w=NX,h=NZ,d=Buffer.alloc(w*h*3),C=[[0,0,0],[58,84,46],[126,124,78],[150,142,132],[40,70,110],[230,200,120]];
for(let j=0;j<h;j++)for(let i=0;i<w;i++){const q=(NZ-1-j)*NX+i,e=clamp(q+1,0,N-1),u=clamp(q+NX,0,N-1),l=clamp(1+(Y[q]-Y[e])*.12+(Y[q]-Y[u])*.12,.35,1.6),c=known[q]?[150,60+own[q]*7,170-own[q]*5]:C[kind[q]];for(let k=0;k<3;k++)d[(j*w+i)*3+k]=clamp(c[k]*l,0,255);}
const crc=t=>{let c=~0;for(const v of t){c^=v;for(let k=0;k<8;k++)c=c>>>1^(c&1?0xedb88320:0);}return ~c>>>0;},ch=(t,v)=>{const l=Buffer.alloc(4),e=Buffer.alloc(4),q=Buffer.concat([Buffer.from(t),v]);l.writeUInt32BE(v.length);e.writeUInt32BE(crc(q));return Buffer.concat([l,q,e]);},I=Buffer.alloc(13);I.writeUInt32BE(w);I.writeUInt32BE(h,4);I[8]=8;I[9]=2;const raw=Buffer.alloc(h*(w*3+1));for(let j=0;j<h;j++)d.copy(raw,j*(w*3+1)+1,j*w*3,(j+1)*w*3);
fs.writeFileSync(`${TMP}/land.png`,Buffer.concat([Buffer.from([137,80,78,71,13,10,26,10]),ch('IHDR',I),ch('IDAT',zlib.deflateSync(raw)),ch('IEND',Buffer.alloc(0))]));
