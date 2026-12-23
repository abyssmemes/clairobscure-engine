// The invasion: a calm morning in the village, people run, rats and dogs pour through the street.
export const hour=7.6, weather='w_cloudy1', soft=1.6, every=3, megabits=40, pause=12000;
export const setup=['gre_far_poses 0','gre_glow 0','gre_glow_force 3'];
export const keys=[
 {t:0,x:-203,h:9,z:-147,look:[-150,2,-144],fov:62,far:2.5,near:.2,speed:20,light:1.1,glow:.35,mist:1.3},
 {t:14,x:-196,h:4,z:-146.5,look:[-150,1.4,-144]},
 {t:26,x:-190,h:2.4,z:-146,look:[-150,1.2,-144],fov:58},
 {t:40,x:-192,h:1.5,z:-146,look:[-155,.8,-144]},
 {t:54,x:-195,h:1.1,z:-146,look:[-165,.5,-145]},
 {t:66,x:-199,h:2.6,z:-147,look:[-160,.6,-144],fov:62},
 {t:80,x:-196,h:8,z:-150,look:[-165,0,-143]},
 {t:94,x:-188,h:10,z:-152,look:[-170,0,-142]},
 {t:108,x:-194,h:4,z:-148,look:[-160,.8,-144]},
 {t:122,x:-200,h:1.8,z:-146.5,look:[-160,.8,-144],fov:58},
 {t:138,x:-203,h:4,z:-147,look:[-155,1,-144]},
 {t:152,x:-206,h:16,z:-150,look:[-120,2,-142],fov:66},
 {t:168,x:-212,h:30,z:-156,look:[-90,2,-138],far:4},
];
const at=(x,z)=>`vector():set(${x},-14,${z})`,go=(kind,count,rate,wide)=>`gre_invasion.start(${kind},${at(-105,-143)},${at(-275,-150)},${count},${wide},${rate})`;
export const events=[
 [14,'lua',go(0,1700,60,9)],
 [50,'lua',go(1,160,7,10)],
 [70,'lua',go(0,1700,60,11)],
 [96,'lua',go(1,200,9,11)],
 [104,'lua',go(0,1700,55,12)],
 [150,'cmd','gre_glow_force 2'],
];
