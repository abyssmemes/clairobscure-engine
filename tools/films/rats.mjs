// First look at the swarms: rats, then dogs, through the street of the rookies.
export const hour=9.2, weather='w_partly1', soft=1.2, every=1, megabits=40;
export const setup=['gre_far_poses 0','gre_glow 0','gre_frame_log 5'];
export const keys=[
 {t:0,x:-206,h:3.2,z:-146,look:[-150,1.4,-145],fov:66,far:2,near:.15,speed:10,light:1.15,glow:0},
 {t:16,x:-200,h:2.4,z:-146,look:[-150,1,-145]},
 {t:20,x:-196,h:7,z:-150,look:[-160,1,-144]},
 {t:28,x:-204,h:3,z:-146,look:[-150,1,-145]},
 {t:36,x:-204,h:2.6,z:-146,look:[-150,1,-145]},
];
const at=(x,z)=>`vector():set(${x},-18,${z})`;
export const events=[
 [1,'lua',`printf('GRE swarm: %s',tostring(gre_invasion.start(0,${at(-140,-145)},${at(-270,-150)},900)))`],
 [12,'lua',`printf('GRE swarm: %s',tostring(gre_invasion.start(1,${at(-140,-145)},${at(-270,-150)},120)))`],
 ...[6,18,34].map(t=>[t,'lua',`local n=0 for id=1,2 do local p=gre_swarm.middle(id); printf('GRE swarm %s: left %s at %s %s %s',id,gre_swarm.left(id),p.x,p.y,p.z) end`]),
];
events.sort((a,b)=>a[0]-b[0]);
