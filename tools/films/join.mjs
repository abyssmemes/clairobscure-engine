// node tools/films/join.mjs <film>: puts the takes of the editor together with cards and music into a list for film.exe
import fs from 'node:fs';
const [,,out='.build/film/cut/editor.txt',...musics]=process.argv, dir='.build/film/';
const parts=['live','tools','logic','work','world'];
const cards={
 live:['Живой мир в редакторе','The living world in the editor'],tools:['Библиотека и сцена','The library and the scene'],
 logic:['Логика без кода','Logic without code'],work:['Кино, звук и настройка','Film, sound and tuning'],world:['Один бесшовный мир','One seamless world']};
const L=['size\t2560\t1440\t60\t30','card\t5\tClair Obscure Editor\tClair Obscure Editor\tРедактор и движок в одном окне\tThe editor and the engine in one window'];
if(musics[0])L.push(`music\t${musics[0]}\t0.55\t0`);
for(const p of parts){L.push(`card\t2.2\t${cards[p][0]}\t${cards[p][1]}\t\t`);if(p==='work'&&musics[1])L.push(`music\t${musics[1]}\t0.55\t0`);L.push(fs.readFileSync(dir+p+'.txt','utf8').trim());}
L.push('card\t7\tClair Obscure Editor\tClair Obscure Editor\tВсё, что вы видели, может делать и ИИ-помощник: 42 инструмента редактора открыты для него\tEverything you saw can be done by an AI assistant too: 42 editor tools are open to it');
fs.writeFileSync(out,L.join('\n')+'\n');console.log(L.length);
