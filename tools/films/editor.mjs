// A film of the editor from a list of steps: node tools/films/editor.mjs <scene.mjs> <out folder> [dry]
// The scene exports steps, an array of
//   ['say',seconds,'ru','en']          a caption from this moment
//   ['zoom',seconds,x,y,times]         a closer look, x and y are points of the window
//   ['wait',seconds]
//   ['cut'] and ['cut','on']           what is between them does not get into the film
//   [operation,{...}] or a function    any request of the bridge: hand, camera, open, live, world ...
// Records the window of the running editor and writes <name>.mp4 with <name>.txt for film.exe edit. dry runs without recording
import {spawn} from 'node:child_process';
import fs from 'node:fs';
import path from 'node:path';
import {pathToFileURL} from 'node:url';
import {request} from '../sdk-mcp/editor.mjs';
const [file,out,dry]=process.argv.slice(2),name=path.basename(file,'.mjs');
const scene=await import(pathToFileURL(path.resolve(file)).href);
const sleep=s=>new Promise(r=>setTimeout(r,s*1000));
const {pid}=await request('status',{});
fs.mkdirSync(out,{recursive:true});
const film=path.resolve(out,name+'.mp4'),stop=path.resolve(out,name+'.stop');
fs.rmSync(stop,{force:true});
let rec,done,start=Date.now();
if(!dry){
  rec=spawn(path.resolve('.build/film/film.exe'),['record',String(pid),film,'60',stop],{stdio:['ignore','pipe','inherit']});
  done=new Promise(r=>rec.on('exit',r));
  await new Promise(r=>rec.stdout.once('data',r)); start=Date.now();
}
const now=()=>(Date.now()-start)/1000;
const parts=[{from:.3,lines:[]}]; let W=2560,H=1440;
const part=()=>parts.at(-1);
try{
  for(const step of scene.steps){
    if(typeof step==='function'){await step({request,sleep});continue}
    const [op,...a]=step;
    if(op==='say')part().lines.push(['say',now(),a[0],a[1],a[2]]);
    else if(op==='zoom')part().lines.push(['zoom',now(),a[0],a[1]/W,(a[2]+36)/H,a[3]]);
    else if(op==='wait')await sleep(a[0]);
    else if(op==='cut'&&a[0]!=='on')part().to=now();
    else if(op==='cut')parts.push({from:now()+.15,lines:[]});
    else {const t=now();try{await request(op,a[0]??{},a[1]??90000)}catch(e){console.log(now().toFixed(1),op,JSON.stringify(a[0]).slice(0,120),'->',e.message.slice(0,200));if(!a[2]&&!scene.soft)throw e} if(process.env.LOUD)console.log(t.toFixed(1),now().toFixed(1),op,JSON.stringify(a[0]??{}).slice(0,90))}
  }
}finally{
  part().to??=now();
  await request('hand',{off:true}).catch(()=>{});
  if(rec){fs.writeFileSync(stop,'');await done}
}
const text=parts.filter(p=>p.to-p.from>.3).flatMap(p=>[['clip',film,p.from.toFixed(2),p.to.toFixed(2),scene.loud??1,.25,.25],...p.lines.map(([k,t,...r])=>[k,Math.max(0,t-p.from).toFixed(2),...r])]).map(l=>l.join('\t')).join('\n')+'\n';
if(!dry)fs.writeFileSync(path.resolve(out,name+'.txt'),text);
console.log('ready',now().toFixed(1),'s');
