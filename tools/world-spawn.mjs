// Moves the second location into the first one in the game graph, the spawn and the patrol paths.
//   node tools/world-spawn.mjs <unpacked all.spawn> <first level.ai> <second level.ai> <world level.ai> <output folder>
import fs from 'node:fs';

const [IN,F1,F2,FW,OUT]=process.argv.slice(2),ONE='l01_escape',TWO='l02_garbage',OFF=[74.9,17.5,1438.5],NONE=4294967295;
const read=n=>fs.readFileSync(`${IN}/${n}`,'latin1').replaceAll('\r\n','\n');
fs.rmSync(OUT,{recursive:true,force:true});fs.mkdirSync(OUT,{recursive:true});
const write=(n,t)=>fs.writeFileSync(`${OUT}/${n}`,t.replaceAll('\n','\r\n'),'latin1');

// --- navigation: where a cell of an old map is in the new one
function level(file){
    const b=fs.readFileSync(file),n=b.readUInt32LE(4),cell=b.readFloatLE(8),fy=b.readFloatLE(12),min=[16,20,24].map(o=>b.readFloatLE(o)),max=[28,32,36].map(o=>b.readFloatLE(o)),row=Math.floor((max[2]-min[2])/cell+1e-5+1.5);
    if(b.readUInt32LE(0)!==10||b.length!==56+n*23)throw Error(`Not a version 10 map: ${file}`);
    return {n,cell,min,row,b,guid:b.subarray(40,56),at:i=>{const p=56+i*23,xz=b.readUIntLE(p+18,3);return [min[0]+Math.floor(xz/row)*cell,min[1]+b.readUInt16LE(p+21)/65535*fy,min[2]+xz%row*cell];}};
}
const w=level(FW),key=(x,z)=>Math.round((x-w.min[0])/w.cell)*w.row+Math.round((z-w.min[2])/w.cell);
const cells=new Map();for(let i=0;i<w.n;i++){const k=w.b.readUIntLE(56+i*23+18,3),l=cells.get(k);if(l===undefined)cells.set(k,i);else if(Array.isArray(l))l.push(i);else cells.set(k,[l,i]);}
const find=(x,y,z)=>{const l=cells.get(key(x,z));if(l===undefined)return -1;if(!Array.isArray(l))return l;return l.reduce((p,q)=>Math.abs(w.at(q)[1]-y)<Math.abs(w.at(p)[1]-y)?q:p);};
const table=(l,off)=>{const t=new Int32Array(l.n);let lost=0;for(let i=0;i<l.n;i++){const p=l.at(i);t[i]=find(p[0]+off[0],p[1]+off[1],p[2]+off[2]);if(t[i]<0)lost++;}if(lost)throw Error(`${lost} cells have no place`);return t;};
const maps=[table(level(F1),[0,0,0]),table(level(F2),OFF)],offs=[[0,0,0],OFF];
const cell=(s,v)=>+v===NONE||+v>=maps[s].length?v:maps[s][v];
const f3=v=>v.map(x=>String(+x.toFixed(6))).join(','),shift=(s,v)=>s?f3(v.split(',').map((x,i)=>+x+OFF[i])):v;

// --- game graph
const blocks=t=>t.trim().split(/\n\n(?=\[)/),get=(b,k)=>b.match(new RegExp(`^${k.replaceAll('.','\\.')} = (.*)$`,'m'))?.[1],set=(b,k,v)=>b.replace(new RegExp(`^(${k.replaceAll('.','\\.')} = ).*$`,'m'),(_,p)=>p+v);
const levels=blocks(read('graphs_levels.ltx')),id=n=>levels.find(b=>get(b,'name')===n),L1=+get(id(ONE),'id'),L2=+get(id(TWO),'id'),origin=get(id(ONE),'offset').split(',').map(Number);
const guid=[...w.guid].reverse().map(x=>x.toString(16).padStart(2,'0')).join('').replace(/^(.{8})(.{4})(.{4})(.{4})/,'$1-$2-$3-$4-');
const verts=blocks(read('graphs_vertices.ltx')),side=[],pos=[];
const newVerts=verts.map((b,i)=>{const l=+get(b,'level_id'),s=l===L1?0:l===L2?1:-1;side[i]=s;if(s<0)return b;const p=shift(s,get(b,'level_point')),q=p.split(',').map(Number);pos[i]=q;
    b=set(set(set(b,'level_point',p),'game_point',f3(q.map((v,k)=>v+origin[k]))),'level_id',L1);return set(b,'level_vertex_id',cell(s,get(b,'level_vertex_id')));});
const range=s=>{const l=side.flatMap((v,i)=>v===s?[i]:[]);return [l[0],l.at(-1)];};
if(range(0)[1]+1!==range(1)[0])throw Error('Vertices of the two locations are not neighbours');
// Roads between locations become ordinary ones, with their true length.
const edges=blocks(read('graphs_edges.ltx')),pts=read('graphs_points.ltx').trim().split('\n\n'),edgeStart=Math.min(...verts.map(b=>+get(b,'edge_offset'))),pointStart=Math.min(...verts.map(b=>+get(b,'level_point_offset')));let crossed=0;
verts.forEach((b,i)=>{const s=side[i];if(s<0)return;const eo=+get(b,'edge_offset'),ec=+get(b,'edge_count');
    for(let k=0;k<ec;k++){const n=(eo-edgeStart)/6+k,e=edges[n],t=+get(e,'game_vertex_id');if(side[t]>=0&&side[t]!==s){edges[n]=set(e,'distance',Math.hypot(...pos[i].map((v,c)=>v-pos[t][c])).toFixed(3));crossed++;console.log('road',i,'to',t,get(edges[n],'distance'));}}
    const po=+get(b,'level_point_offset'),pc=+get(b,'level_point_count');for(let k=0;k<pc;k++){const n=(po-pointStart)/20+k;pts[n]=set(set(pts[n],'position',shift(s,get(pts[n],'position'))),'level_vertex_id',cell(s,get(pts[n],'level_vertex_id')));}});
if(!crossed)throw Error('The two locations are not connected');
for(const n of ['graphs_header.ltx','header.ltx'])fs.copyFileSync(`${IN}/${n}`,`${OUT}/${n}`);
write('graphs_vertices.ltx',newVerts.join('\n\n')+'\n');write('graphs_edges.ltx',edges.join('\n\n')+'\n');write('graphs_points.ltx',pts.join('\n\n')+'\n');
// The second location stays in the list, empty: scripts still ask for its name.
write('graphs_levels.ltx',levels.map(b=>get(b,'name')===ONE?set(b,'guid',guid):b).join('\n\n')+'\n');

// --- cross table: the game vertex of every navigation cell
{
    const b=fs.readFileSync(`${IN}/graphs_cross_tables.gct`),parts=[];for(let o=0;o<b.length;){const n=b.readUInt32LE(o);parts.push(b.subarray(o,o+n));o+=n;}
    const i1=levels.indexOf(id(ONE)),i2=levels.indexOf(id(TWO)),t=Buffer.alloc(48+w.n*6),done=new Uint8Array(w.n);
    parts[i1].copy(t,0,0,48);t.writeUInt32LE(t.length,0);t.writeUInt32LE(w.n,8);t.writeUInt32LE(parts[i1].readUInt32LE(12)+parts[i2].readUInt32LE(12),12);w.guid.copy(t,16);
    [i1,i2].forEach((k,s)=>{for(let i=0;i<maps[s].length;i++){const c=maps[s][i];parts[k].copy(t,48+c*6,48+i*6,54+i*6);done[c]=1;}});
    const own=pos.flatMap((p,i)=>p?[[i,...p]]:[]);let fresh=0;
    for(let i=0;i<w.n;i++){if(done[i])continue;const p=w.at(i);let best=0,d=1e9;for(const o of own){const e=Math.hypot(o[1]-p[0],o[3]-p[2]);if(e<d){d=e;best=o[0];}}t.writeUInt16LE(best,48+i*6);t.writeFloatLE(d,50+i*6);fresh++;}
    const empty=Buffer.from(parts[i2].subarray(0,48));empty.writeUInt32LE(48,0);empty.writeUInt32LE(0,8);empty.writeUInt32LE(0,12);parts[i2]=empty;
    parts[i1]=t;fs.writeFileSync(`${OUT}/graphs_cross_tables.gct`,Buffer.concat(parts));console.log('navigation cells',w.n,'new',fresh);
}

// --- objects
const arts=blocks(read('artefact_spawns.ltx')),artDone=new Set();let moved=0,closed=0,silenced=0,redirected=0;
const objects=blocks(read('alife_spawns.ltx')).map(b=>{
    let sunk=false;const s=side[+get(b,'abstract.game_vertex_id')],to=get(b,'level_changer.dest_level_name');
    if(to){const d=to===ONE?0:to===TWO?1:-1;if(d>=0){
        b=set(set(set(b,'level_changer.dest_level_vertex_id',cell(d,get(b,'level_changer.dest_level_vertex_id'))),'level_changer.dest_position',shift(d,get(b,'level_changer.dest_position'))),'level_changer.dest_level_name',ONE);redirected++;
        // One can simply walk between the two now. The engine reads neither the enabled flag of a
        // silent passage nor allows a gap in the list, so the passage shrinks and sinks below the ground.
        if(s>=0&&s!==d){b=set(b,'level_changer.enabled',0).replace(/^(shape\.\d+\.[abc] = ).*$/gm,(_,k)=>k+(k.includes('.a')?'0.1,0,0':k.includes('.b')?'0,0.1,0':'0,0,0.1'));sunk=true;closed++;}}}
    // Scripted zones carry the player across the border as well: they stay in the list, but without their script.
    if(s>=0&&new RegExp('_space_restrictor_to_'+(s?ONE:TWO).replace(/^l\d+u?_/,'')+'(_|$)').test(get(b,'name')||'')){
        const text=Buffer.from(get(b,'abstract.custom_data')||'','base64').toString('latin1');
        if(/sr_teleport/.test(text)){b=set(b,'abstract.custom_data',Buffer.from(text.replace(/\[logic\][^[]*/,''),'latin1').toString('base64').replace(/=+$/,''));silenced++;}}
    if(!(s>=0))return b;
    b=set(b,'abstract.level_vertex_id',cell(s,get(b,'abstract.level_vertex_id')));
    const n=+get(b,'anomaly_zone.artefact_spawn_count'),o=+get(b,'anomaly_zone.artefact_position_offset');
    for(let i=o;i<o+(n||0);i++){if(artDone.has(i))continue;artDone.add(i);arts[i]=set(set(arts[i],'position',shift(s,get(arts[i],'position'))),'level_vertex_id',cell(s,get(arts[i],'level_vertex_id')));}
    if(s){moved++;b=b.replace(/^((?:[\w.]+\.)?position = )(.*)$/gm,(l,p,v)=>/dest_position/.test(p)||/^0,0,0$/.test(v)?l:p+shift(s,v)).replace(/brkbl#(\d+)/g,(_,n)=>`brkbl#${+n+100}`);}
    if(sunk)b=b.replace(/^(position = [^,]+,)[^,]+/m,'$1-36');
    return b;});
write('alife_spawns.ltx',objects.join('\n\n')+'\n');write('artefact_spawns.ltx',arts.join('\n\n')+'\n');
if(!silenced)console.log('no scripted zones between the locations');
console.log('objects moved',moved,'passages closed',closed,'scripted zones closed',silenced,'redirected',redirected,'artefact places',artDone.size);

// --- patrol paths
let points=0;write('patrol_points.ltx',blocks(read('patrol_points.ltx')).map(b=>{const s=side[+get(b,'game_vertex_id')];if(!(s>=0))return b;points++;return set(set(b,'position',shift(s,get(b,'position'))),'level_vertex_id',cell(s,get(b,'level_vertex_id')));}).join('\n\n')+'\n');
for(const n of ['patrols.ltx','patrol_links.ltx'])fs.copyFileSync(`${IN}/${n}`,`${OUT}/${n}`);
console.log('patrol points',points);
