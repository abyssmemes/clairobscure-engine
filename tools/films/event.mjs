// The invasion by itself: the clock says an emission is close, then somebody shoots at the stream.
export const hour=9.2, weather='w_partly1', soft=1.2, every=2, megabits=40;
export const setup=['gre_far_poses 0','gre_glow 0'];
export const keys=[
 {t:0,x:-20,h:5,z:330,look:[-10,2,420],fov:80,far:2,near:.15,speed:10,light:1,glow:0},
 {t:40,x:-20,h:5,z:331,look:[-10,2,420]},
];
const say=`local t='' for i=1,4 do if gre_swarm.left(i)>0 then local m=gre_swarm.middle(i); t=t..string.format(' [%d: left %d, middle %.0f %.0f %.0f, nearest %.1f]',i,gre_swarm.left(i),m.x,m.y,m.z,gre_swarm.nearest(i,db.actor:position())) end end local p=db.actor:position(); printf('GRE event: active %s, actor %s %s %s, health %s,%s',gre_invasion.active(),p.x,p.y,p.z,db.actor.health,t)`;
export const events=[
 [1,'lua',`gre_invasion.CHANCE=1; local m=surge_manager.get_surge_manager(); m.started=false; m.last_surge_time=m.last_surge_time or game.get_game_time(); m._delta=game.get_game_time():diffSec(m.last_surge_time)+100*level.get_time_factor(); printf('GRE event: option %s, delta %s',ui_options.get('alife/event/emission_state'),m._delta)`],
 ...[5,12,18,23,28,34,39].map(t=>[t,'lua',say]),
 ...Array.from({length:30},(_,k)=>[19+k*.12,'lua',`for i=1,4 do if gre_swarm.left(i)>0 then local a=gre_swarm.any(i); local p=db.actor:position(); p.y=p.y+1.5; a.y=a.y+.15; local d=vector():set(a):sub(p):normalize(); level.add_bullet(p,d,900,.6,1,db.actor:id(),8,200,'ammo_5.45x39_fmj',1) end end`]),
];
events.sort((a,b)=>a[0]-b[0]);
