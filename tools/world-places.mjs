// Writes the clearings of world-wild.mjs as places of the author, configs/clair/places.ltx, that the editor and the game read.
//   node tools/world-places.mjs <wild.json> <places.ltx> [camp:lair:anomalies parts, 2:2:1 by default]
// Places that are in the file already stay as they are, new clearings get the next numbers.
import fs from 'node:fs';
const [WILD,OUT,PARTS='2:2:1']=process.argv.slice(2),found=JSON.parse(fs.readFileSync(WILD,'utf8')),old=fs.existsSync(OUT)?fs.readFileSync(OUT,'latin1').replaceAll('\r\n','\n'):'';
const known=[...old.matchAll(/^\[place_(\d+)\]([^[]*)/gm)].map(m=>({id:+m[1],at:(m[2].match(/^position\s*=\s*(.*)$/m)?.[1]??'0,0,0').split(',').map(Number)}));
let next=Math.max(0,...known.map(p=>p.id))+1;
// --- who lives where. The south is quiet, the north is not
const SOUTH=['k00_marsh','l01_escape','y04_pole','k01_darkscape','l02_garbage','l03_agroprom','l04_darkvalley'],MIDDLE=['k02_trucks_cemetery','l05_bar','l06_rostok','l07_military','l08_yantar','l09_deadcity'];
const BEASTS=[['simulation_dog','simulation_flesh','simulation_boar','simulation_mix_boar_flesh','simulation_tushkano'],['simulation_mix_dogs','simulation_pseudodog','simulation_boar','simulation_cat','simulation_snork','simulation_zombie'],['simulation_pseudodog','simulation_psy_dog','simulation_snork','simulation_bloodsucker','simulation_lurker','simulation_chimera']];
const OWN={k00_marsh:['simulation_flesh','simulation_boar','simulation_tushkano','simulation_bloodsucker'],l10_red_forest:['simulation_lurker','simulation_cat','simulation_bloodsucker','simulation_pseudodog'],l08_yantar:['simulation_zombie','simulation_mix_zombie','simulation_snork'],l09_deadcity:['simulation_zombie','simulation_cat','simulation_pseudodog']};
const PEOPLE=[['stalker_sim_squad_novice','stalker_sim_squad_novice','bandit_sim_squad_novice'],['stalker_sim_squad_advanced','bandit_sim_squad_advanced','stalker_sim_squad_novice'],['stalker_sim_squad_veteran','stalker_sim_squad_advanced','bandit_sim_squad_veteran']];
const parts=PARTS.split(':').map(Number),sum=parts.reduce((a,b)=>a+b,0),given=[0,0,0],KINDS=['camp','lair','anomalies'];
const share=n=>KINDS[[0,1,2].map(k=>[(given[k]+1)/(parts[k]/sum||1e-9),k]).sort((a,b)=>a[0]-b[0])[0][1]];
const out=[];let added=0;
for(const p of found){
    if(known.some(k=>Math.hypot(k.at[0]-p.x,k.at[2]-p.z)<120))continue;
    const kind=p.kind==='anomaly'?'anomalies':p.kind??share(),danger=SOUTH.includes(p.near)?1:MIDDLE.includes(p.near)?2:3,id=next++;given[KINDS.indexOf(kind)]++;added++;
    const who=kind==='camp'?PEOPLE[danger-1]:kind==='lair'?OWN[p.near]??BEASTS[danger-1]:[];
    out.push(`[place_${id}]\nname = ${{lair:'Lair',camp:'Camp in the forest',anomalies:'Anomalies in the forest'}[kind]}\nlevel = l01_escape\nkind = ${kind}\nposition = ${p.x}, ${p.y}, ${p.z}\nradius = 45\ndanger = ${danger}\nwho = ${who.join(', ')}\nsquads = ${kind==='anomalies'?0:1}\nback = ${kind==='camp'?36:24}\nanomalies = ${kind==='anomalies'?5+id%4:0}\nstash = true\nevents = true\nseed = ${id}\n`);
}
const head=`; Places of the world and the rules of its life. The editor writes this file (window Places), clair_places.script reads it

[map]
picture = map\\clair_world
left = -1638
right = 2089
top = 8230
bottom = -1358

[events]
on = true
near = 180
far = 420
rest = 2.5
same = 30
chance = 55
fight = 2
hunt = 2
robbers = 1
swarm = 1

[population]
on = true
floor = 75
far = 500
births = 6

[home]
least = 5
most = 16
`;
fs.mkdirSync(OUT.replace(/[^\\/]*$/,'')||'.',{recursive:true});
fs.writeFileSync(OUT,((old.trimEnd()||head.trimEnd())+'\n\n'+out.join('\n')).replaceAll('\n','\r\n'),'latin1');
console.log('places',known.length+added,'new',added);
