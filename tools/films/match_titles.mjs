// node tools/films/match_titles.mjs <film> <list> [music] : the cutting list of the match film, see match_film.lua
import fs from 'node:fs';
const [film,list,music]=process.argv.slice(2);
// from, to, [second, Russian, English]...
const parts=[
 [.3,8.4,[.5,7,'Карта Dust2 2x2. Перенесена и собрана нашим редактором','The Dust2 2x2 map, brought in and built with our editor']],
 [10,17,[.3,6.4,'КПК матча: стороны, боты до 15 на 15 и магазин за деньги раунда','The match PDA: sides, bots up to 15 on 15 and a shop for round money']],
 [20,24.5],
 [39.5,54.5,[.4,6.5,'Боты сами ищут врага, прячутся и обходят','Bots look for the enemy, take cover and flank on their own'],[7.6,6.5,'Счёт, время и портреты бойцов сверху, лента убийств справа','Score, time and portraits at the top, the kill feed on the right']],
 [76,84.5,[2.6,5.6,'Таблица по Tab: убийства и смерти каждого','The Tab table: kills and deaths of everyone']],
 [98,104.6,[.5,5.8,'После смерти видно, кто убил и из чего. Возрождение через несколько секунд','Death shows who did it and with what. You are back in a few seconds']],
 [206,236,[.5,7,'На миникарте видны только свои','The small map shows only your own side'],[13,7,'За убийства дают деньги на оружие, броню и гранаты','Kills bring money for weapons, armour and grenades']],
 [240,252,[.8,7,'С упавшего оружия можно взять полный боезапас','A picked up weapon comes with full ammo']],
 [357,375,[.8,7,'Играть можно одному с ботами или с друзьями по сети','Play alone with bots or with friends over the network']],
 [543,560.8,[.8,7,'Точки появления и правила режима меняются в редакторе','Spawn points and the rules of the mode are set in the editor']],
 [603,616,[5.5,6.5,'Раунд идёт десять минут или до 75 убийств','A round lasts ten minutes or until 75 kills']],
];
const L=['size\t2560\t1440\t60\t40','card\t4\tClair Obscure\tClair Obscure\tДесматч с ботами\tDeathmatch with bots'];
if(music)L.push(`music\t${music}\t0.3\t0`);
parts.forEach(([a,b,...says],i)=>{L.push(`clip\t${film}\t${a}\t${b}\t0.8\t${i?.25:.8}\t${i==parts.length-1?1.2:.25}`);for(const s of says)L.push('say\t'+s.join('\t'));});
L.push('card\t5\tClair Obscure\tClair Obscure\tЦелый раунд сыгран в движке, здесь лучшие моменты. Игроком управлял скрипт\tA whole round played in the engine, these are the best moments. The player was driven by a script');
fs.writeFileSync(list,L.join('\n')+'\n');
