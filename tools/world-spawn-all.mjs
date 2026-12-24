// Moves the objects, roads and paths of every location of the world into the one level.
//   node tools/world-spawn-all.mjs <unpacked all.spawn> <world.json> <world.ai> <tables folder> <output folder> [report of world-check-objects.mjs]
import fs from 'node:fs';
const [IN,WORLD,AI,TABLES,OUT,REPORT]=process.argv.slice(2),J=JSON.parse(fs.readFileSync(WORLD,'utf8')),ROOMS=J.below??{},W={...J.locations,...ROOMS},names=Object.keys(W),HOME='l01_escape',NONE=4294967295;
const read=n=>fs.readFileSync(`${IN}/${n}`,'latin1').replaceAll('\r\n','\n');
fs.rmSync(OUT,{recursive:true,force:true});fs.mkdirSync(OUT,{recursive:true});
const write=(n,list)=>{const f=fs.openSync(`${OUT}/${n}`,'w');for(let i=0;i<list.length;i+=20000)fs.writeSync(f,(list.slice(i,i+20000).join('\n\n')+(i+20000<list.length?'\n\n':'\n')).replaceAll('\n','\r\n'),null,'latin1');fs.closeSync(f);};
const maps=names.map(n=>{const b=fs.readFileSync(`${TABLES}/${n}.bin`);return new Uint32Array(b.buffer,b.byteOffset,b.length/4);}),offs=names.map(n=>W[n].offset);
const cell=(s,v)=>+v===NONE||+v>=maps[s].length?v:maps[s][v];
const f3=v=>v.map(x=>String(+x.toFixed(6))).join(','),shift=(s,v)=>f3(v.split(',').map((x,i)=>+x+offs[s][i]));
const ai=fs.readFileSync(AI),nodes=ai.readUInt32LE(4),guidBytes=ai.subarray(40,56);
const blocks=t=>t.trim().split(/\n\n(?=\[)/),get=(b,k)=>b.match(new RegExp(`^${k.replaceAll('.','\\.')} = (.*)$`,'m'))?.[1],set=(b,k,v)=>b.replace(new RegExp(`^(${k.replaceAll('.','\\.')} = ).*$`,'m'),(_,p)=>p+v);

// --- game graph: the numbers of game vertices stay, scripts know them
const levels=blocks(read('graphs_levels.ltx')),level=n=>levels.find(b=>get(b,'name')===n),ids=new Map(names.map((n,i)=>[+get(level(n),'id'),i])),home=+get(level(HOME),'id'),origin=get(level(HOME),'offset').split(',').map(Number);
const guid=[...guidBytes].reverse().map(x=>x.toString(16).padStart(2,'0')).join('').replace(/^(.{8})(.{4})(.{4})(.{4})/,'$1-$2-$3-$4-');
const verts=blocks(read('graphs_vertices.ltx')),side=[],pos=[];
const newVerts=verts.map((b,i)=>{const s=ids.get(+get(b,'level_id'))??-1;side[i]=s;if(s<0)return b;const p=shift(s,get(b,'level_point')),q=p.split(',').map(Number);pos[i]=q;
    b=set(set(set(b,'level_point',p),'game_point',f3(q.map((v,k)=>v+origin[k]))),'level_id',home);return set(b,'level_vertex_id',cell(s,get(b,'level_vertex_id')));});
const edges=blocks(read('graphs_edges.ltx')),pts=read('graphs_points.ltx').trim().split('\n\n'),edgeStart=Math.min(...verts.map(b=>+get(b,'edge_offset'))),pointStart=verts.reduce((m,b)=>Math.min(m,+get(b,'level_point_offset')),1e12);let crossed=0;const linked=new Set();
verts.forEach((b,i)=>{const s=side[i];if(s<0)return;const eo=+get(b,'edge_offset'),ec=+get(b,'edge_count');
    for(let k=0;k<ec;k++){const n=(eo-edgeStart)/6+k,e=edges[n],t=+get(e,'game_vertex_id');if(side[t]>=0&&side[t]!==s){edges[n]=set(e,'distance',Math.hypot(...pos[i].map((v,c)=>v-pos[t][c])).toFixed(3));crossed++;linked.add([names[s],names[side[t]]].sort().join('-'));}}
    const po=+get(b,'level_point_offset'),pc=+get(b,'level_point_count');for(let k=0;k<pc;k++){const n=(po-pointStart)/20+k;pts[n]=set(set(pts[n],'position',shift(s,get(pts[n],'position'))),'level_vertex_id',cell(s,get(pts[n],'level_vertex_id')));}});
console.log('roads between locations',crossed,'pairs',linked.size);
for(const n of ['graphs_header.ltx','header.ltx'])fs.copyFileSync(`${IN}/${n}`,`${OUT}/${n}`);
write('graphs_vertices.ltx',newVerts);write('graphs_edges.ltx',edges);write('graphs_points.ltx',pts);
// The joined locations stay in the list, empty: scripts still ask for their names.
write('graphs_levels.ltx',levels.map(b=>get(b,'name')===HOME?set(b,'guid',guid):b));

// Which old location every game vertex belongs to: scripts of the pack ask for it.
fs.writeFileSync(`${OUT}/vertices.bin`,Uint8Array.from(verts.map(b=>+get(b,'level_id'))));

// --- cross table: the game vertex of every navigation cell
{
    const b=fs.readFileSync(`${IN}/graphs_cross_tables.gct`),parts=[];for(let o=0;o<b.length;){const n=b.readUInt32LE(o);parts.push(b.subarray(o,o+n));o+=n;}
    const at=names.map(n=>levels.indexOf(level(n))),h=levels.indexOf(level(HOME)),t=Buffer.alloc(48+nodes*6);let games=0,done=0;
    parts[h].copy(t,0,0,48);
    at.forEach((k,s)=>{games+=parts[k].readUInt32LE(12);if(parts[k].readUInt32LE(8)!==maps[s].length)throw Error(`Table of ${names[s]}`);for(let i=0;i<maps[s].length;i++){parts[k].copy(t,48+maps[s][i]*6,48+i*6,54+i*6);done++;}});
    // The land takes the nearest place of the graph along the ways that lead to it.
    if(fs.existsSync(`${TABLES}/land.bin`)){const b=fs.readFileSync(`${TABLES}/land.bin`),L=new Uint32Array(b.buffer,b.byteOffset,b.length/4),fresh=new Uint8Array(nodes),link=(v,k)=>ai.readUInt32LE(56+v*28+k*4);for(const v of L)fresh[v]=1;let now=[];const from=(v,e,d)=>{t.writeUInt16LE(t.readUInt16LE(48+e*6),48+v*6);t.writeFloatLE(t.readFloatLE(48+e*6+2)+d,48+v*6+2);fresh[v]=2;now.push(v);};
        for(const v of L)for(let k=0;k<4;k++){const e=link(v,k);if(e<nodes&&!fresh[e]&&fresh[v]===1)from(v,e,.7);}let reached=0;while(now.length){const wave=now;now=[];reached+=wave.length;for(const v of wave)for(let k=0;k<4;k++){const e=link(v,k);if(e<nodes&&fresh[e]===1)from(e,v,.7);}}
        let alone=0;const any=t.readUInt16LE(48+maps[0][0]*6);for(const v of L)if(fresh[v]===1){t.writeUInt16LE(any,48+v*6);alone++;}done+=L.length;console.log('road cells with a place on the graph',reached,'cut off',alone);}
    if(done!==nodes)throw Error('Some cells have no game vertex');
    t.writeUInt32LE(t.length,0);t.writeUInt32LE(nodes,8);t.writeUInt32LE(games,12);guidBytes.copy(t,16);
    at.forEach(k=>{if(k===h)return;const e=Buffer.from(parts[k].subarray(0,48));e.writeUInt32LE(48,0);e.writeUInt32LE(0,8);e.writeUInt32LE(0,12);parts[k]=e;});
    parts[h]=t;fs.writeFileSync(`${OUT}/graphs_cross_tables.gct`,Buffer.concat(parts));console.log('navigation cells',nodes);
}

// --- objects
// Zones at the doors of laboratories keep their script: it carries the player into the passage behind.
const BELOW=/_to_(x16|jupiter_ug|jup_ug|labx8|labx18|bunker|agr_ug_\d|sarcofag|warlab|secret_lab)/;
const arts=blocks(read('artefact_spawns.ltx')),artDone=new Set();const lost=new Map((REPORT&&fs.existsSync(REPORT)?JSON.parse(fs.readFileSync(REPORT)):[]).filter(t=>t.before<1.5&&!/restrict/.test(t.kind)).map(t=>[t.name,t]));let settled=0;
let moved=0,closed=0,silenced=0,redirected=0;
const objects=blocks(read('alife_spawns.ltx')).map(b=>{
    let sunk=false;const s=side[+get(b,'abstract.game_vertex_id')]??-1,to=get(b,'level_changer.dest_level_name'),d=names.indexOf(to);
    if(d>=0){
        b=set(set(set(b,'level_changer.dest_level_vertex_id',cell(d,get(b,'level_changer.dest_level_vertex_id'))),'level_changer.dest_position',shift(d,get(b,'level_changer.dest_position'))),'level_changer.dest_level_name',HOME);redirected++;
        // One simply walks between the two. The engine reads neither the enabled flag of a silent
        // passage nor allows a gap in the list, so the passage shrinks and sinks below the ground.
        if(s>=0&&!ROOMS[to]&&!ROOMS[names[s]]){b=set(b,'level_changer.enabled',0).replace(/^(shape\.\d+\.[abc] = ).*$/gm,(_,k)=>k+(k.includes('.a')?'0.1,0,0':k.includes('.b')?'0,0.1,0':'0,0,0.1'));sunk=true;closed++;}
    }
    if(s<0)return b;
    const name=get(b,'name')||'';
    if(/_space_restrict?or_to_/.test(name)&&!BELOW.test(name)){
        const text=Buffer.from(get(b,'abstract.custom_data')||'','base64').toString('latin1');
        if(/sr_teleport/.test(text)){b=set(b,'abstract.custom_data',Buffer.from(text.replace(/\[logic\][^[]*/,''),'latin1').toString('base64').replace(/=+$/,''));silenced++;}}
    b=set(b,'abstract.level_vertex_id',cell(s,get(b,'abstract.level_vertex_id')));
    const n=+get(b,'anomaly_zone.artefact_spawn_count'),o=+get(b,'anomaly_zone.artefact_position_offset');
    for(let i=o;i<o+(n||0);i++){if(i>=arts.length||artDone.has(i))continue;artDone.add(i);arts[i]=set(set(arts[i],'position',shift(s,get(arts[i],'position'))),'level_vertex_id',cell(s,get(arts[i],'level_vertex_id')));}
    moved++;
    b=b.replace(/^((?:[\w.]+\.)?position = )(.*)$/gm,(l,p,v)=>/dest_position/.test(p)||(p!=='position = '&&/^0,0,0$/.test(v))?l:p+shift(s,v)).replaceAll('meshes\\brkbl#',`${names[s]}\\meshes\\brkbl#`);
    if(sunk)b=b.replace(/^(position = [^,]+,)[^,]+/m,'$1-300');
    // The floor was cut away: down to the new ground, or out of sight with the ladder or the glass of a cut house.
    const gone=lost.get(name);if(gone){const down=gone.above<8&&!/climable|breakable/.test(gone.kind)?gone.above-Math.max(gone.before,0):300;b=b.replace(/^(position = [^,]+,)([^,]+)/m,(_,p,y)=>p+(+y-down).toFixed(6));settled++;}
    return b;});
write('alife_spawns.ltx',objects);write('artefact_spawns.ltx',arts);
console.log('objects moved',moved,'given a new floor',settled,'passages closed',closed,'scripted zones closed',silenced,'redirected',redirected,'artefact places',artDone.size);

// --- patrol paths
// A point off the navigation has garbage for its game vertex. Its place is told by the paths with the most
// similar name, among the locations where the point fits.
const routes=blocks(read('patrol_points.ltx')),pathOf=b=>b.match(/^\[(.*)\.\d+\]/)[1],lostPoint=b=>+get(b,'level_vertex_id')===NONE,stems=new Map(),stem=(n,f)=>{for(let k=n;k;k=k.slice(0,Math.max(0,k.lastIndexOf('_'))))if(f(k))return;};
for(const b of routes){const s=side[+get(b,'game_vertex_id')]??-1;if(!lostPoint(b)&&s>=0)stem(pathOf(b),k=>{const c=stems.get(k)??new Map();c.set(s,(c.get(s)??0)+1);stems.set(k,c);});}
// Best of all is a thing the path is named after: its door, its camp.
const things=new Map();for(const b of blocks(read('alife_spawns.ltx'))){const s=side[+get(b,'abstract.game_vertex_id')]??-1,n=get(b,'name');if(s>=0&&n)things.set(n,things.has(n)&&things.get(n)!==s?-1:s);}
const homes=new Map();let guessed=0,unknown=[];
for(const b of routes){const n=pathOf(b);if(!lostPoint(b)||homes.has(n))continue;const p=get(b,'position').split(',').map(Number),fits=s=>{const w=W[names[s]].walk;return p[0]>w[0]-150&&p[0]<w[2]+150&&p[2]>w[1]-150&&p[2]<w[3]+150;};let s=-1;
    stem(n,k=>{const o=things.get(k)??-1;if(o>=0&&k.includes('_'))s=o;return s>=0;});
    // Helicopters fly far outside, for them the name alone decides.
    for(const test of [fits,()=>true])if(s<0)stem(n,k=>{const c=[...stems.get(k)??[]].filter(e=>test(e[0])).sort((a,b)=>b[1]-a[1])[0];if(c)s=c[0];return c;});
    if(s<0)s=names.findIndex(m=>n.startsWith(m));homes.set(n,s);if(s<0)unknown.push(n);else guessed++;}
console.log('paths off the navigation given a location',guessed,'unknown',unknown.length,unknown.join(' '));
const nearest=(s,p)=>{let v=0,d=1e18;pos.forEach((q,i)=>{if(side[i]!==s)return;const e=(q[0]-p[0])**2+(q[1]-p[1])**2+(q[2]-p[2])**2;if(e<d){d=e;v=i;}});return v;};
let points=0;write('patrol_points.ltx',routes.map(b=>{if(lostPoint(b)){const s=homes.get(pathOf(b));if(s<0)return b;points++;const p=shift(s,get(b,'position'));return set(set(b,'position',p),'game_vertex_id',nearest(s,p.split(',').map(Number)));}
    const s=side[+get(b,'game_vertex_id')]??-1;if(s<0)return b;points++;return set(set(b,'position',shift(s,get(b,'position'))),'level_vertex_id',cell(s,get(b,'level_vertex_id')));}));
for(const n of ['patrols.ltx','patrol_links.ltx'])fs.copyFileSync(`${IN}/${n}`,`${OUT}/${n}`);
console.log('patrol points',points);
