// Makes the level of an empty game: flat ground, the way over it, the graph and the place of the player.
//   node tools/empty-level.mjs <project folder> <gamemtl.xr and shaders_xrlc.xr folder> <textures folder> [name]
// The project folder gets rawdata (the scene for the editor) and gamedata (the level that the game loads).
import fs from 'node:fs';import {execFileSync} from 'node:child_process';
import {writeObject,List,chunk} from './world-lib.mjs';

const [OUT,LIB,PICS,NAME='main']=process.argv.slice(2),HALF=64,STEP=8,TILE=4,CELL=.7,GROUND='grnd\\grnd_dirt_dust_01',FORGE='.build/xrf-tools/target/release/xrf-cli.exe';
const raw=`${OUT}/rawdata`,game=`${OUT}/gamedata`,scene=`${raw}/levels/${NAME}`,built=`${game}/levels/${NAME}`;
for(const d of [`${raw}/objects/levels/${NAME}`,scene,`${game}/levels`,`${game}/spawns`])fs.mkdirSync(d,{recursive:true});
const u32=(...v)=>{const b=Buffer.alloc(v.length*4);v.forEach((x,i)=>b.writeUInt32LE(x>>>0,i*4));return b;},f32=(...v)=>{const b=Buffer.alloc(v.length*4);v.forEach((x,i)=>b.writeFloatLE(x,i*4));return b;},u16=v=>{const b=Buffer.alloc(2);b.writeUInt16LE(v);return b;},z=s=>Buffer.from(`${s}\0`,'latin1');

// --- the ground
const n=HALF*2/STEP,p=[],uv=[],P=[],sg=[],nr=[],S=[];
for(let i=0;i<=n;i++)for(let j=0;j<=n;j++){const x=-HALF+i*STEP,y=-HALF+j*STEP;p.push(x,0,y);uv.push(x/TILE,-y/TILE);}
for(let i=0;i<n;i++)for(let j=0;j<n;j++){const a=i*(n+1)+j,b=a+1,c=a+n+1,d=c+1;for(const t of [[a,b,d],[a,d,c]]){P.push(...t);sg.push(1);S.push(0);nr.push(0,1,0,0,1,0,0,1,0);}}
const list=(T,a)=>new List(T.from(a));
writeObject(`${raw}/objects/levels/${NAME}/ground.object`,{
    surfaces:[{name:'ground',shader:'default',compiler:'default',material:'materials\\dirt',texture:GROUND,vmap:'Texture',flags:0,fvf:274,tc:1}],
    rest:[{id:0x900,data:u16(16)},{id:0x903,data:u32(0)},{id:0x907},{id:0x910}],
    meshes:[{p:list(Float32Array,p),P:list(Uint32Array,P),T:list(Uint32Array,P),uv:list(Float32Array,uv),S:list(Uint32Array,S),sg:list(Uint32Array,sg),nr:list(Float32Array,nr),surf:['ground'],
        rest:{0x1000:u16(17),0x1001:z('mesh'),0x1002:Buffer.from([1]),0x1010:u32(0,0)}}]});

// --- the scene
const ID=[4872391640027351,9120037465518264],G=`[guid]\n        guid_g0                          = ${ID[0]}\n        guid_g1                          = ${ID[1]}\n\n`;
const ini=(o)=>Object.entries(o).map(([s,k])=>`[${s}]\n`+Object.entries(k).map(([a,b])=>`        ${a.padEnd(32)} = ${b}\n`).join('')).join('\n');
const part=(file,extra,objects,more={})=>fs.writeFileSync(`${scene}/${file}.part`,(G+ini({main:{flags:0,...extra,objects_count:objects.length,version:0},modif:{name:'',time:0},...more,...Object.fromEntries(objects.map((o,i)=>[`object_${i}`,o]))})+'\n').replaceAll('\n','\r\n'));
const at={position:'0.000000, 0.000000, 0.000000',rotation:'0.000000, 0.000000, 0.000000',scale:'1.000000, 1.000000, 1.000000'},ground=`levels\\${NAME}\\ground`;
part('scene_object',{},[{clsid:2,co_flags:0,flags:0,name:'ground',...at,reference_name:ground,version:18}],
    {AppendRandom:{AppendRandomMaxRotation:at.position,AppendRandomMaxScale:at.scale,AppendRandomMinRotation:at.position,AppendRandomMinScale:at.scale,AppendRandomObjects_size:0}});
part('sector',{},[{change_map_to_idx:255,clsid:8,co_flags:0,default:'on',item_mesh_name_0000:'mesh',item_object_name_0000:'ground',items_count:1,name:'sector_0000',...at,sector_color:'255, 255, 255, 0',version:18}]);
fs.writeFileSync(`${scene}/light.part`,(G+ini({lcontrols:{$hemi:1,$static:0,$sun:2},main:{flags:0,lcontrol_last_idx:3,objects_count:1,sun_shadow_dir:'-0.436332, 5.096362',version:0},modif:{name:'',time:0},
    // The compiler asks for at least one lamp
    object_0:{anim_ref_name:'',attenuation0:'1.000000',attenuation1:'0.050000',attenuation2:'0.000000',brightness:'0.100000',clsid:3,co_flags:0,color:'1.000000, 0.900000, 0.750000, 0.000000',cone:'0.392699',fallof_texture:'',light_control:0,light_flags:3,
        name:'lamp',position:'0.000000, 3.000000, 0.000000',range:'6.000000',rotation:at.rotation,scale:at.scale,type:1,use_in_d3d:'on',version:17,virtual_size:'0.000000'}})+'\n').replaceAll('\n','\r\n'));
const f=v=>v.toFixed(6);
fs.writeFileSync(`${raw}/levels/${NAME}.level`,(ini({
    build_params:{light_jitter_samples:9,light_pixel_per_meter:f(10),light_quality:1,light_quality_reserved:0,light_rms:4,light_rms_zero:4,...Object.fromEntries([0,1,2,3,4,5].map(i=>[`reserved_${i}`,f(0)])),smooth_angle:f(75),weld_distance:f(.005)},
    camera:{hpb:'0.000000, -0.250000, 0.000000',pos:'0.000000, 6.000000, -14.000000'},guid:{guid_g0:ID[0],guid_g1:ID[1]},
    level_options:{bop:'""',game_type:126,level_path:NAME,level_prefix:NAME,light_hemi_quality:3,light_sun_quality:3,map_version:'1.0',version:12,version_bp:9},
    level_tag:{create_time:0,owner:'coe'},version:{value:5}})+'\n').replaceAll('\n','\r\n'));

// --- where one can walk
const m=Math.floor((HALF-1)/CELL),w=m*2+1,NO=0xffffff,cells=[],edge=m*CELL;
for(let i=0;i<w;i++)for(let j=0;j<w;j++){
    const b=Buffer.alloc(21),to=(a,c)=>a<0||c<0||a>=w||c>=w?NO:a*w+c;
    [to(i-1,j),to(i,j+1),to(i+1,j),to(i,j-1)].forEach((v,k)=>b.writeUIntLE(v,k*3,3));
    b.writeUInt16LE(UP(),12);b.writeInt16LE(i-m,14);b.writeUInt16LE(0,16);b.writeInt16LE(j-m,18);cells.push(b);
}
// The direction straight up as the engine packs it: signs, then x and y of a unit sum
function UP(){return 126;}
fs.writeFileSync(`${scene}/ai_map.part`,Buffer.concat([chunk(0x7000,(()=>{const b=Buffer.alloc(16);b.writeBigUInt64LE(BigInt(ID[0]));b.writeBigUInt64LE(BigInt(ID[1]),8);return b;})()),
    chunk(0x800d,chunk(1,u16(2)),chunk(2,u32(0)),chunk(3,f32(-edge,-1,-edge,edge,1,edge)),chunk(4,f32(CELL,1,1.5,4)),chunk(6,u32(cells.length),...cells),chunk(8,f32(30),u32(1)),chunk(9,f32(.5)),chunk(7,u32(0)))]));

// --- the level itself
const forge=(...a)=>execFileSync(FORGE,a,{stdio:['ignore','pipe','pipe']}).toString();
const say=(...a)=>{try{return forge(...a);}catch(e){console.error(e.stdout?.toString().slice(-1500),e.stderr?.toString().slice(-1500));process.exit(1);}};
fs.rmSync(built,{recursive:true,force:true});
say('level','build',`${raw}/levels/${NAME}.level`,'--dest',built,'--objects',`${raw}/objects`,'--textures',PICS,'--game-materials',`${LIB}/gamemtl.xr`,'--force');
say('level','compile',built,'--steps','geometry,light,ai','--gamedata',LIB,'--textures',PICS,'--jobs','50%','--force');
console.log(say('level','verify',built).trim().split('\n').slice(-3).join('\n'));

// --- the graph: one level, two places that know of each other, and the player
const ai=fs.readFileSync(`${built}/level.ai`),count=ai.readUInt32LE(4),row=Math.floor((ai.readFloatLE(36)-ai.readFloatLE(24))/ai.readFloatLE(8)+1e-5+1.5),min=[16,20,24].map(o=>ai.readFloatLE(o)),fy=ai.readFloatLE(12);
const place=i=>{const o=56+i*23,xz=ai.readUIntLE(o+18,3);return [min[0]+Math.floor(xz/row)*CELL,min[1]+ai.readUInt16LE(o+21)/65535*fy,min[2]+xz%row*CELL];};
const near=(x,y)=>{let b=0,d=1e9;for(let i=0;i<count;i++){const q=place(i),e=Math.hypot(q[0]-x,q[2]-y);if(e<d){d=e;b=i;}}return b;};
const word=b=>[...b].reverse().map(x=>x.toString(16).padStart(2,'0')).join('').replace(/^(.{8})(.{4})(.{4})(.{4})/,'$1-$2-$3-$4-');
const spots=[near(-20,0),near(20,0)],V=2,GRAPH='7c0e5b52-46d1-4f0e-9a37-51d2ce40a001',guid=ai.subarray(40,56),dir=`${OUT}/temp-spawn`,t=(k,s)=>fs.writeFileSync(`${dir}/${k}`,s.replaceAll('\n','\r\n'));
fs.rmSync(dir,{recursive:true,force:true});fs.mkdirSync(dir);
const flat=o=>Object.entries(o).map(([s,k])=>`[${s}]\n`+Object.entries(k).map(([a,b])=>`${a} = ${b}\n`).join('')).join('\n'),c=v=>v.map(x=>+x.toFixed(4)).join(',');
t('graphs_header.ltx',flat({header:{version:10,vertex_count:V,edges_count:2,point_count:V,level_count:1,guid:GRAPH}}));
t('graphs_levels.ltx',flat({0:{name:NAME,section:'level01',offset:'0,0,0',id:1,guid:word(guid)}}));
t('graphs_vertices.ltx',flat(Object.fromEntries(spots.map((s,i)=>[i,{level_point:c(place(s)),game_point:c(place(s)),level_id:1,level_vertex_id:s,edge_offset:V*42+i*6,level_point_offset:V*42+12+i*20,edge_count:1,level_point_count:1,vertex_type:'0,0,0,0'}]))));
t('graphs_edges.ltx',flat({0:{game_vertex_id:1,distance:40},1:{game_vertex_id:0,distance:40}}));
t('graphs_points.ltx',flat(Object.fromEntries(spots.map((s,i)=>[i,{position:c(place(s)),level_vertex_id:s,distance:0}]))));
const cross=Buffer.alloc(48+count*6);cross.writeUInt32LE(cross.length,0);cross.writeUInt32LE(10,4);cross.writeUInt32LE(count,8);cross.writeUInt32LE(V,12);guid.copy(cross,16);
Buffer.from(GRAPH.replaceAll('-',''),'hex').reverse().copy(cross,32);
for(let i=0;i<count;i++){const q=place(i),k=q[0]<0?0:1;cross.writeUInt16LE(k,48+i*6);cross.writeFloatLE(Math.hypot(q[0]-place(spots[k])[0],q[2]-place(spots[k])[2]),50+i*6);}
fs.writeFileSync(`${dir}/graphs_cross_tables.gct`,cross);
const home=near(0,-10),h=c(place(home));
t('alife_spawns.ltx',`[0]
id = 65535
net_action = 1
section = actor
name = actor
script_game_id = 0
script_rp = 254
position = ${h}
direction = 0,0,0
respawn_time = 0
parent_id = 65535
phantom_id = 65535
script_flags = 41
version = 128
game_type = 65535
script_version = 12
client_data = 
spawn_id = 0
abstract.game_vertex_id = 0
abstract.distance = 0
abstract.direct_control = 1
abstract.level_vertex_id = ${home}
abstract.flags = 4294967231
abstract.custom_data = 
abstract.story_id = 4294967295
abstract.spawn_story_id = 4294967295
dynamic_visual.visual_name = actors\\stalker_hero\\stalker_hero_1
dynamic_visual.visual_flags = 0
creature.team = 0
creature.squad = 0
creature.group = 0
creature.health = 1
creature.dynamic_out_restrictions = 
creature.dynamic_in_restrictions = 
creature.killer_id = 65535
creature.game_death_time = 0
creature.update_health = 1
creature.update_timestamp = 0
creature.update_flags = 200
creature.update_position = ${h}
creature.update_model_yaw = 0
creature.update_torso_yaw = 0
creature.update_torso_pitch = 0
creature.update_torso_roll = 0
creature.update_team = 0
creature.update_squad = 0
creature.update_group = 0
trader.money = 0
trader.specific_character = 
trader.trader_flags = 0
trader.character_profile = actor
trader.community_index = 4294967295
trader.rank = 2147483649
trader.reputation = 2147483649
trader.character_name = 
trader.dead_body_can_take = 1
trader.dead_body_closed = 0
skeleton.name = $editor
skeleton.flags = 0
skeleton.source_id = 65535
actor.holder_id = 65535
actor.update_movement_state = 0
actor.update_acceleration = 0,0
actor.update_velocity = 0,0
actor.update_radiation = 0
actor.update_weapon = 252
actor.update_body = absent
actor.start_position_filled = 0
`);
for(const k of ['artefact_spawns','patrols','patrol_points','patrol_links'])t(`${k}.ltx`,'');
t('header.ltx',flat({header:{version:10,guid:'1d2f7c11-90ab-4c34-8a55-0a4be1cf2002',graph_guid:GRAPH,objects:1,level_count:1}}));
console.log(say('spawn','pack',dir,'--dest',`${game}/spawns/all.spawn`,'-f').trim().split('\n').at(-1));
console.log(say('spawn','verify',`${game}/spawns/all.spawn`).trim().split('\n').slice(-2).join('\n'));
fs.rmSync(dir,{recursive:true});
