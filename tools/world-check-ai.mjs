// Can one walk from every location to every other over the joined navigation?
//   node tools/world-check-ai.mjs <world.ai> <tables folder> <work folder>
import fs from 'node:fs';
const [AI,TABLES,TMP]=process.argv.slice(2),b=fs.readFileSync(AI),n=b.readUInt32LE(4),group=new Int32Array(n).fill(-1),names=fs.readdirSync(TABLES).filter(f=>f.endsWith('.bin')&&f!=='land.bin').map(f=>f.slice(0,-4)),stack=new Uint32Array(n),size=[];
for(let s=0;s<n;s++){if(group[s]>=0)continue;let k=0,c=0;stack[k++]=s;group[s]=size.length;while(k){const v=stack[--k];c++;for(let e=0;e<4;e++){const t=b.readUInt32LE(56+v*28+e*4);if(t<n&&group[t]<0){group[t]=size.length;stack[k++]=t;}}}size.push(c);}
const main=new Map();for(const m of names){const t=fs.readFileSync(`${TABLES}/${m}.bin`),c=new Map();for(let i=0;i<t.length;i+=4){const g=group[t.readUInt32LE(i)];c.set(g,(c.get(g)||0)+1);}const [g,k]=[...c].sort((a,b)=>b[1]-a[1])[0];if(!main.has(g))main.set(g,[]);main.get(g).push(`${m} ${(k/t.length*400).toFixed(0)}%`);}
for(const [g,l] of main)console.log('together',l.length,l.join(', '));
const land=JSON.parse(fs.readFileSync(`${TMP}/land.json`,'utf8')).roads;console.log('roads',land.length);
