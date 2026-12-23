// Test only: maps of places where a battle could be.
export const setup=['gre_far_poses 0'],pause=3500;
const d={weather:'w_clear1',hour:12,far:5,cmd:'r__exposure 0.95; gre_glow 0'};
export const stills=[
 ...[['prip1',700,200,5012],['prip2',700,200,4900],['prip3',700,200,5130],['outsk',1274,200,5250],['dead',-1148,200,3290],['liman',-1190,200,4620]].map(([n,x,h,z])=>[n,x,h,z,0,-1.55,d]),
 ...[0,1.57,3.14,4.71].map(y=>['street'+Math.round(y),700,3,5012,y,0,{...d,hour:17.5}]),
];
