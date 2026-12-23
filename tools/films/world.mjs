// One day over the whole Zone: from the village of the rookies to the power plant.
export const hour=6.35, weather='w_clear1', soft=2.6, every=3, megabits=40;
export const setup=['gre_far_poses 0','ssfx_rain_1 2.6,0.12,0.6,2','ssfx_rain_2 0.85,0.45,1.2,0.5','ssfx_rain_3 0.6,3,0,0','gre_glow 0','gre_glow_force 4'];
export const keys=[
 // the village wakes up
 {t:0,x:-206,h:2.6,z:-146,look:[-150,2,-146],fov:62,far:2.5,near:.2,light:1.3,glow:0,clock:6.35},
 {t:11,x:-197,h:3.4,z:-146,look:[-150,3,-143]},
 {t:20,x:-190,h:24,z:-165,look:[-130,4,-40],fov:66,far:3.5,light:1.12},
 {t:30,x:-330,h:52,z:-190,look:[-800,8,-140],near:.3,light:.96},
 // green morning over the swamps
 {t:45,x:-830,h:30,z:-40,look:[-1010,3,-150],far:3,glow:.8,light:.92},
 {t:55,x:-982,h:17,z:-112,look:[-958,3,-240],glow:.95,light:.8},
 {t:61,x:-1012,h:10,z:-142,look:[-900,4,-150],light:.76},
 {t:67,x:-1030,h:7,z:-128,look:[-900,4,-105],near:.2},
 {t:80,x:-985,h:6.5,z:-118,look:[-850,6,-92],glow:.95,light:.8,clock:7.05},
 // higher and higher, until the end of the map is seen
 {t:93,x:-900,h:75,z:-110,look:[-640,14,260],far:5,near:.4,glow:.6,light:.88},
 {t:110,x:-560,h:360,z:-80,look:[40,30,1500],far:8,near:1,fov:72,glow:.5,light:.92},
 {t:126,x:-180,h:430,z:160,look:[160,40,2400],far:9,light:.94},
 {t:142,x:50,h:190,z:560,look:[70,14,1300],far:7,near:.6,fov:68,glow:.5,light:.95},
 // heaps of the Garbage
 {t:156,x:66,h:56,z:960,look:[80,8,1380],far:4.5,near:.3,light:1,glow:.4,clock:7.96},
 {t:170,x:78,h:44,z:1480,look:[10,20,2000],light:1,glow:0},
 // rain over the Bar and Rostok
 {t:186,x:10,h:66,z:2100,look:[-40,14,2450],far:3.5,light:1,clock:8.9},
 {t:200,x:-15,h:58,z:2340,look:[-80,8,2560]},
 {t:212,x:-60,h:50,z:2600,look:[80,14,2950],light:1.02,clock:9.5},
 // storm at the military warehouses
 {t:221,x:130,h:74,z:2860,look:[330,14,3300],far:4},
 {t:229,x:322,h:52,z:3150,look:[331,8,3400],light:1.02,clock:9.9},
 {t:235,x:332,h:36,z:3235,look:[331,8,3420]},
 {t:241,x:329,h:8,z:3318,look:[330,8,3450],near:.2,fov:72},
 {t:252,x:331,h:4.6,z:3336,look:[330,13,3440],clock:10.45},
 {t:257,x:326,h:36,z:3352,look:[200,24,3600]},
 {t:264,x:250,h:70,z:3480,look:[-150,40,3850],near:.4,fov:68,light:.95},
 // the sun runs to the evening over the Red Forest
 {t:274,x:-60,h:150,z:3720,look:[-560,30,4060],far:5,light:.88,clock:12.2},
 {t:286,x:-420,h:78,z:3960,look:[-660,14,4090],far:3.5,glow:.6,light:.9,clock:17.3},
 {t:300,x:-574,h:11,z:4060,look:[-720,10,4046],near:.2,glow:1},
 {t:312,x:-596,h:5,z:4060,look:[-740,14,4040],clock:17.75},
 {t:318,x:-586,h:42,z:4082,look:[-420,20,4400]},
 {t:327,x:-470,h:78,z:4270,look:[60,30,4560],near:.4,glow:.4,light:.94,clock:18.1},
 // mist among the houses of Pripyat
 {t:342,x:430,h:74,z:4640,look:[690,14,4900],far:3.2,glow:.55,mist:2.4,clock:18.6},
 {t:356,x:690,h:50,z:4850,look:[720,16,5060],light:.94,mist:2.8},
 {t:370,x:600,h:78,z:5140,look:[260,30,5560],glow:.4,mist:2,clock:18.98},
 // Zaton: green air, then the last fire of the sun
 {t:387,x:-60,h:44,z:5930,look:[-330,12,6040],far:3.5,glow:.85,mist:1,light:.88,clock:19.3},
 {t:395,x:-196,h:36,z:6058,look:[-410,9,6070]},
 {t:402,x:-230,h:7,z:6082,look:[-420,9,6060],near:.2,glow:1},
 {t:412,x:-240,h:7.5,z:6082,look:[-430,12,6070],clock:19.55},
 {t:424,x:-190,h:56,z:6260,look:[60,40,6950],far:5,near:.4,glow:.8,clock:19.72},
 // the power plant in the last light
 {t:438,x:80,h:96,z:6640,look:[200,40,7060],light:.95,fov:66},
 {t:452,x:260,h:125,z:6750,look:[210,46,7080],fov:64,light:1.02,clock:19.95},
 {t:462,x:380,h:230,z:6620,look:[220,60,7100],far:8,near:1,fov:70,light:1.08,clock:20.02},
];
export const events=[
 [30,'cmd','gre_glow_force 4'],
 [148,'weather','w_rain1'],
 [172,'weather','w_storm2'],
 [222,'cmd','gre_thunder 4'],
 [252,'weather','w_partly1'],
 [262,'cmd','gre_thunder 0'],
 [88,'cmd','gre_glow_force 3'],
 [172,'cmd','gre_glow_force 2'],
 [277,'weather','w_foggy1'],
 [320,'cmd','gre_glow_force 5'],
 [356,'weather','w_partly1'],
 [372,'cmd','gre_glow_force 4'],
 [408,'cmd','gre_glow_force 2'],
];
// seven minutes
const pace=420/keys.at(-1).t; for(const k of keys)k.t*=pace; for(const e of events)e[0]=Math.round(e[0]*pace*10)/10;
events.sort((a,b)=>a[0]-b[0]);
