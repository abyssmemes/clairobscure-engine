// Level files of the enabled mods over the unpacked ones, in the order the game mounts them.
//   node tools/world-overlay.mjs <fsgame.ltx of the world> <unpacked locations>
import fs from 'node:fs';
const L=fs.readFileSync(process.argv[2],'latin1').split('\n').filter(l=>/^\$gre_layer/.test(l)).map(l=>l.split('|')[2].trim());
for(const d of L){const r=d+'levels';if(!fs.existsSync(r)||/\.build/.test(d))continue;for(const n of fs.readdirSync(r)){const t=`${process.argv[3]}/${n}/gamedata/levels/${n}`;if(!fs.existsSync(t))continue;for(const f of ['level','level.cform','level.geom','level.geomx','level.ai','level.details'])if(fs.existsSync(`${r}/${n}/${f}`)){fs.copyFileSync(`${r}/${n}/${f}`,`${t}/${f}`);console.log(d.split('mods\\')[1]?.slice(0,30),n,f);}}}
