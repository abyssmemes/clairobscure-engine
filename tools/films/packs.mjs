// A pack against a pack: dogs meet boars and flesh on an open meadow.
export const hour=18.2, weather='w_partly1', soft=1.6, every=3, megabits=40, pause=6000;
export const setup=['gre_far_poses 0','gre_glow 0','gre_glow_force 3'];
const X=1040,Z=208;
const cam=(t,dx,h,dz,lx,lh,lz,o={})=>({t,x:X+dx,h,z:Z+dz,look:[X+lx,lh,Z+lz],...o});
export const keys=[
 cam(0,-70,14,-46,0,2,0,{fov:62,far:2.5,near:.2,speed:12,light:1.15,glow:.35,mist:1}),
 cam(14,-56,7,-40,20,1,0),
 cam(26,-30,3,-30,14,1,0,{fov:58}),
 cam(40,-14,2,-24,6,.8,0),
 cam(56,6,2,-24,2,.8,0),
 cam(72,22,3.5,-18,0,.8,2),
 cam(90,24,8,8,0,.5,0,{fov:64}),
 cam(108,8,11,26,0,.5,0),
 cam(126,-16,5,24,0,.6,0,{fov:58}),
 cam(144,-26,3,6,0,.7,0),
 cam(160,-34,9,-14,0,1,0),
 cam(176,-60,24,-40,0,2,0,{fov:66}),
];
const add=(side,who,n,x,z,fx,fz,row)=>`gre_film_army.add{side='${side}',who={${who.map(w=>`'${w}'`)}},n=${n},at={${X+x},${Z+z}},face={${X+fx},${Z+fz}},row=${row},gap=2.8}`;
const dogs=['dog_normal','dog_strong','dog_normal','dog_weak'],boars=['boar_normal','flesh_normal','boar_strong'];
export const events=[
 [.1,'lua',add('dogs',dogs,50,-46,0,0,0,12)],
 [.1,'lua',add('boars',boars,34,46,0,0,0,10)],
 [70,'lua',add('dogs',dogs,30,-60,10,0,0,10)],
 [84,'lua',add('boars',boars,20,58,-10,0,0,10)],
 [116,'lua',add('dogs',dogs,30,-60,-8,0,0,10)],
 ...[5,15,30,45,60,80,100,120,140,160,175].map(t=>[t,'lua','gre_film_army.count()']),
].sort((a,b)=>a[0]-b[0]);
