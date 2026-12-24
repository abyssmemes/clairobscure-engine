// A cold day: frost in the village at dawn, the sun melts it, wet snow at noon, drizzle in the evening.
export const hour=6.6, weather='w_clear1', soft=1.8, every=3, megabits=45, pause=8000;
export const setup=['gre_far_poses 0','gre_glow 0','gre_degrees -3','gre_ai_budget 60'];
const people=(x,z,n,face)=>`gre_film_army.add{side='s',who={'sim_default_stalker_1','sim_default_stalker_0','sim_default_stalker_2'},n=${n},at={${x},${z}},face={${face}},row=3,gap=1.7}`;
export const keys=[
 // breath of the people in the village
 {t:0,x:-171,h:1.75,z:-147.5,look:[-167,1.45,-141.5],fov:52,far:1.5,near:.2,light:1.1,glow:0,mist:1,clock:6.9},
 {t:14,x:-170.2,h:1.7,z:-146.2,look:[-166.8,1.45,-141.3],clock:7.0},
 // the sun comes over a white meadow
 {t:14.1,x:-60,h:1.8,z:60,look:[-54,1.2,80],fov:66,clock:7.05,cut:true},
 {t:34,x:-57,h:1.75,z:66,look:[-50,.9,86],clock:9.7},
 // beasts in the cold
 {t:34.1,x:-60,h:2,z:62,look:[-57,.8,72],fov:58,clock:9.8,cut:true},
 {t:46,x:-59,h:1.95,z:63,look:[-57,.8,72],clock:9.85},
 // wet snow in the village
 {t:46.1,x:-172,h:1.8,z:-150,look:[-165,2.2,-140],fov:66,clock:12,light:1.5,cut:true},
 {t:60,x:-169,h:1.8,z:-147,look:[-163,1.7,-138],clock:12.05},
 // drizzle
 {t:60.1,x:-62,h:1.7,z:58,look:[-52,2.2,80],fov:66,clock:15,light:1.4,cut:true},
 {t:72,x:-60,h:1.6,z:62,look:[-50,2,84],clock:15.05},
];
export const events=[
 [0.2,'lua',people(-167,-141.5,3,'-171,-147.5')],
 [28,'lua',`gre_film_army.add{side='b',who={'boar_normal','boar_normal','flesh_normal'},n=3,at={-56,76},face={-60,62},row=3,gap=2.5}`],
 [46.1,'now','w_rain2'],[46.1,'cmd','gre_degrees -1'],
 [60.1,'now','w_cloudy1'],[60.1,'cmd','gre_degrees 8'],
];
