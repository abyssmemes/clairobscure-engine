// Completes the placement with heights, sizes and sectors and writes the list the engine reads.
//   node tools/world-list.mjs <unpacked locations> <world.json> <passages> <level folder>
import fs from 'node:fs';
const [SRC,WORLD,LINKS,OUT]=process.argv.slice(2),W=JSON.parse(fs.readFileSync(WORLD,'utf8')),L=W.locations,names=Object.keys(L);
const chunks=(d,s=0,e=d.length)=>{const r=[];while(s+8<=e){const id=d.readUInt32LE(s)&0x7fffffff,n=d.readUInt32LE(s+4);r.push({id,s:s+8,e:s+8+n});s+=8+n;}return r;};
const ground=JSON.parse(fs.readFileSync(WORLD.replace(/\.json$/,'.ground.json'),'utf8'));
let vertices=0,triangles=0,sectors=1;
for(const n of names){
    const o=L[n],dir=`${SRC}/${n}/gamedata/levels/${n}`,d=fs.readFileSync(`${dir}/level`),top=chunks(d),get=id=>top.find(c=>c.id===id);
    const vis=chunks(d,get(3).s,get(3).e),sect=chunks(d,get(8).s,get(8).e);
    // The open air is the sector with the widest contents.
    const size=sect.map(s=>{const c=chunks(d,s.s,s.e).find(c=>c.id===2),v=vis[d.readUInt32LE(c.s)],h=v.s+8,b=[4,8,12,16,20,24].map(k=>d.readFloatLE(h+k));return (b[3]-b[0])*(b[5]-b[2]);});
    o.outdoor=size.indexOf(Math.max(...size));o.sectors=sect.length;o.visuals=vis.length;
    const rest=[...size].sort((a,b)=>b-a);o.second=+(rest[1]/rest[0]||0).toFixed(3);
    const f=fs.openSync(`${dir}/level.cform`),b=Buffer.alloc(36);fs.readSync(f,b,0,36,0);fs.closeSync(f);
    o.vertices=b.readUInt32LE(4);o.triangles=b.readUInt32LE(8);o.bounds=[12,16,20,24,28,32].map(k=>b.readFloatLE(k));
    const g=ground[n];o.walk=[Math.min(...g.map(c=>c[0])),Math.min(...g.map(c=>c[1])),Math.max(...g.map(c=>c[0])),Math.max(...g.map(c=>c[1]))];
    o.firstVertex=vertices;o.firstTriangle=triangles;o.firstSector=sectors;vertices+=o.vertices;triangles+=o.triangles;sectors+=o.sectors-1;
}
// Heights: people step from one location into the other at about the same level.
const links=JSON.parse(fs.readFileSync(LINKS,'utf8')).out.filter(l=>L[l.from]&&L[l.to]),up=Object.fromEntries(names.map(n=>[n,0]));
const same={l06_rostok:'l05_bar',l12_stancia_2:'l12_stancia'},of=n=>same[n]??n;
for(let turn=0;turn<4000;turn++)for(const n of names){if(n==='l01_escape'||same[n])continue;let s=0,k=0;for(const l of links){const a=of(l.from),b=of(l.to);if(a===b)continue;if(b===n){s+=up[a]+l.p[1]-l.q[1];k++;}else if(a===n){s+=up[b]+l.q[1]-l.p[1];k++;}}if(k)up[n]=s/k;}
let worst=[0];for(const n of names)L[n].offset[1]=+up[of(n)].toFixed(3);
for(const l of links){const e=Math.abs(L[l.from].offset[1]+l.p[1]-L[l.to].offset[1]-l.q[1]);if(e>worst[0])worst=[e,l.from,l.to];}
console.log('largest step between locations',worst[0].toFixed(1),'m',worst[1],worst[2]);
W.links=links.map(l=>({name:l.name,from:l.from,to:l.to,p:l.p,q:l.q}));
const f=v=>v.map(x=>+x.toFixed(3)).join(', ');let text='; Locations of the one world. Written by tools/world-list.mjs\r\n';
for(const n of names){const o=L[n];console.log(n.padEnd(20),'up',o.offset[1],'sectors',o.sectors,'open air',o.outdoor,'next',o.second,'visuals',o.visuals);
    text+=`\r\n[${n}]\r\noffset = ${f(o.offset)}\r\nbounds_min = ${f(o.bounds.slice(0,3))}\r\nbounds_max = ${f(o.bounds.slice(3))}\r\nwalk = ${f(o.walk)}\r\nvertices = ${o.vertices}\r\ntriangles = ${o.triangles}\r\nsectors = ${o.sectors}\r\noutdoor = ${o.outdoor}\r\n`;}
fs.mkdirSync(OUT,{recursive:true});fs.writeFileSync(`${OUT}/world.ltx`,text);fs.writeFileSync(WORLD,JSON.stringify(W,null,1));
console.log('vertices',vertices,'triangles',triangles,'sectors',sectors,'visuals',names.reduce((s,n)=>s+L[n].visuals,0));
