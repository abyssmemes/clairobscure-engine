// Which location gives its nature to a place between the locations. Near a location it is this one,
// in between the neighbours mix in clumps. The answer depends only on the place, so all pieces agree.
import {CELL,X0,Z0,NX,NZ} from './world-cut.mjs';
// bare: how brown the ground is; trees, bushes: share of the usual density; from: who lends high trees;
// reeds: grow where it is wet, more of them make a swamp
const NATURE={
    k00_marsh:{bare:.35,trees:.4,bushes:1.3,reeds:1,from:'l03_agroprom'},l01_escape:{},y04_pole:{trees:.6},k01_darkscape:{trees:1.2},
    l02_garbage:{bare:.2,trees:.8},l03_agroprom:{reeds:.35},l04_darkvalley:{},k02_trucks_cemetery:{trees:1.2},
    l05_bar:{bare:.2},l06_rostok:{bare:.25},l07_military:{},l08_yantar:{bare:.4,trees:.8,reeds:.35},
    l09_deadcity:{bare:.3,trees:.7,from:'l08_yantar'},l10_red_forest:{bare:1},l10_radar:{bare:.75},l10_limansk:{bare:.5,reeds:.3},
    l11_hospital:{bare:.4,from:'l10_limansk'},jupiter:{bare:.4,trees:.8,reeds:.4},pripyat:{bare:.25},l11_pripyat:{bare:.2},
    zaton:{bare:.5,trees:.5,reeds:.8,from:'jupiter'},l12_stancia:{bare:.6,trees:.7},l12_stancia_2:{bare:.65,trees:.6,from:'l12_stancia'},
    l13_generators:{bare:.8,trees:.6,from:'l12_stancia'},
};
export const nature=n=>({bare:0,trees:1,bushes:1,reeds:0,...NATURE[n]});
export function biomes(world,own,dist){
    const names=Object.keys(world).filter(n=>!n.startsWith('land_')),rect=names.map(n=>{const o=world[n].offset,w=world[n].walk;return [w[0]+o[0],w[1]+o[2],w[2]+o[0],w[3]+o[2]];});
    const hash=(i,j)=>{let h=Math.imul(i,374761393)+Math.imul(j,668265263)|0;h=Math.imul(h^h>>>13,1274126177);return ((h^h>>>16)>>>0)/4294967296;},soft=t=>t*t*(3-2*t);
    const noise=(x,z)=>{const i=Math.floor(x),j=Math.floor(z),u=soft(x-i),v=soft(z-j);return (hash(i,j)*(1-u)+hash(i+1,j)*u)*(1-v)+(hash(i,j+1)*(1-u)+hash(i+1,j+1)*u)*v;};
    // shares of the locations at a place, the sum is one
    const shares=(x,z)=>{
        const i=Math.max(0,Math.min(NX-1,Math.floor((x-X0)/CELL))),j=Math.max(0,Math.min(NZ-1,Math.floor((z-Z0)/CELL))),q=j*NX+i,near=dist[q],home=own[q],r=[];let sum=0,best=1e9;
        const d=rect.map((b,k)=>{const e=k===home?near:Math.max(near,Math.hypot(Math.max(b[0]-x,0,x-b[2]),Math.max(b[1]-z,0,z-b[3])));best=Math.min(best,e);return e;});
        for(let k=0;k<names.length;k++){const w=Math.pow((best+40)/(d[k]+40),4);if(w<.03)continue;r.push([k,w]);sum+=w;}
        for(const e of r)e[1]/=sum;return r.sort((a,b)=>b[1]-a[1]);
    };
    // one of them for a thing that grows here: clumps of about 40 m with single strangers in between
    const pick=(x,z,chance,list=shares(x,z))=>{let t=Math.min(.9999,Math.max(0,(noise(x/43+17,z/43)*.6+noise(x/17,z/17+5)*.4-.5)*1.7+.5)*.72+chance*.28);
        const order=list.slice().sort((a,b)=>a[0]-b[0]);for(const [k,w] of order){if(t<w)return k;t-=w;}return order.at(-1)[0];};
    const mean=(x,z,what,list=shares(x,z))=>list.reduce((s,[k,w])=>s+nature(names[k])[what]*w,0);
    return {names,shares,pick,mean,noise,hash};
}
