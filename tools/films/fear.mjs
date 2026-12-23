// Do people of the village hide, run and lose their heads when the rats come?
export const hour=9.2, weather='w_partly1', soft=1.2, every=1, megabits=40;
export const setup=['gre_far_poses 0','gre_glow 0'];
export const keys=[
 {t:0,x:-202,h:3.4,z:-146,look:[-150,1,-145],fov:80,far:2,near:.15,speed:10,light:1,glow:0},
 {t:30,x:-201,h:3.4,z:-146,look:[-150,1,-145]},
];
const at=(x,z)=>`vector():set(${x},-18,${z})`;
const count=`local n,a,p,c,v,out=0,0,0,0,0,{} for _,id in ipairs(db.OnlineStalkers) do local o=level.object_by_id(id) if o and o:alive() and o:position():distance_to(${at(-185,-146)})<130 then n=n+1; local f,l=gre_invasion.afraid(o); if f then a=a+1; if l then p=p+1 end end; if surge_rush_scheme_common.get_cover_params(o) then c=c+1 end; if surge_rush_scheme_common.is_valid_npc(o) then v=v+1 end; local m=o:motivation_action_manager(); local k=m and m:initialized() and tostring(m:current_action_id()) or '-'; out[k]=(out[k] or 0)+1 end end local t='' for k,q in pairs(out) do t=t..' '..k..'x'..q end; printf('GRE fear: people %s, valid %s, afraid %s, panic %s, have cover %s, actions%s',n,v,a,p,c,t)`;
// Rays from the inside through the border of the world, at three heights, every 20 metres.
const wall=`local n,bad=0,{} local function look(x,z,dx,dz) for _,h in ipairs({1,12,45}) do local id=level.vertex_id(vector():set(x,0,z)); local r=ray_pick(); local down=ray_pick(); down:set_position(vector():set(x,190,z)); down:set_direction(vector():set(0,-1,0)); down:set_range(400); down:set_flags(2); if down:query() then local y=190-down:get_distance(); r:set_position(vector():set(x,y+h,z)); r:set_direction(vector():set(dx,0,dz)); r:set_range(12); r:set_flags(2); n=n+1; if not r:query() then bad[#bad+1]=x..':'..z..'+'..h end else bad[#bad+1]=x..':'..z..' no land' end end end for x=-1890,2530,20 do look(x,-1052,0,-1) look(x,8760,0,1) end for z=-1050,8750,20 do look(-1900,z,-1,0) look(2536,z,1,0) end printf('GRE wall: %s rays, %s went through, %s',n,#bad,table.concat(bad,' ',1,math.min(#bad,8)))`;
export const events=[
 [2.5,'lua',wall],
 [.5,'lua',count],
 [1,'lua',`printf('GRE swarm: %s',tostring(gre_invasion.start(0,${at(-120,-144)},${at(-270,-150)},900)))`],
 ...[6,10,14,20,28].map(t=>[t,'lua',count]),
];
events.sort((a,b)=>a[0]-b[0]);
