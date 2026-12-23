// A war of two factions in a street of Pripyat: Duty comes from the east, Monolith holds the west.
export const hour=17.3, weather='w_partly1', soft=1.6, every=3, megabits=40, pause=8000;
export const setup=['gre_far_poses 0','gre_glow 0','gre_glow_force 3','gre_squads 2','gre_ai_budget 60'];
const X=700,Z=5007;
const G=14.8,cam=(t,dx,h,dz,lx,lh,lz,o={})=>({t,x:X+dx,y:G+h,z:Z+dz,look:[X+lx,String(G+lh),Z+lz],...o});
export const keys=[
 cam(0,48,8,0,-20,2,0,{fov:62,far:2.5,near:.2,speed:12,light:.95,glow:.3,mist:1}),
 cam(16,40,5,0,-20,1.4,0),
 cam(32,30,3,0,-30,1.4,0,{fov:58}),
 cam(48,16,2.2,-1,-40,1.4,0),
 cam(64,2,4.5,-2,30,1.2,2,{fov:62}),
 cam(80,-14,3,-1,30,1.2,1),
 cam(96,-30,3,0,20,1.4,0,{fov:58}),
 cam(112,-16,6,0,30,1,0),
 cam(128,4,3,-1,-40,1.4,0),
 cam(144,18,2.4,-1,-40,1.4,0),
 cam(160,32,5,0,-20,1.4,0,{fov:62}),
 cam(174,46,9,0,-20,2,0,{fov:66}),
];
const who=f=>(f==='monolith'?[3,2,4,3]:[1,2,1,3]).map(n=>`'sim_default_${f}_${n}'`);
const add=(f,n,x,fx,z=0)=>`gre_film_army.add{side='${f}',who={${who(f)}},n=${n},at={${X+x},${Z+z}},y=17.5,face={${X+fx},${Z+z}},row=5,gap=2.2}`;
export const events=[
 [.1,'lua',add('duty',20,30,0)],[.1,'lua',add('monolith',20,-34,0)],
 [40,'lua',add('duty',10,62,0)],[58,'lua',add('monolith',12,-66,0)],[84,'lua',add('duty',12,62,0)],[104,'lua',add('monolith',12,-66,0)],[124,'lua',add('duty',12,62,0)],
 ...[6,15,30,45,60,80,100,120,140,160,172].map(t=>[t,'lua','gre_film_army.count() gre_film_army.look()']),
].sort((a,b)=>a[0]-b[0]);
