// Bandits and stalkers fight in the field beside the hangar of the Garbage, an emission is close, and the beasts run right between them.
// The film only brings the two sides. The siren, the way of the stream, who hides, who shoots and whom the swarm
// turns on come from gre_invasion.warn(), the same event the game calls before an emission.
export const hour=12.6, weather='w_partly1', soft=1.6, every=3, megabits=45, pause=8000;
export const setup=['gre_far_poses 0','gre_glow 0','r__detail_height 0.5','gre_squads 2','gre_ai_budget 60'];
const G=11.8,cam=(t,x,h,z,lx,lh,lz,o={})=>({t,x,y:G+h,z,look:[lx,String(G+lh),lz],...o});
export const keys=[
 cam(0,-117,11,1482,-98,1,1508,{fov:66,far:2.5,near:.2,speed:12,light:1.05,glow:0,mist:1}),
 cam(14,-118,7,1485,-96,1,1508),
 cam(28,-116,5,1488,-88,1,1506,{fov:60}),
 cam(42,-110,7,1484,-102,1,1518),
 cam(56,-106,8,1486,-106,1,1530,{fov:62}),
 cam(68,-105,7,1488,-104,0,1512),
 cam(80,-106,6,1489,-100,0,1503),
 cam(90,-106,8,1492,-118,0,1478,{fov:64}),
 cam(102,-108,7,1484,-122,0,1460),
 cam(114,-110,6,1478,-124,0,1455,{fov:62}),
 cam(126,-112,5,1474,-126,0,1452),
 cam(138,-114,5,1476,-124,0,1454),
 cam(150,-112,7,1482,-120,0,1458,{fov:64}),
 cam(164,-108,12,1490,-116,0,1466),
 cam(178,-104,17,1498,-114,0,1470,{fov:66}),
];
const who=(f,l)=>l.map(n=>`'sim_default_${f}_${n}'`);
const add=(f,l,n,x,z,fx)=>`gre_film_army.add{side='${f}',who={${who(f,l)}},n=${n},at={${x},${z}},y=13,face={${fx},${z}},row=6,gap=2.4}`;
const state=`local a,h,s,r=0,0,0,0 for _,i in ipairs(db.OnlineStalkers) do local o=level.object_by_id(i) if o and o:alive() and o:position():distance_to(db.actor:position())<120 then local is,p=gre_invasion.afraid(o) if is then a=a+1 if p=='shoot' then s=s+1 elseif p then r=r+1 else h=h+1 end end end end local n,f,g,d=0,0,0,0 for i=1,9 do n=n+gre_swarm.left(i) f=f+gre_swarm.feasting(i) g=g+gre_swarm.angry(i) d=d+gre_swarm.fallen(i) end printf('GRE swarm: afraid %s, hide %s, shoot %s, run %s; beasts %s, angry %s, eat %s, dead %s',a,h,s,r,n,g,f,d) local t='' for _,w in ipairs({'hide','shoot','run'}) do local c,x,z=0,0,0 for _,i in ipairs(db.OnlineStalkers) do local o=level.object_by_id(i) if o and o:alive() and o:position():distance_to(db.actor:position())<120 then local is,p=gre_invasion.afraid(o) if is and (p or 'hide')==w then local q=o:position() c=c+1 x=x+q.x z=z+q.z end end end if c>0 then t=t..w..' '..math.floor(x/c)..' '..math.floor(z/c)..'; ' end end printf('GRE where: %s',t) gre_film_army.count()`;
export const events=[
 [.1,'lua',add('bandit',[0,1,2,1],20,-144,1505,-100)],[.1,'lua',add('stalker',[0,1,2,1],20,-66,1505,-100)],
 [24,'lua',add('bandit',[0,1,2],10,-152,1500,-100)],[30,'lua',add('stalker',[0,1,2],10,-58,1500,-100)],
 [2,'lua','gre_film_operator.on=true'],[26,'lua','gre_invasion.warn(3)'],
 ...Array.from({length:22},(_,k)=>[6+k*8,'lua',state]),
].sort((a,b)=>a[0]-b[0]);
