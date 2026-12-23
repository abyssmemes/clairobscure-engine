// A pack against a pack on the square of Dead City: dogs, snorks and then boars.
export const hour=17.2, weather='w_partly1', soft=1.6, every=3, megabits=40, pause=8000;
export const setup=['gre_far_poses 0','gre_glow 0','gre_glow_force 3','gre_ai_budget 60'];
const X=-1200,Z=3288,G=17;
const cam=(t,dx,h,dz,lx,lh,lz,o={})=>({t,x:X+dx,y:G+h,z:Z+dz,look:[X+lx,String(G+lh),Z+lz],...o});
export const keys=[
 cam(0,25,6.5,-11,-12,1,2,{fov:62,far:2.5,near:.2,speed:12,light:1.05,glow:.3,mist:1}),
 cam(14,23,4.6,-11,-14,1,2),
 cam(28,18,2.6,-9,-12,.7,2,{fov:58}),
 cam(44,8,1.8,-7,-8,.6,3),
 cam(60,-4,2.4,-8,6,.6,3),
 cam(76,-16,4,-10,4,.4,2,{fov:62}),
 cam(92,-24,3,-6,0,.6,2,{fov:58}),
 cam(108,-18,2,-5,4,.6,2),
 cam(124,-4,3,-9,2,.4,3),
 cam(142,10,5,-12,-4,.4,2,{fov:62}),
 cam(158,17,5.4,-12,-8,.6,1),
 cam(174,25,7.5,-11,-12,1,2,{fov:66}),
];
const add=(side,who,n,x,fx,row=6,z=0)=>`gre_film_army.add{side='${side}',who={${who.map(w=>`'${w}'`)}},n=${n},at={${X+x},${Z+z}},y=${G},face={${X+fx},${Z+z}},row=${row},gap=1.8}`;
const dogs=['dog_normal','dog_strong','pseudodog_normal','dog_normal'],snorks=['snork_normal','snork_strong','snork_normal'],boars=['boar_normal','boar_strong'];
export const events=[
 [.1,'lua',add('dogs',dogs,30,-16,0)],[.1,'lua',add('snorks',snorks,14,16,0)],
 [24,'lua',add('dogs',dogs,16,-36,0)],[36,'lua',add('snorks',snorks,6,36,0)],[44,'lua',add('dogs',dogs,20,-36,0)],
 [58,'lua',add('boars',boars,12,40,0)],[70,'lua',add('dogs',dogs,22,-40,0)],[82,'lua',add('snorks',snorks,8,38,0)],[90,'lua',add('dogs',dogs,22,38,0)],
 [104,'lua',add('boars',boars,12,40,0)],[114,'lua',add('dogs',dogs,22,-40,0)],[128,'lua',add('snorks',snorks,8,38,0)],[138,'lua',add('dogs',dogs,22,-38,0)],[150,'lua',add('dogs',dogs,16,36,0)],
 ...[4,10,20,30,45,60,80,100,120,140,160,172].map(t=>[t,'lua','gre_film_army.count() gre_film_army.look()']),
].sort((a,b)=>a[0]-b[0]);
