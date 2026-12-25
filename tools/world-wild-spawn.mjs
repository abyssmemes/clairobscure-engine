// Gives life to the clearings of world-wild.mjs: places of A-Life with their own vertices of the game graph,
// lairs, camps with a fire, anomalies and stashes. Run after world-spawn-all.mjs, before the spawn is packed.
//   node tools/world-wild-spawn.mjs <wild.json> <world.ai> <unpacked spawn of the world> <game data folder> <mark of locations: the old spawn>
import fs from 'node:fs';
const [WILD,AI,SPAWN,GAME,OLD]=process.argv.slice(2),places=JSON.parse(fs.readFileSync(WILD,'utf8')),HOME='l01_escape';
const read=n=>fs.readFileSync(`${SPAWN}/${n}`,'latin1').replaceAll('\r\n','\n'),blocks=t=>t.trim().split(/\n\n(?=\[)/),get=(b,k)=>b.match(new RegExp(`^${k.replaceAll('.','\\.')} = ?(.*)$`,'m'))?.[1],set=(b,k,v)=>b.replace(new RegExp(`^(${k.replaceAll('.','\\.')} =).*$`,'m'),(_,p)=>`${p} ${v}`);
const write=(n,list)=>{const f=fs.openSync(`${SPAWN}/${n}`,'w');for(let i=0;i<list.length;i+=20000)fs.writeSync(f,(list.slice(i,i+20000).join('\n\n')+(i+20000<list.length?'\n\n':'\n')).replaceAll('\n','\r\n'),null,'latin1');fs.closeSync(f);};
let seed=20261226;const rnd=()=>{seed=Math.imul(seed^seed>>>15,2246822519)+0x9e3779b9|0;let h=seed;h=Math.imul(h^h>>>13,3266489917);return ((h^h>>>16)>>>0)/4294967296;},any=l=>l[Math.floor(rnd()*l.length)];
if(/^name = wild_/m.test(read('alife_spawns.ltx')))throw Error('The clearings are already there: run world-spawn-all.mjs again');

// --- who lives where. The south is quiet, the north is not
const SOUTH=['k00_marsh','l01_escape','y04_pole','k01_darkscape','l02_garbage','l03_agroprom','l04_darkvalley'],MIDDLE=['k02_trucks_cemetery','l05_bar','l06_rostok','l07_military','l08_yantar','l09_deadcity'];
const zone=n=>SOUTH.includes(n)?0:MIDDLE.includes(n)?1:2;
const BEASTS=[['simulation_dog','simulation_flesh','simulation_boar','simulation_mix_boar_flesh','simulation_tushkano'],['simulation_mix_dogs','simulation_pseudodog','simulation_boar','simulation_cat','simulation_snork','simulation_zombie'],['simulation_pseudodog','simulation_psy_dog','simulation_snork','simulation_bloodsucker','simulation_lurker','simulation_chimera']];
const OWN={k00_marsh:['simulation_flesh','simulation_boar','simulation_tushkano','simulation_bloodsucker'],l10_red_forest:['simulation_lurker','simulation_cat','simulation_bloodsucker','simulation_pseudodog'],l08_yantar:['simulation_zombie','simulation_mix_zombie','simulation_snork'],l09_deadcity:['simulation_zombie','simulation_cat','simulation_pseudodog']};
const PEOPLE=[['stalker_sim_squad_novice','stalker_sim_squad_novice','bandit_sim_squad_novice'],['stalker_sim_squad_advanced','bandit_sim_squad_advanced','stalker_sim_squad_novice'],['stalker_sim_squad_veteran','stalker_sim_squad_advanced','bandit_sim_squad_veteran']];
const POWER=['weak','average','strong'],MATTER=['electric','gravitational','thermal','acidic'];

// --- navigation: a cell by its place
const ai=fs.readFileSync(AI),nodes=ai.readUInt32LE(4),base=nodes-0,f=o=>ai.readFloatLE(o),C=f(8),x0=Math.round(f(16)/C),lo=f(20),z0=Math.round(f(24)/C),hi=f(12),row=Math.round(f(36)/C)-z0+1,xz=i=>ai.readUInt32LE(56+i*28+22),high=i=>lo+ai.readUInt16LE(56+i*28+26)/65535*hi,link=(i,k)=>ai.readUInt32LE(56+i*28+k*4);
const count=JSON.parse(fs.readFileSync(WILD.replace(/wild\.json$/,'world.json'),'utf8')).cells??base; // the rooms below lie after these
const cell=(x,y,z)=>{const v=(Math.round(x/C)-x0)*row+Math.round(z/C)-z0;let a=0,b=count;while(a<b){const c=(a+b)>>1;if(xz(c)<v)a=c+1;else b=c;}let best=-1;for(;a<count&&xz(a)===v;a++)if(best<0||Math.abs(high(a)-y)<Math.abs(high(best)-y))best=a;return best;};
const where=i=>[(Math.floor(xz(i)/row)+x0)*C,high(i),(xz(i)%row+z0)*C],f3=v=>v.map(x=>String(+x.toFixed(6))).join(',');

// --- the graph: a vertex in every clearing, joined to the one that the road there belongs to
const verts=blocks(read('graphs_vertices.ltx')),edges=blocks(read('graphs_edges.ltx')),V=verts.length,E=edges.length,start=V*42,levels=blocks(read('graphs_levels.ltx')),home=levels.find(b=>get(b,'name')===HOME),origin=get(home,'offset').split(',').map(Number);
const table=fs.readFileSync(`${SPAWN}/graphs_cross_tables.gct`),parts=[];for(let o=0;o<table.length;){const n=table.readUInt32LE(o);parts.push([o,n]);o+=n;}const [T]=parts.find(([o])=>table.readUInt32LE(o+8)===nodes),game=i=>table.readUInt16LE(T+48+i*6),far=i=>table.readFloatLE(T+50+i*6);
const edge=(to,d)=>`[${edges.length}]\ngame_vertex_id = ${to}\ndistance = ${(+d).toFixed(3)}`,mark=[...fs.readFileSync(`${SPAWN}/vertices.bin`)],old=blocks(fs.readFileSync(`${OLD}/graphs_levels.ltx`,'latin1').replaceAll('\r\n','\n')),idOf=n=>+get(old.find(b=>get(b,'name')===n),'id');
const objects=blocks(read('alife_spawns.ltx')),pattern=(s,ok=()=>true)=>{const b=objects.find(b=>get(b,'section')===s&&ok(b));if(!b)throw Error(`No ${s} to learn from`);return b;};
const like={smart:pattern('smart_terrain'),fire:pattern('campfire'),box:pattern('inventory_box',b=>/treasure/.test(get(b,'name'))),thing:pattern('physic_object',b=>/box_wood_01/.test(get(b,'dynamic_visual.visual_name'))&&!get(b,'abstract.custom_data')),crate:pattern('physic_destroyable_object',b=>/box_wood_01/.test(get(b,'dynamic_visual.visual_name'))&&/small_box/.test(Buffer.from(get(b,'abstract.custom_data')||'','base64').toString()))};
const add=(b,name,v,i,change={})=>{const id=objects.length,p=where(i);b=b.replace(/^\[\d+\]/,`[${id}]`);for(const [k,x] of Object.entries({name,position:f3(p),spawn_id:id,'abstract.game_vertex_id':v,'abstract.distance':+far(i).toFixed(3),'abstract.level_vertex_id':i,'abstract.story_id':4294967295,'abstract.spawn_story_id':4294967295,...change}))if(get(b,k)!==undefined)b=set(b,k,x);objects.push(b);};

const props=[],masks=[],sim=[],text=[],tally={lair:0,camp:0,anomaly:0,zones:0};fs.rmSync(`${GAME}/configs/scripts/wild`,{recursive:true,force:true});fs.mkdirSync(`${GAME}/configs/scripts/wild`,{recursive:true});fs.mkdirSync(`${GAME}/configs/misc`,{recursive:true});
places.forEach((p,n)=>{
    const name=`wild_smart_terrain_${String(n+1).padStart(2,'0')}`,c=cell(p.x,p.y,p.z),v=V+n,s=zone(p.near);if(c<0)throw Error(`No cell for ${name}`);
    const kind=['camp','lair','anomaly','lair','camp','lair','camp','anomaly'][n%8];tally[kind]++;p.kind=kind;
    // the way: the vertex of the road learns of the clearing, its list of edges moves to the end
    const a=game(c),d=far(c),first=(+get(verts[a],'edge_offset')-start)/6,had=+get(verts[a],'edge_count'),at=edges.length;
    for(let k=0;k<had;k++)edges.push(edges[first+k].replace(/^\[\d+\]/,`[${edges.length}]`));edges.push(edge(v,d));verts[a]=set(set(verts[a],'edge_offset',start+at*6),'edge_count',had+1);
    const own=edges.length;edges.push(edge(a,d));const q=where(c);
    verts.push(`[${v}]\nlevel_point = ${f3(q)}\ngame_point = ${f3(q.map((x,k)=>x+origin[k]))}\nlevel_id = ${get(home,'id')}\nlevel_vertex_id = ${c}\nedge_offset = ${start+own*6}\nlevel_point_offset = ${get(verts[a],'level_point_offset')}\nedge_count = 1\nlevel_point_count = 0\nvertex_type = 0,0,0,0`);mark.push(idOf(p.near));
    // the cells of the clearing belong to it
    const seen=new Set([c]);let wave=[c],step=0;while(wave.length){const next=[];for(const i of wave){table.writeUInt16LE(v,T+48+i*6);table.writeFloatLE(step*C,T+50+i*6);for(let k=0;k<4;k++){const e=link(i,k);if(e>=nodes||seen.has(e)||game(e)!==a)continue;const w=where(e);if(Math.hypot(w[0]-q[0],w[2]-q[2])>58)continue;seen.add(e);next.push(e);}}wave=next;step++;}
    const free=[...seen].map(i=>[i,where(i)]),round=(r0,r1,room=0)=>{for(let t=0;t<400;t++){const [i,w]=any(free),r=Math.hypot(w[0]-q[0],w[2]-q[2]);if(r<r0||r>r1)continue;if(room&&![[1,0],[-1,0],[0,1],[0,-1]].every(([x,z])=>{const e=cell(w[0]+x*room,w[1],w[2]+z*room);return e>=0&&seen.has(e);}))continue;if(busy.some(b=>Math.hypot(b[0]-w[0],b[2]-w[2])<(b[3]+room)))continue;busy.push([...w,room+1]);return i;}return -1;},busy=[[...q,kind==='camp'?1.2:4]];let things=0;
    add(like.smart,name,v,c,{'abstract.custom_data':Buffer.from(`[smart_terrain]\ncfg = scripts\\wild\\${name}.ltx`).toString('base64').replace(/=+$/,'')});
    const box=round(9,45);if(box>=0)add(like.box,`wild_treasure_${n+1}`,v,box,{'dynamic_visual.visual_name':`dynamics\\equipment_cache\\equipment_${any(['trees_stump_01','trees_log_01','rucksack_02','rucksack_01','box_02'])}_case`});
    if(kind==='camp'){
        add(like.fire,`wild_campfire_${n+1}`,v,c);add(like.thing,`wild_hearth_${n+1}`,v,c,{'dynamic_visual.visual_name':'dynamics\\equipments\\campfiremod',mass:200});
        for(const [r0,r1,what,mass] of [[1.6,2.4,'box\\box_wood_02',20],[1.6,2.4,'box\\box_wood_02',20],[3,6,'balon\\bidon',15],[3,6,'kitchen_room\\teapot_1',2]]){const i=round(r0,r1);if(i>=0)add(like.thing,`wild_thing_${n+1}_${++things}`,v,i,{'dynamic_visual.visual_name':`dynamics\\${what}`,mass,direction:`0,${(rnd()*6.28).toFixed(2)},0`});}
        for(let k=0;k<2;k++){const i=round(4,8);if(i>=0)add(like.crate,`wild_crate_${n+1}_${k+1}`,v,i,{direction:`0,${(rnd()*6.28).toFixed(2)},0`});}}
    if(kind==='anomaly'){const m=any(MATTER),how=5+Math.floor(rnd()*4);for(let k=0;k<how;k++){const w=k%4===3?any(MATTER):m,sec=`zone_mine_${w}_${POWER[s]}`,i=round(4,40,2.5);if(i<0)continue;add(pattern(sec),`wild_${sec}_${n+1}_${k+1}`,v,i);tally.zones++;}}
    const squads=kind==='camp'?PEOPLE[s]:OWN[p.near]??BEASTS[s];
    fs.writeFileSync(`${GAME}/configs/scripts/wild/${name}.ltx`,`[smart_terrain]\r\nsquad_id = ${900+n}\r\nmax_population = ${kind==='anomaly'?0:1}\r\n${kind==='anomaly'?'':`respawn_params = respawn@wild\r\nrespawn_idle = ${kind==='camp'?129600:86400}\r\narrive_dist = 40\r\n\r\n[respawn@wild]\r\nwild\r\n\r\n[wild]\r\nspawn_squads = ${squads.join(', ')}\r\nspawn_num = 1\r\n`}`,'latin1');
    props.push(`[${name}]:${kind==='lair'?(s?'default_lair':'weak_lair'):kind==='camp'?'default_resource':'default_territory'}\r\nsim_avail = true\r\n${kind==='camp'?'bandit = 1\r\n'+(s?'dolg = 1\r\nfreedom = 1\r\n':''):''}`);
    masks.push(`[${name}]\r\n255,255,255,255\r\n`);sim.push(`[${name}]\r\n`);text.push(`\t<string id="${name}_name"><text>${{lair:'lair',camp:'camp in the forest',anomaly:'anomalies in the forest'}[kind]}</text></string>`);
});
const nv=verts.length-V,ne=edges.length-E,shift=(b,k,d)=>set(b,k,+get(b,k)+d);
write('graphs_vertices.ltx',verts.map(b=>shift(shift(b,'edge_offset',nv*42),'level_point_offset',nv*42+ne*6)));write('graphs_edges.ltx',edges);
fs.writeFileSync(`${SPAWN}/graphs_header.ltx`,shift(shift(read('graphs_header.ltx'),'vertex_count',nv),'edges_count',ne).replaceAll('\n','\r\n'),'latin1');
for(const [o] of parts)table.writeUInt32LE(table.readUInt32LE(o+12)+(o===T?nv:0),o+12);
fs.writeFileSync(`${SPAWN}/graphs_cross_tables.gct`,table);fs.writeFileSync(`${SPAWN}/vertices.bin`,Uint8Array.from(mark));
write('alife_spawns.ltx',objects);fs.writeFileSync(`${SPAWN}/header.ltx`,set(read('header.ltx'),'objects',objects.length).replaceAll('\n','\r\n'),'latin1');
for(const [n,l] of [['simulation_objects_props',props],['smart_terrain_masks',masks],['simulation',sim]])fs.writeFileSync(`${GAME}/configs/misc/mod_${n}_wild.ltx`,l.join('\r\n'),'latin1');
fs.writeFileSync(WILD,JSON.stringify(places,null,1));
console.log('clearings',nv,JSON.stringify(tally),'objects',objects.length,'vertices',verts.length,'edges',edges.length);
