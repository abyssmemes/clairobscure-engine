// Turns a list of places into the plan the game follows. Heights are over the land.
//   node tools/films/plan.mjs stills|draft|film <scene.mjs> <work folder> <plan script> [film.mp4]
import fs from 'node:fs'; import path from 'node:path'; import {pathToFileURL} from 'node:url';
const [mode,scene,work,out,file]=process.argv.slice(2);
const root=path.resolve(import.meta.dirname,'../..'), S=await import(pathToFileURL(path.resolve(scene)).href);
const CELL=4,X0=-1920,Z0=-1072,NX=1120,NZ=2464, raw=fs.readFileSync(`${root}/.build/world/land/height.bin`), H=new Float32Array(raw.buffer,raw.byteOffset,raw.length/4);
const at=(i,j)=>H[Math.max(0,Math.min(NZ-1,j))*NX+Math.max(0,Math.min(NX-1,i))];
export const land=(x,z)=>{const u=(x-X0)/CELL,v=(z-Z0)/CELL,i=Math.floor(u),j=Math.floor(v),f=u-i,g=v-j;return (at(i,j)*(1-f)+at(i+1,j)*f)*(1-g)+(at(i,j+1)*(1-f)+at(i+1,j+1)*f)*g;};
const slash=p=>path.resolve(p).replaceAll('\\','\\\\')+'\\\\', q=JSON.stringify;
fs.mkdirSync(work,{recursive:true});
const setup=S.setup??[];
if(mode==='stills'){
  const rows=S.stills.map(([name,x,h,z,yaw,pitch,o={}])=>[x,(o.y??land(x,z)+h),z,yaw,pitch,o.fov??75,o.weather??'w_clear1',o.hour??9,o.far??3,name,o.near??.2,land(x,z)].map(v=>typeof v==='number'?+v.toFixed(4):v).join(' '));
  fs.writeFileSync(out,`stills=true\nwidth=12\npause=${S.pause??2500}\nout="${slash(work)}"\nsetup=${`{${setup.map(q)}}`}\ncmds={${S.stills.map(r=>q(r[6]?.cmd??''))}}\nrows=[[${rows.join('\n')}]]\n`);
  console.log(rows.length+' pictures');
}else{
  // Straight lines between the keys, then rounded, so that nothing in the way of the camera is sudden.
  const step=10,K=S.keys,T=K.at(-1).t,n=Math.round(T*step)+1,names=['x','y','z','yaw','pitch','fov','far','near','speed','light','glow','mist'];
  let prev={fov:75,far:3,near:.2,speed:60,light:.8,glow:0,mist:1};
  const keys=K.map(k=>{const r={...prev,...k};r.y=k.y??land(r.x,r.z)+(k.h??0);
    if(k.look){const [lx,ly,lz]=k.look,Y=typeof ly==='number'?land(lx,lz)+ly:+ly;r.yaw=Math.atan2(lx-r.x,lz-r.z);r.pitch=Math.atan2(Y-r.y,Math.hypot(lx-r.x,lz-r.z));}
    if(prev.yaw!==undefined)while(Math.abs(r.yaw-prev.yaw)>Math.PI)r.yaw+=r.yaw>prev.yaw?-2*Math.PI:2*Math.PI;
    delete r.look;prev=r;return r;});
  // A key with cut:true begins a new shot at once.
  const cuts=K.filter(k=>k.cut).map(k=>Math.round(k.t*step)),shot=i=>cuts.filter(c=>c<=i).length;
  const line=(name,t)=>{if(t<=keys[0].t)return keys[0][name];for(let i=1;i<keys.length;i++)if(t<=keys[i].t){const a=keys[i-1],b=keys[i],f=b.cut?(t>=b.t-1e-6?1:0):(t-a.t)/(b.t-a.t);
    return a[name]+(b[name]-a[name])*f;}return keys.at(-1)[name];};
  const round=(name,sigma)=>{const r=Math.ceil(sigma*step*3),w=[];let s=0;for(let i=-r;i<=r;i++){const v=Math.exp(-i*i/(2*(sigma*step)**2));w.push(v);s+=v;}
    return Array.from({length:n},(_,i)=>{let a=0,s=0;const mine=shot(i);for(let k=-r;k<=r;k++){if(shot(i+k)!==mine)continue;a+=w[k+r]*line(name,(i+k)/step);s+=w[k+r];}return a/s;});};
  const soft=S.soft??1.8,col=Object.fromEntries(names.map(k=>[k,round(k,k==='speed'||k==='near'?.6:soft)]));
  // hours on the way instead of the speed of the clock
  if(K.some(k=>k.clock!==undefined)){const c=K.filter(k=>k.clock!==undefined);keys.forEach(k=>{const b=c.findIndex(e=>e.t>=k.t);if(b<0)k.clock=c.at(-1).clock;else if(b===0)k.clock=c[0].clock;else{const p=c[b-1],q=c[b];k.clock=p.clock+(q.clock-p.clock)*(k.t-p.t)/(q.t-p.t);}});const h=round('clock',1.5);col.speed=h.map((v,i)=>Math.max(5,(h[Math.min(n-1,i+1)]-h[Math.max(0,i-1)])*3600*step/(i&&i<n-1?2:1)));}
  let low=[1e9,0],fast=[0,0];
  for(let i=0;i<n;i++){const c=col.y[i]-land(col.x[i],col.z[i]);if(c<low[0])low=[c,i/step];if(i){const v=Math.hypot(col.x[i]-col.x[i-1],col.y[i]-col.y[i-1],col.z[i]-col.z[i-1])*step;if(v>fast[0])fast=[v,i/step];}}
  // The clock of the game and the hours when the weather can turn.
  let hour=S.hour,clock=[];for(let i=0;i<n;i++){clock.push(hour);hour+=col.speed[i]/3600/step;}
  const when=t=>clock[Math.min(n-1,Math.round(t*step))];
  console.log(`${T} s, nearest to the land ${low[0].toFixed(1)} m at ${low[1]} s, fastest ${fast[0].toFixed(0)} m/s at ${fast[1]} s, from ${S.hour} to ${hour.toFixed(1)} h`);
  for(const e of S.events)console.log(`  ${e[0]} s = ${(when(e[0])%24).toFixed(2)} h  ${e[2]}`);
  const rows=Array.from({length:n},(_,i)=>names.map(k=>+col[k][i].toFixed(k==='yaw'||k==='pitch'?6:4)).concat(+land(col.x[i],col.z[i]).toFixed(2)).join(' '));
  const draft=mode==='draft';
  fs.writeFileSync(out,`width=${names.length+1}\ncuts={${cuts}}\nstep=${step}\nrate=${mode==='draft'?12:60}\nmegabits=${S.megabits??45}\nhour=${S.hour}\nweather="${S.weather}"\nout="${slash(work)}"\n${file?`file="${path.resolve(file).replaceAll('\\','\\\\')}"\n`:''}every=${(S.every??3)*(draft?12:120)}\nsetup={${setup.map(q)}}\nevents={${S.events.map(e=>`{${e.map(q)}}`)}}\nrows=[[${rows.join('\n')}]]\n`);
}
