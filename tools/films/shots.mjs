// Somebody shoots at the stream from the middle of the street: some fall, the nearest turn on him.
export const hour=9.2, weather='w_partly1', soft=1.2, every=1, megabits=40;
export const setup=['gre_far_poses 0','gre_glow 0','g_god off'];
export const keys=[
 {t:0,x:-203,h:2.6,z:-146,look:[-160,1,-145],fov:80,far:2,near:.15,speed:10,light:1,glow:0},
 {t:32,x:-202,h:2.6,z:-146,look:[-160,1,-145]},
];
const say=`local t='' for i=1,2 do if gre_swarm.left(i)>0 then t=t..string.format(' [%d: left %d, fallen %d, angry %d, nearest %.1f]',i,gre_swarm.left(i),gre_swarm.fallen(i),gre_swarm.angry(i),gre_swarm.nearest(i,db.actor:position())) end end printf('GRE shots: health %s,%s',db.actor.health,t)`;
const from=(x,z)=>`vector():set(${x},-18,${z})`;
export const events=[
 // who hurt whom: health before and after every bite, and who killed
 [.3,'lua',`local told=0 local function who(o) return o and o:name() or '-' end RegisterScriptCallback('npc_on_hit_callback',function(npc,amount,dir,by) if told<60 then told=told+1 printf('GRE hurt: %s by %s, %s, health now %s',npc:name(),who(by),amount,npc.health) end end) RegisterScriptCallback('npc_on_death_callback',function(npc,by) printf('GRE hurt: %s killed by %s',npc:name(),who(by)) end)`],
 [.4,'lua',`local n,bad=0,{} ini_sys:section_for_each(function(k) if ini_sys:line_exist(k,'cform') and ini_sys:line_exist(k,'class') then n=n+1; local v=ini_sys:line_exist(k,'visual') and ini_sys:r_string_ex(k,'visual'); if not v or v=='' then bad[#bad+1]=k end end end) printf('GRE models: of %s things %s have none: %s',n,#bad,table.concat(bad,' '))`],

 [1,'lua',`gre_invasion.start(0,${from(-140,-145)},${from(-270,-150)},900) gre_invasion.start(1,${from(-140,-145)},${from(-270,-150)},100)`],
 ...[14,18,22,25,28,31].map(t=>[t,'lua',say]),
 ...Array.from({length:60},(_,k)=>[18.05+k*.1,'lua',`for i=1,2 do if gre_swarm.left(i)>0 and gre_swarm.nearest(i,db.actor:position())<30 then local a=gre_swarm.any(i); local p=db.actor:position(); p.y=p.y+1.5; if a:distance_to(p)<40 then a.y=a.y+.15; local d=vector():set(a):sub(p):normalize(); level.add_bullet(p,d,900,.6,1,db.actor:id(),8,200,'ammo_5.45x39_fmj',1) end end end`]),
];
// the dogs are set on the nearest person, the film guards the one who holds the camera
events.push(...[16,18,20,23,26,31].map(t=>[t,'lua',`gre_bitten=gre_bitten or (function() local best,id=1e9 for _,i in ipairs(db.OnlineStalkers) do local o=level.object_by_id(i) if o and o:alive() and string.find(o:name(),'^sim_') then local d=gre_swarm.nearest(2,o:position()) if d<best then best=d; id=i end end end return id end)(); local o=gre_bitten and level.object_by_id(gre_bitten); if o then gre_swarm.anger(2,o:position(),25,o:id(),12); printf('GRE bites: %s health %s alive %s, nearest dog %s',o:name(),o.health,o:alive(),gre_swarm.nearest(2,o:position())) end`]));
events.sort((a,b)=>a[0]-b[0]);
