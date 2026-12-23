// Test only: maps from above and first tries of the glowing places.
export const setup=['gre_far_poses 0'],pause=3000;
const d={weather:'w_clear1',hour:12,far:5,cmd:'r__exposure 0.95; gre_glow 0'}, g=(n,h,w,x=.95)=>({weather:w,hour:h,far:3,cmd:`r__exposure ${x}; gre_glow 1; gre_glow_force ${n}`});
export const stills=[
 ['marsh_top',-916,520,-82,0,-1.55,d],['zaton_top',-216,560,6086,0,-1.55,d],
 ['m_green',-922,2.2,-97,1.6,.03,g(4,8.6,'w_partly1')],['m_green2',-922,2.2,-97,.8,.03,g(4,17.8,'w_partly1')],['m_green3',-922,8,-97,4.4,-.04,g(4,17.8,'w_partly1')],
 ['z_green',-234,5,6082,4.6,0,g(4,18.6,'w_partly1',.9)],['z_dusk',-234,5,6082,4.6,0,g(2,19.4,'w_partly1',.9)],['z_moon',-234,5,6082,1.6,0,g(7,23.5,'w_clear1',1.4)],
 ['r_dusk',-600,3,4060,4.6,.04,g(2,18.6,'w_partly1',.95)],
 ['storm',330,4,3330,0,.08,{weather:'w_storm2',hour:13,far:3,cmd:'r__exposure 1.3; gre_glow 0; gre_thunder 3'}],
];
