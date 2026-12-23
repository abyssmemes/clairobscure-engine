// Shields that stop the sun or people were never meant to be seen, but from above they are. Hides them in the ready lists.
//   node tools/world-hide.mjs <unpacked locations> <level folder with .cut>
import fs from 'node:fs';
const [SRC,OUT]=process.argv.slice(2),chunks=(d,s=0,e=d.length)=>{const r=[];while(s+8<=e){const id=d.readUInt32LE(s)&0x7fffffff,k=d.readUInt32LE(s+4);r.push({id,s:s+8,e:s+8+k});s+=8+k;}return r;};
for(const f of fs.readdirSync(OUT).filter(f=>f.endsWith('.cut'))){
    const n=f.slice(0,-4),d=fs.readFileSync(`${SRC}/${n}/gamedata/levels/${n}/level`),top=chunks(d),sh=[],b=fs.readFileSync(`${OUT}/${f}`);let p=top.find(c=>c.id===2).s;
    for(let k=d.readUInt32LE(p),i=(p+=4,0);i<k;i++){const e=d.indexOf(0,p);sh.push(d.toString('latin1',p,e));p=e+1;}
    const v=top.find(c=>c.id===3);let hidden=0;chunks(d,v.s,v.e).forEach((c,i)=>{const h=chunks(d,c.s,c.e).find(e=>e.id===1).s;
        if(/prop_fake_/.test(sh[d.readUInt16LE(h+2)]??'')&&!(b[8+(i>>3)]>>(i&7)&1)){b[8+(i>>3)]|=1<<(i&7);hidden++;}});
    if(hidden)fs.writeFileSync(`${OUT}/${f}`,b);console.log(n.padEnd(20),'hidden',hidden);}
