// Laboratories and undergrounds become rooms of the same world: no loading behind their doors.
// They stand in a row east of the land, out of sight and out of hearing of everything else.
// Run after world-ai.mjs, and after world-list.mjs has written the list again.
//   node tools/world-below.mjs <unpacked locations> <world.json> <level folder> <tables folder> <unpacked all.spawn>
import fs from 'node:fs';
import {createHash} from 'node:crypto';
const [SRC,WORLD,OUT,TABLES,SPAWN]=process.argv.slice(2),W=JSON.parse(fs.readFileSync(WORLD,'utf8')),CELL=.7,NODE=28,NONE=0xffffffff;
// The entrance of each one is in the second location.
const ROOMS={l03u_agr_underground:'l03_agroprom',l04u_labx18:'l04_darkvalley',l08u_brainlab:'l08_yantar',l10u_bunker:'l10_radar',jupiter_underground:'jupiter',labx8:'pripyat',l12u_sarcofag:'l12_stancia',l12u_control_monolith:'l12_stancia_2',l13u_warlab:'l13_generators'};
const X=3600,GAP=620; // metres: nobody wakes up, no collision is read behind the wall
const chunks=(d,s=0,e=d.length)=>{const r=[];while(s+8<=e){const id=d.readUInt32LE(s)&0x7fffffff,n=d.readUInt32LE(s+4);r.push({id,s:s+8,e:s+8+n});s+=8+n;}return r;};
const snap=v=>+(Math.round(v/14)*14).toFixed(1),below={},maps={};
let from=-1e9;
const H=Buffer.alloc(56),read=fs.openSync(`${OUT}/world.ai`,'r');fs.readSync(read,H,0,56,0);fs.closeSync(read);const north=H.readFloatLE(36)-14;
for(const [n,up] of Object.entries(ROOMS)){
    const dir=`${SRC}/${n}/gamedata/levels/${n}`,a=fs.readFileSync(`${dir}/level.ai`),d=fs.readFileSync(`${dir}/level`),top=chunks(d),get=id=>top.find(c=>c.id===id);
    if(a.readUInt32LE(0)!==10||Math.abs(a.readFloatLE(8)-CELL)>1e-4)throw Error(`Not an ordinary map: ${n}`);
    const f=fs.openSync(`${dir}/level.cform`),c=Buffer.alloc(36);fs.readSync(f,c,0,36,0);fs.closeSync(f);
    const b=[12,16,20,24,28,32].map(k=>c.readFloatLE(k)),lo=[16,20,24].map(k=>a.readFloatLE(k)),hi=[28,32,36].map(k=>a.readFloatLE(k));
    const z=snap(Math.max(W.locations[up].offset[2]-(b[2]+b[5])/2,from+GAP-b[2]));from=z+b[5];
    below[n]={above:up,offset:[snap(X-(b[0]+b[3])/2),0,z],nodes:a.readUInt32LE(4),sectors:chunks(d,get(8).s,get(8).e).length,visuals:chunks(d,get(3).s,get(3).e).length,vertices:c.readUInt32LE(4),triangles:c.readUInt32LE(8),bounds:b,walk:[lo[0],lo[2],hi[0],hi[2]].map(v=>+v.toFixed(2))};
    maps[n]={b:a,lo,hi};
}
// The row must end where the map of navigation ends: those at its end move back.
let end=north;for(const o of Object.values(below).reverse()){if(o.offset[2]+o.bounds[5]>end)o.offset[2]=+(Math.floor((end-o.bounds[5])/14)*14).toFixed(1);end=o.offset[2]+o.bounds[2]-GAP;}
// --- where the doors are: the map of the player shows a room at its door
{const blocks=n=>fs.readFileSync(`${SPAWN}/${n}`,'latin1').replaceAll('\r\n','\n').trim().split(/\n\n(?=\[)/),get=(b,k)=>b.match(new RegExp(`^${k.replaceAll('.','\\.')} = (.*)$`,'m'))?.[1];
const level=new Map(blocks('graphs_levels.ltx').map(b=>[get(b,'id'),get(b,'name')])),of=blocks('graphs_vertices.ltx').map(b=>level.get(get(b,'level_id')));
for(const b of blocks('alife_spawns.ltx')){const o=below[get(b,'level_changer.dest_level_name')],up=of[+get(b,'abstract.game_vertex_id')];if(!o||up!==o.above)continue;
    const p=get(b,'position').split(',').map(Number),q=get(b,'level_changer.dest_position').split(',').map(Number),s=W.locations[up].offset;(o.doors??=[]).push([0,2].map(k=>p[k]+s[k]-q[k]-o.offset[k]));}
for(const [n,o] of Object.entries(below)){if(!o.doors)throw Error(`${n} has no door`);o.door=[0,1].map(k=>+(o.doors.reduce((s,d)=>s+d[k],0)/o.doors.length).toFixed(1));delete o.doors;}}
// --- the list of the engine
const v3=v=>v.map(x=>+x.toFixed(3)).join(', '),file=`${OUT}/world.ltx`;let text=fs.readFileSync(file,'latin1');
text=text.split(/(?=^\[)/m).filter(s=>!Object.keys(ROOMS).some(n=>s.startsWith(`[${n}]`)));
const own=Object.entries(below).map(([n,o])=>`[${n}]\r\noffset = ${v3(o.offset)}\r\nbounds_min = ${v3(o.bounds.slice(0,3))}\r\nbounds_max = ${v3(o.bounds.slice(3))}\r\nwalk = ${v3(o.walk)}\r\nvertices = ${o.vertices}\r\ntriangles = ${o.triangles}\r\nsectors = ${o.sectors}\r\nabove = ${o.above}\r\ndoor = ${v3(o.door)}\r\n\r\n`);
const land=text.findIndex(s=>s.startsWith('[land_'));text.splice(land<0?text.length:land,0,...own);fs.writeFileSync(file,text.join('').replace(/([^\n])(\[)/g,(m,a,b)=>a===' '||a===','?m:`${a}\r\n${b}`),'latin1');
// --- navigation: their cells go to the end, the numbers of the others stay
const name=`${OUT}/world.ai`,h=Buffer.alloc(56),fd=fs.openSync(name,'r+');fs.readSync(fd,h,0,56,0);
const base=W.cells??h.readUInt32LE(4),g=o=>h.readFloatLE(o),x0=Math.round(g(16)/CELL),z0=Math.round(g(24)/CELL),y0=g(20),fy=g(12),row=Math.round(g(36)/CELL)-z0+1;
W.cells=base;W.below=below;
const list=[];
for(const [n,o] of Object.entries(below)){
    const m=maps[n],own=Math.floor((m.hi[2]-m.lo[2])/CELL+1e-5+1.5),X0=Math.round((m.lo[0]+o.offset[0])/CELL),Z0=Math.round((m.lo[2]+o.offset[2])/CELL),slip=[(m.lo[0]+o.offset[0])/CELL-X0,(m.lo[2]+o.offset[2])/CELL-Z0];
    if(slip.some(s=>Math.abs(s)>.02))console.log('off the lattice',n,slip);
    m.first=list.length;
    for(let i=0,p=56;i<o.nodes;i++,p+=23){const xz=m.b.readUIntLE(p+18,3),x=X0+Math.floor(xz/own),z=Z0+xz%own,y=m.lo[1]+m.b.readUInt16LE(p+21)/65535*m.b.readFloatLE(12)+o.offset[1];
        if(z<z0||z-z0>=row||x<=x0||y<y0||y>y0+fy)throw Error(`${n} does not fit into the map`);list.push({n,i,p,xz:(x-x0)*row+z-z0,y,x});}
}
const order=list.map((_,i)=>i).sort((a,b)=>list[a].xz-list[b].xz||list[a].y-list[b].y),place=new Uint32Array(list.length);order.forEach((q,i)=>{place[q]=base+i;});
const last=Buffer.alloc(NODE);fs.readSync(fd,last,0,NODE,56+(base-1)*NODE);if(list[order[0]].xz<=last.readUInt32LE(22))throw Error('The rooms must stand east of the land');
const out=Buffer.alloc(list.length*NODE);let far=0;
list.forEach((c,q)=>{const m=maps[c.n],b=m.b,o=c.p,p=(place[q]-base)*NODE,count=below[c.n].nodes,l=[b.readUInt32LE(o)&0x7fffff,(b.readUInt32LE(o+2)>>>7)&0x7fffff,(b.readUInt32LE(o+5)>>>6)&0x7fffff,(b.readUInt32LE(o+8)>>>5)&0x7fffff];
    for(let k=0;k<4;k++)out.writeUInt32LE(l[k]<count?place[m.first+l[k]]:NONE,p+k*4);b.copy(out,p+16,o+12,o+18);out.writeUInt32LE(c.xz,p+22);out.writeUInt16LE(Math.round((c.y-y0)/fy*65535),p+26);far=Math.max(far,c.x);});
for(const [n,o] of Object.entries(below))fs.writeFileSync(`${TABLES}/${n}.bin`,Buffer.from(place.slice(maps[n].first,maps[n].first+o.nodes).buffer));
fs.writeSync(fd,out,0,out.length,56+base*NODE);fs.ftruncateSync(fd,56+(base+list.length)*NODE);
h.writeUInt32LE(base+list.length,4);h.writeFloatLE((far+2)*CELL,28);
const md=createHash('md5'),part=Buffer.alloc(1<<24);for(let p=56,k;(k=fs.readSync(fd,part,0,part.length,p))>0;p+=k)md.update(part.subarray(0,k));md.digest().copy(h,40);
fs.writeSync(fd,h,0,56,0);fs.closeSync(fd);fs.writeFileSync(WORLD,JSON.stringify(W,null,1));
for(const [n,o] of Object.entries(below))console.log(n.padEnd(22),'at',o.offset.join(', ').padEnd(18),'cells',o.nodes,'triangles',o.triangles,'sectors',o.sectors);
console.log('cells',base+list.length,'of them in rooms',list.length);
