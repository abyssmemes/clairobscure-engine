// Does the navigation lie on the ground? Compares the height of every cell of the roads with the land below it.
//   node tools/world-check-nav.mjs <world.ai> <tables folder> <land folder> [fix]
// With fix the heights are put right in place: links and order do not depend on them.
import fs from 'node:fs';
import {CELL as G,X0,Z0,NX} from './world-cut.mjs';
const [AI,TABLES,LAND,FIX]=process.argv.slice(2);
const b=fs.readFileSync(AI),head=b,raw=fs.readFileSync(`${LAND}/height.bin`),Y=new Float32Array(raw.buffer,raw.byteOffset,raw.length/4),C=head.readFloatLE(8),f=o=>head.readFloatLE(o),x0=f(16),lo=f(20),z0=f(24),hi=f(32),z1=f(36),row=Math.round((z1-z0)/C)+1;
const t=fs.readFileSync(`${TABLES}/land.bin`),step=[0,0,0,0,0],worst=[];
for(let i=0;i<t.length;i+=4){const p=56+t.readUInt32LE(i)*28,k=b.readUInt32LE(p+22),x=x0+Math.floor(k/row)*C,z=z0+k%row*C,y=lo+b.readUInt16LE(p+26)/65535*(hi-lo),u=(x-X0)/G,v=(z-Z0)/G,q=Math.floor(v)*NX+Math.floor(u),a=u%1,c=v%1,h=(Y[q]*(1-a)+Y[q+1]*a)*(1-c)+(Y[q+NX]*(1-a)+Y[q+NX+1]*a)*c,d=Math.abs(h-y);
    if(FIX&&d>.05)b.writeUInt16LE(Math.max(0,Math.min(65535,Math.round((h-lo)/(hi-lo)*65535))),p+26);
    step[d<.3?0:d<.7?1:d<1.5?2:d<4?3:4]++;if(d>1.5)worst.push([d,x,z,y,h]);}
console.log('cells of the roads',t.length/4,'off the ground by less than 0.3, 0.7, 1.5, 4 m and more:',step.join(' '));
for(const w of worst.sort((a,b)=>b[0]-a[0]).filter((_,i)=>i%Math.ceil(worst.length/15)===0))console.log('  ',w.map(v=>v.toFixed(1)).join(' '));
if(FIX)fs.writeFileSync(AI,b);
