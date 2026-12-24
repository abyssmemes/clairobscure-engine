// Which objects of the world hang above the ground or lie under it? Looks at the collision of every location.
//   node tools/world-check-objects.mjs <unpacked locations> <world folder: *.cut, world.ltx> <levels folder> <alife_spawns.ltx> <unpacked original spawn> [report.json]
// The report is read by world-spawn-all.mjs: what lost its floor when the locations were joined gets a new one.
import fs from 'node:fs';
const [SRC,HOME,LEVELS,SPAWN,OLD,OUT]=process.argv.slice(2),text=fs.readFileSync(`${HOME}/world.ltx`,'latin1').replaceAll('\r\n','\n');
const list=text.split('\n[').map(s=>{const n=s.replace(/^\[/,'').split(']')[0].trim(),g=k=>s.match(new RegExp(`^${k} = (.*)$`,'m'))?.[1].split(',').map(Number);return {n,o:g('offset'),lo:g('bounds_min'),hi:g('bounds_max')};}).filter(l=>l.o&&l.lo);
const get=(b,k)=>b.match(new RegExp(`^${k} = (.*)$`,'m'))?.[1];
// Places below the ground stay separate levels.
const verts=fs.readFileSync(SPAWN.replace(/[^\\/]*$/,'graphs_vertices.ltx'),'latin1').replaceAll('\r\n','\n').trim().split(/\n\n(?=\[)/).map(b=>get(b,'level_id')),home=fs.readFileSync(SPAWN.replace(/[^\\/]*$/,'graphs_levels.ltx'),'latin1').replaceAll('\r\n','\n').split(/\n\n(?=\[)/).find(b=>get(b,'name')==='l01_escape'),HOMEID=get(home,'id');
const blocksOf=n=>fs.readFileSync(`${OLD}/${n}`,'latin1').replaceAll('\r\n','\n').trim().split(/\n\n(?=\[)/),nameOf=new Map(blocksOf('graphs_levels.ltx').map(b=>[get(b,'id'),get(b,'name')])),origin=blocksOf('graphs_vertices.ltx').map(b=>nameOf.get(get(b,'level_id')));
const things=fs.readFileSync(SPAWN,'latin1').replaceAll('\r\n','\n').trim().split(/\n\n(?=\[)/).map(b=>{const p=get(b,'position')?.split(',').map(Number);return p&&{game:+get(b,'abstract\\.game_vertex_id'),name:get(b,'name'),section:get(b,'section')??get(b,'section_name')??'',p,zone:/^anomaly_zone\.|^custom_zone\./m.test(b),restrict:/restrictor/.test(get(b,'section')??'')};}).filter(t=>t&&t.p[1]>-250&&verts[t.game]===HOMEID);
const cells=new Map();things.forEach((t,i)=>{t.hits=[];const k=`${Math.floor(t.p[0]/8)},${Math.floor(t.p[2]/8)}`;if(!cells.has(k))cells.set(k,[]);cells.get(k).push(i);});
for(const l of list){
    const f=[`${LEVELS}/${l.n}/level.cform`,`${SRC}/${l.n}/gamedata/levels/${l.n}/level.cform`].find(p=>fs.existsSync(p));if(!f){console.log('no collision',l.n);continue;}
    const b=fs.readFileSync(f),nv=b.readUInt32LE(4),nt=b.readUInt32LE(8),V=new Float32Array(b.buffer.slice(b.byteOffset+36,b.byteOffset+36+nv*12)),T=new Uint32Array(b.buffer.slice(b.byteOffset+36+nv*12,b.byteOffset+36+nv*12+nt*16));
    let cut=null;const c=`${HOME}/${l.n}.cut`;if(fs.existsSync(c)){const d=fs.readFileSync(c),k=d.readUInt32LE(0);cut=d.subarray(8+((k+7)>>3));}
    for(let t=0;t<nt;t++){const a=T[t*4]*3,q=T[t*4+1]*3,r=T[t*4+2]*3,X=l.o[0],Z=l.o[2],x0=Math.min(V[a],V[q],V[r])+X,x1=Math.max(V[a],V[q],V[r])+X,z0=Math.min(V[a+2],V[q+2],V[r+2])+Z,z1=Math.max(V[a+2],V[q+2],V[r+2])+Z;
        for(let cx=Math.floor(x0/8);cx<=Math.floor(x1/8);cx++)for(let cz=Math.floor(z0/8);cz<=Math.floor(z1/8);cz++){const g=cells.get(`${cx},${cz}`);if(g)for(const i of g){const h=things[i],x=h.p[0]-X,z=h.p[2]-Z,d=(V[q+2]-V[r+2])*(V[a]-V[r])+(V[r]-V[q])*(V[a+2]-V[r+2]);if(!d)continue;const u=((V[q+2]-V[r+2])*(x-V[r])+(V[r]-V[q])*(z-V[r+2]))/d,v=((V[r+2]-V[a+2])*(x-V[r])+(V[a]-V[r])*(z-V[r+2]))/d;if(u<-1e-4||v<-1e-4||u+v>1.0001)continue;
            h.hits.push([u*V[a+1]+v*V[q+1]+(1-u-v)*V[r+1]+l.o[1],l.n,cut&&(cut[t>>3]>>(t&7)&1)?1:0]);}}}
}
const bad=[];for(const t of things){
    const under=(gone)=>{let y=-1e9;for(const h of t.hits)if((gone?h[1]===origin[t.game]:!h[2])&&h[0]<=t.p[1]+.6&&h[0]>y)y=h[0];return t.p[1]-y;};
    t.above=under(false);t.before=under(true);
    if(t.above>1.5)bad.push(t);
}
const kind=t=>t.zone?'zone':/restrictor/.test(t.section)?'restrictor':t.section.split('_')[0];
const table={};for(const t of things){const k=kind(t);(table[k]??=[0,0,0])[0]++;if(t.above>1.5)table[k][1]++;if(t.above>1.5&&t.before<=1.5)table[k][2]++;}
console.log('kind: all, more than 1.5 m above ground, of them ground was cut away');console.table(Object.fromEntries(Object.entries(table).filter(e=>e[1][1]).sort((a,b)=>b[1][1]-a[1][1]).slice(0,40)));
// What was given a new floor stands well now: it stays in the report, or the next spawn would lift it again.
const listed=new Set(bad.map(t=>t.name)),settled=(OUT&&fs.existsSync(OUT)?JSON.parse(fs.readFileSync(OUT)):[]).filter(t=>t.before<1.5&&!listed.has(t.name));
if(OUT)fs.writeFileSync(OUT,JSON.stringify([...settled,...bad.map(({hits,...t})=>({...t,kind:kind(t),near:hits.sort((a,b)=>Math.abs(a[0]-t.p[1])-Math.abs(b[0]-t.p[1])).slice(0,3)}))]));
