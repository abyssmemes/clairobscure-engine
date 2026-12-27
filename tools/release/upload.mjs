// Sends the installer and its parts to a release on GitHub. What is already there whole is not sent again, so a broken
// upload is started once more with the same words: node tools/release/upload.mjs <folder> <owner/repo> <tag>
import {spawn,execFileSync} from 'node:child_process';
import fs from 'node:fs';
import path from 'node:path';
const [dir,repo,tag]=process.argv.slice(2);
if(!tag)throw Error('node tools/release/upload.mjs <folder> <owner/repo> <tag>');
const gh=process.env.GH??'C:/Program Files/GitHub CLI/gh.exe';
const there=()=>new Map(JSON.parse(execFileSync(gh,['release','view',tag,'-R',repo,'--json','assets'],{encoding:'utf8'})).assets.map(a=>[a.name,a]));
const files=fs.readdirSync(dir).filter(f=>/-Setup(-\d+\.bin|\.exe)$/.test(f)).map(f=>({f,size:fs.statSync(path.join(dir,f)).size}));
// The program goes last: whoever finds it finds all the parts
files.sort((a,b)=>a.f.endsWith('.exe')-b.f.endsWith('.exe')||a.f.localeCompare(b.f,'en',{numeric:true}));
const start=Date.now();let sent=0;
const send=f=>new Promise(ok=>spawn(gh,['release','upload',tag,path.join(dir,f),'-R',repo,'--clobber'],{stdio:'ignore'}).on('close',c=>ok(c===0)));
for(const {f,size} of files){
  for(let n=0;;++n){
    let a;try{a=there().get(f)}catch{}
    if(a&&a.size===size&&a.state!=='starter'){if(n)sent+=size;break}
    if(n===12){console.log('FAILED',f);process.exit(1)}
    if(n)await new Promise(r=>setTimeout(r,15000));
    await send(f);
  }
  console.log(f,(size/1e6|0)+' MB','average',(sent/1e6/((Date.now()-start)/1000)).toFixed(1)+' MB/s');
}
console.log('ALL THERE');
