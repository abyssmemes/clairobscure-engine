// Test only: who is the enemy everybody aims at.
export const hour=17.3, weather='w_partly1', soft=1.6, every=9, megabits=40, pause=3000;
export const setup=['gre_far_poses 0','gre_glow 0','gre_ai_budget 60'];
const cam=(t)=>({t,x:744,h:6,z:5012,look:[680,1.4,5012],fov:70,far:2,near:.2,speed:12,light:1.15,glow:.35,mist:1});
export const keys=[cam(0),cam(24)];
const add=(f,n,x,fx)=>`gre_film_army.add{side='${f}',who={'sim_default_${f}_1','sim_default_${f}_2'},n=${n},at={${700+x},5012},y=17.5,face={${700+fx},5012},row=5,gap=2.2}`;
const tell=`for _,i in ipairs({0,87,88,89,90,193,18803}) do local s,o=alife_object(i),level.object_by_id(i) printf('GRE who: %s %s section %s online %s at %s community %s model %s',i,s and s:name(),s and s:section_name(),s and s.online,s and vec_to_str(s.position),o and IsStalker(o) and character_community(o),o and o:get_visual_name()) end printf('GRE who: player at %s community %s',vec_to_str(db.actor:position()),character_community(db.actor)); flush()`;
export const events=[[.1,'lua',add('duty',10,40,0)],[.1,'lua',add('monolith',10,-46,0)],[3,'lua',tell],[20,'lua',tell],[20.5,'lua','gre_film_army.count() gre_film_army.look()']];
