// The places of the author (configs/clair/places.ltx) get their own vertices of the game graph, joined to the road, so
// that squads walk to them also when the player is far. Who and what stands there is made by the game itself
// (sdk/world/scripts/clair_places.script). Run after world-spawn-all.mjs, before the spawn is packed.
//   node tools/world-place-graph.mjs <places.ltx> <world.json> <world.ai> <unpacked spawn of the world>
import fs from 'node:fs';
const [PLACES,WORLD,AI,SPAWN]=process.argv.slice(2),HOME='l01_escape';
const places=[...fs.readFileSync(PLACES,'latin1').replaceAll('\r\n','\n').matchAll(/^\[place_(\d+)\]([^[]*)/gm)].map(m=>{const v=k=>m[2].match(new RegExp(`^${k}\\s*=\\s*(.*)$`,'m'))?.[1]?.trim(),[x,y,z]=(v('position')??'').split(',').map(Number);return {id:+m[1],level:v('level'),radius:+(v('radius')??45),x,y:Number.isFinite(y)?y:1e4,z};}).filter(p=>p.level===HOME&&Number.isFinite(p.z));
const read=n=>fs.readFileSync(`${SPAWN}/${n}`,'latin1').replaceAll('\r\n','\n'),blocks=t=>t.trim().split(/\n\n(?=\[)/),get=(b,k)=>b.match(new RegExp(`^${k.replaceAll('.','\\.')} = ?(.*)$`,'m'))?.[1],set=(b,k,v)=>b.replace(new RegExp(`^(${k.replaceAll('.','\\.')} =).*$`,'m'),(_,p)=>`${p} ${v}`);
const write=(n,list)=>{const f=fs.openSync(`${SPAWN}/${n}`,'w');for(let i=0;i<list.length;i+=20000)fs.writeSync(f,(list.slice(i,i+20000).join('\n\n')+(i+20000<list.length?'\n\n':'\n')).replaceAll('\n','\r\n'),null,'latin1');fs.closeSync(f);};
const near=(l,q)=>l.map(p=>[Math.hypot(p.p[0]-q[0],p.p[2]-q[2]),p.mark]).sort((a,b)=>a[0]-b[0])[0][1];

// --- navigation: a cell by its place
const ai=fs.readFileSync(AI),nodes=ai.readUInt32LE(4),base=nodes-0,f=o=>ai.readFloatLE(o),C=f(8),x0=Math.round(f(16)/C),lo=f(20),z0=Math.round(f(24)/C),hi=f(12),row=Math.round(f(36)/C)-z0+1,xz=i=>ai.readUInt32LE(56+i*28+22),high=i=>lo+ai.readUInt16LE(56+i*28+26)/65535*hi,link=(i,k)=>ai.readUInt32LE(56+i*28+k*4);
const count=JSON.parse(fs.readFileSync(WORLD,'utf8')).cells??base; // the rooms below lie after these
const cell=(x,y,z)=>{const v=(Math.round(x/C)-x0)*row+Math.round(z/C)-z0;let a=0,b=count;while(a<b){const c=(a+b)>>1;if(xz(c)<v)a=c+1;else b=c;}let best=-1;for(;a<count&&xz(a)===v;a++)if(best<0||Math.abs(high(a)-y)<Math.abs(high(best)-y))best=a;return best;};
const where=i=>[(Math.floor(xz(i)/row)+x0)*C,high(i),(xz(i)%row+z0)*C],f3=v=>v.map(x=>String(+x.toFixed(6))).join(',');

// --- the graph: a vertex in every clearing, joined to the one that the road there belongs to
const mark0=[...fs.readFileSync(`${SPAWN}/vertices.bin`)],verts=blocks(read('graphs_vertices.ltx')),edges=blocks(read('graphs_edges.ltx')),V=verts.length,E=edges.length,start=V*42,levels=blocks(read('graphs_levels.ltx')),home=levels.find(b=>get(b,'name')===HOME),origin=get(home,'offset').split(',').map(Number);
const table=fs.readFileSync(`${SPAWN}/graphs_cross_tables.gct`),parts=[];for(let o=0;o<table.length;){const n=table.readUInt32LE(o);parts.push([o,n]);o+=n;}const [T]=parts.find(([o])=>table.readUInt32LE(o+8)===nodes),game=i=>table.readUInt16LE(T+48+i*6),far=i=>table.readFloatLE(T+50+i*6);
const base2=verts.map((b,i)=>({p:get(b,'level_point').split(',').map(Number),mark:mark0[i],home:get(b,'level_id')===get(home,'id')})).filter(b=>b.home);
const edge=(to,d)=>`[${edges.length}]\ngame_vertex_id = ${to}\ndistance = ${(+d).toFixed(3)}`,mark=mark0;
let missed=0;
for(const p of places){
    const c=cell(p.x,p.y,p.z),v=verts.length;if(c<0){missed++;console.log(`! place_${p.id} has no ground to walk on`);continue;}
    // the way: the vertex of the road learns of the clearing, its list of edges moves to the end
    const a=game(c),d=far(c),first=(+get(verts[a],'edge_offset')-start)/6,had=+get(verts[a],'edge_count'),at=edges.length;
    for(let k=0;k<had;k++)edges.push(edges[first+k].replace(/^\[\d+\]/,`[${edges.length}]`));edges.push(edge(v,d));verts[a]=set(set(verts[a],'edge_offset',start+at*6),'edge_count',had+1);
    const own=edges.length;edges.push(edge(a,d));const q=where(c);
    verts.push(`[${v}]\nlevel_point = ${f3(q)}\ngame_point = ${f3(q.map((x,k)=>x+origin[k]))}\nlevel_id = ${get(home,'id')}\nlevel_vertex_id = ${c}\nedge_offset = ${start+own*6}\nlevel_point_offset = ${get(verts[a],'level_point_offset')}\nedge_count = 1\nlevel_point_count = 0\nvertex_type = 0,0,0,0`);mark.push(near(base2,q));
    // the cells of the clearing belong to it
    const seen=new Set([c]);let wave=[c],step=0;while(wave.length){const next=[];for(const i of wave){table.writeUInt16LE(v,T+48+i*6);table.writeFloatLE(step*C,T+50+i*6);for(let k=0;k<4;k++){const e=link(i,k);if(e>=nodes||seen.has(e)||game(e)!==a)continue;const w=where(e);if(Math.hypot(w[0]-q[0],w[2]-q[2])>p.radius+13)continue;seen.add(e);next.push(e);}}wave=next;step++;}
}
const nv=verts.length-V,ne=edges.length-E,shift=(b,k,d)=>set(b,k,+get(b,k)+d);
write('graphs_vertices.ltx',verts.map(b=>shift(shift(b,'edge_offset',nv*42),'level_point_offset',nv*42+ne*6)));write('graphs_edges.ltx',edges);
fs.writeFileSync(`${SPAWN}/graphs_header.ltx`,shift(shift(read('graphs_header.ltx'),'vertex_count',nv),'edges_count',ne).replaceAll('\n','\r\n'),'latin1');
for(const [o] of parts)table.writeUInt32LE(table.readUInt32LE(o+12)+(o===T?nv:0),o+12);
fs.writeFileSync(`${SPAWN}/graphs_cross_tables.gct`,table);fs.writeFileSync(`${SPAWN}/vertices.bin`,Uint8Array.from(mark));
console.log('places',nv,'without ground',missed,'vertices',verts.length,'edges',edges.length);
