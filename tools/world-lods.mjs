// The far pictures of the trees come from the location itself: the pack replaces them with leafless autumn, its near trees stay green.
//   node tools/world-lods.mjs <unpacked locations> <game data folder>
import fs from 'node:fs';
const [SRC,OUT]=process.argv.slice(2);let n=0;
for(const l of fs.readdirSync(SRC))for(const f of ['level_lods.dds','level_lods_nm.dds']){const from=`${SRC}/${l}/gamedata/levels/${l}/${f}`;if(!fs.existsSync(from))continue;fs.mkdirSync(`${OUT}/levels/${l}`,{recursive:true});fs.copyFileSync(from,`${OUT}/levels/${l}/${f}`);n++;}
console.log('far pictures',n);
