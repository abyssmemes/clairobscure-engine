// The way over the whole Zone in three minutes: every land has its own weather. The places are those of the long flight.
import {keys as places} from './world.mjs';
export const hour=6.6, weather='w_clear1', soft=2.2, every=5, megabits=45;
export const setup=['gre_far_poses 0','ssfx_rain_1 2.6,0.12,0.6,2','ssfx_rain_2 0.85,0.45,1.2,0.5','ssfx_rain_3 0.6,3,0,0','gre_glow 0','gre_glow_force 4','gre_degrees -3'];
const at=(x,z)=>places.findIndex(k=>k.x===x&&k.z===z);
// what is left out: long stays near the ground
const out=[[-190,-165],[-985,-118],[329,3318],[326,3352],[-596,4060],[-196,6058]].map(p=>at(...p));
const keep=places.filter((k,i)=>!out.includes(i)).map(({t,...k})=>({...k}));
for(const k of keep)if(k.x<-800&&k.glow)k.glow*=.55; // the swamps are green enough
{const i=keep.findIndex(k=>k.x===600&&k.z===5140);keep[i].look=[250,30,5180];keep.splice(i+1,0,{x:250,h:80,z:5170,look:[-200,20,5500],glow:.6});}
export const speeds={low:9,middle:44,high:110};
let last=null,t=0;
for(const k of keep){
  if(last){
    const far=Math.hypot(k.x-last.x,k.z-last.z,(k.h-last.h)), h=(k.h+last.h)/2;
    const v=h<14?speeds.low+h*.6:h<90?speeds.middle:speeds.high;
    const yaw=a=>Math.atan2(a.look[0]-a.x,a.look[2]-a.z);let turn=Math.abs(yaw(k)-yaw(last));if(turn>Math.PI)turn=2*Math.PI-turn;
    t+=Math.max(far/v,turn/.32,k.z>6630?5:2.2);
  }
  k.t=+t.toFixed(1);last=k;
}
export const keys=keep;
const when=(x,z)=>keys.find(k=>k.x===x&&k.z===z).t;
export const events=[
  [when(-330,-190),'cmd','gre_degrees 9'],
  [when(-560,-80),'cmd','gre_glow_force 3'],
  [when(-180,160),'weather','w_rain1'],
  [when(78,1480)-3,'weather','w_storm2'],
  [when(78,1480)-3,'cmd','gre_glow_force 2'],
  [when(-15,2340),'cmd','gre_thunder 4'],
  [when(130,2860)-6,'cmd','gre_degrees -1'],
  [when(331,3336)+1,'weather','w_partly1'],
  [when(331,3336)+1,'cmd','gre_thunder 0'],
  [when(250,3480)+2,'cmd','gre_degrees 8'],
  [when(-60,3720),'weather','w_foggy1'],
  [when(-470,4270),'cmd','gre_glow_force 5'],
  [when(690,4850)+2,'weather','w_partly1'],
  [when(600,5140),'cmd','gre_glow_force 4'],
  [when(-240,6082),'cmd','gre_glow_force 2'],
].sort((a,b)=>a[0]-b[0]);
